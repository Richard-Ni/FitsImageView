/**
 * @file eds_rgb_stretch.c
 * @brief RGB48 -> RGB24 preview stretch (MTF and linear), look-up table based
 */

#include "eds_rgb_stretch.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define EDS_RGB_STRETCH_OUT_MAX 255

struct eds_rgb_lut {
  uint8_t data_bits;
  uint16_t max_input;
  uint32_t entries; /**< max_input + 1 */
  uint8_t *table[EDS_HISTOGRAM_CHANNELS];
  uint8_t storage[]; /**< 3 * entries 字节 */
};

static const eds_rgb_mtf_params_t eds_rgb_mtf_default_params = {
    .data_bits = 16,
    .target_background = 0.25f,
    .clipping_point = -2.8f,
    .min_mad = 1.0f,
    .stat_sample_by = 0u,
};

static const eds_rgb_linear_params_t eds_rgb_linear_default_params = {
    .data_bits = 16,
    .mode = EDS_RGB_LINEAR_FULL_RANGE,
    .shadows = {0u, 0u, 0u},
    .highlights = {0u, 0u, 0u},
    .lo_quantile = 0.001f,
    .hi_quantile = 0.999f,
    .stat_sample_by = 0u,
};

void eds_rgb_mtf_params_default(eds_rgb_mtf_params_t *params) {
  if (params == NULL) {
    return;
  }
  *params = eds_rgb_mtf_default_params;
}

void eds_rgb_linear_params_default(eds_rgb_linear_params_t *params) {
  if (params == NULL) {
    return;
  }
  *params = eds_rgb_linear_default_params;
}

/* ------------------------------------------------------------ 共用工具 */

static inline float eds_clampf(float v, float lo, float hi) {
  if (v < lo) {
    return lo;
  }
  if (v > hi) {
    return hi;
  }
  return v;
}

/**
 * 线性映射，MTF 退化通道与线性入口共用。
 * 前置条件：native_highlights > native_shadows（调用方保证）。
 * 整数除法天然向零截断，与 MTF 路径的取整口径一致。
 */
static inline uint8_t eds_linear_map(uint16_t v, int32_t native_shadows, int32_t native_highlights) {
  if ((int32_t)v <= native_shadows) {
    return 0u;
  }
  if ((int32_t)v >= native_highlights) {
    return (uint8_t)EDS_RGB_STRETCH_OUT_MAX;
  }
  const uint32_t span = (uint32_t)(native_highlights - native_shadows);
  return (uint8_t)(((uint32_t)((int32_t)v - native_shadows) * (uint32_t)EDS_RGB_STRETCH_OUT_MAX) / span);
}

/** 中间调传输函数 MTF(x, m)，规范 [19]。仅用于单元测试与参数求解的自校验。 */
static inline float eds_mtf(float x, float m) {
  if (x == 0.0f) {
    return 0.0f;
  }
  if (x == m) {
    return 0.5f;
  }
  if (x == 1.0f) {
    return 1.0f;
  }
  return ((m - 1.0f) * x) / ((2.0f * m - 1.0f) * x - m);
}

/* -------------------------------------------------- MTF 参数（每通道） */

/**
 * 求单通道的 shadows / highlights / midtones。
 *
 * @return true 走 MTF 路径；false 走线性路径（此时输出 shadows=0, highlights=1,
 *         midtones=0.5）。
 */
static bool eds_compute_channel_mtf(uint16_t median,
                                    uint16_t mad,
                                    uint16_t max_input,
                                    float min_mad,
                                    float clipping_point,
                                    float target_background,
                                    float *shadows,
                                    float *highlights,
                                    float *midtones) {
  /* 步骤 1 —— 前置退化。入口保证 data_bits >= 8，此分支为纵深防御。 */
  if (max_input == 0u) {
    *shadows = 0.0f;
    *highlights = 1.0f;
    *midtones = 0.5f;
    return false;
  }

  /* 步骤 2 —— 归一化与 MTF 分支。 */
  float eff_mad = (float)mad;
  if (min_mad > 0.0f && eff_mad < min_mad) {
    eff_mad = min_mad;
  }

  const float nm = (float)median / (float)max_input;
  const float madn = 1.4826f * eff_mad / (float)max_input;

  float x;
  float m;
  if (nm <= 0.5f) {
    *shadows = (madn == 0.0f) ? 0.0f : eds_clampf(nm + clipping_point * madn, 0.0f, 1.0f);
    *highlights = 1.0f;
    x = nm - *shadows;
    m = target_background;
  } else {
    *shadows = 0.0f;
    *highlights = (madn == 0.0f) ? 1.0f : eds_clampf(nm - clipping_point * madn, 0.0f, 1.0f);
    x = target_background;
    m = *highlights - nm;
  }

  /* 纵深防御：clipping_point <= 0 时不可达。 */
  if (*shadows >= *highlights) {
    *shadows = 0.0f;
    *highlights = 1.0f;
    *midtones = 0.5f;
    return false;
  }

  /* 步骤 3 —— 中间调。 */
  if (x == 0.0f) {
    /* midtones = 0 会让 MTF 退化为阶跃函数，除 v=0 外全部输出 255（纯白）。 */
    *shadows = 0.0f;
    *highlights = 1.0f;
    *midtones = 0.5f;
    return false;
  }
  if (x == m) {
    /* midtones = 0.5 会让预计算式的 k2 = 0，产生 inf/NaN。走线性路径。 */
    *shadows = 0.0f;
    *highlights = 1.0f;
    *midtones = 0.5f;
    return false;
  }
  if (x == 1.0f) {
    /* 纵深防御：两个分支恒有 x <= 0.5，不可达。 */
    *midtones = 1.0f;
  } else {
    *midtones = ((m - 1.0f) * x) / ((2.0f * m - 1.0f) * x - m);
  }

  return true;
}

/* ------------------------------------------------------------- 填表 */

static void eds_fill_lut_mtf(uint8_t *const table[EDS_HISTOGRAM_CHANNELS],
                             uint16_t max_input,
                             const float shadows[EDS_HISTOGRAM_CHANNELS],
                             const float highlights[EDS_HISTOGRAM_CHANNELS],
                             const float midtones[EDS_HISTOGRAM_CHANNELS],
                             const bool linear[EDS_HISTOGRAM_CHANNELS]) {
  int32_t native_shadows[EDS_HISTOGRAM_CHANNELS];
  int32_t native_highlights[EDS_HISTOGRAM_CHANNELS];
  float k1_k2[EDS_HISTOGRAM_CHANNELS];
  float midtones_k2[EDS_HISTOGRAM_CHANNELS];

  /* (a) 预计算每通道变换常数 */
  for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
    float hs_range;
    if (highlights[ch] == shadows[ch]) {
      hs_range = 1.0f; /* 纵深防御，退化通道已走 linear[] */
    } else {
      hs_range = 1.0f / (highlights[ch] - shadows[ch]);
    }
    /* 截断取整，与上游 indigo_stretch / stretcher.cpp 一致 */
    native_shadows[ch] = (int32_t)(shadows[ch] * (float)max_input);
    native_highlights[ch] = (int32_t)(highlights[ch] * (float)max_input);

    if (linear[ch]) {
      k1_k2[ch] = 0.0f;
      midtones_k2[ch] = 0.0f;
      continue;
    }

    const float k1 =
        (midtones[ch] - 1.0f) * hs_range * (float)EDS_RGB_STRETCH_OUT_MAX / (float)max_input;
    const float k2 = (2.0f * midtones[ch] - 1.0f) * hs_range / (float)max_input;
    k1_k2[ch] = k1 / k2;
    midtones_k2[ch] = midtones[ch] / k2;
  }

  /* (b) 填表：遍历整个输入域，而不是遍历像素 */
  for (uint32_t v = 0u; v <= (uint32_t)max_input; v++) {
    for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
      uint8_t out;
      if (linear[ch]) {
        out = eds_linear_map((uint16_t)v, native_shadows[ch], native_highlights[ch]);
      } else if ((int32_t)v <= native_shadows[ch]) {
        out = 0u;
      } else if ((int32_t)v >= native_highlights[ch]) {
        out = (uint8_t)EDS_RGB_STRETCH_OUT_MAX;
      } else {
        const float u = (float)((int32_t)v - native_shadows[ch]);
        const float out_f = k1_k2[ch] * u / (u - midtones_k2[ch]);
        int32_t out_i = isfinite(out_f) ? (int32_t)out_f : 0; /* 截断，非四舍五入 */
        if (out_i < 0) {
          out_i = 0;
        }
        if (out_i > EDS_RGB_STRETCH_OUT_MAX) {
          out_i = EDS_RGB_STRETCH_OUT_MAX;
        }
        out = (uint8_t)out_i;
      }
      table[ch][v] = out;
    }
  }
}

static void eds_fill_lut_linear(uint8_t *const table[EDS_HISTOGRAM_CHANNELS],
                                uint16_t max_input,
                                const uint16_t native_shadows[EDS_HISTOGRAM_CHANNELS],
                                const uint16_t native_highlights[EDS_HISTOGRAM_CHANNELS]) {
  for (uint32_t v = 0u; v <= (uint32_t)max_input; v++) {
    for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
      table[ch][v] =
          eds_linear_map((uint16_t)v, (int32_t)native_shadows[ch], (int32_t)native_highlights[ch]);
    }
  }
}

/* ------------------------------------------------------------- 应用 */

static void eds_apply_lut_rgb48_to_rgb24(const uint16_t *src,
                                         uint8_t *dst,
                                         uint32_t total_pixels,
                                         uint16_t max_input,
                                         uint8_t *const table[EDS_HISTOGRAM_CHANNELS]) {
  const uint8_t *lut_r = table[0];
  const uint8_t *lut_g = table[1];
  const uint8_t *lut_b = table[2];

  for (uint32_t i = 0u; i < total_pixels; i++) {
    uint16_t r = src[i * 3u + 0u];
    uint16_t g = src[i * 3u + 1u];
    uint16_t b = src[i * 3u + 2u];
    if (r > max_input) {
      r = max_input;
    }
    if (g > max_input) {
      g = max_input;
    }
    if (b > max_input) {
      b = max_input;
    }
    dst[i * 3u + 0u] = lut_r[r];
    dst[i * 3u + 1u] = lut_g[g];
    dst[i * 3u + 2u] = lut_b[b];
  }
}

/* --------------------------------------------------------- LUT 生命周期 */

eds_error_t eds_rgb_lut_alloc(uint8_t data_bits, eds_rgb_lut_t **lut) {
  if (lut == NULL || data_bits < 8u || data_bits > 16u) {
    return EDS_ERROR_INVALID_PARAM;
  }

  const uint32_t entries = (1u << data_bits);
  eds_rgb_lut_t *out =
      (eds_rgb_lut_t *)calloc(1u, sizeof(eds_rgb_lut_t) + (size_t)entries * EDS_HISTOGRAM_CHANNELS);
  if (out == NULL) {
    return EDS_ERROR_MEMORY_ERROR;
  }

  out->data_bits = data_bits;
  out->max_input = (uint16_t)(entries - 1u);
  out->entries = entries;
  for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
    out->table[ch] = out->storage + (size_t)ch * entries;
  }

  *lut = out;
  return EDS_SUCCESS;
}

void eds_rgb_lut_free(eds_rgb_lut_t *lut) {
  free(lut);
}

uint8_t eds_rgb_lut_data_bits(const eds_rgb_lut_t *lut) {
  return (lut == NULL) ? 0u : lut->data_bits;
}

uint16_t eds_rgb_lut_max_input(const eds_rgb_lut_t *lut) {
  return (lut == NULL) ? 0u : lut->max_input;
}

/* ------------------------------------------------------------- 建表 */

/**
 * 统计所需的最小样本数。中位数的标准误约 1.253*sigma/sqrt(N)，N=4096 时对典型
 * 背景噪声（sigma 数十 DN）远小于一个直方图桶宽，足够稳定。
 */
#define EDS_RGB_STRETCH_MIN_SAMPLES 4096u

/**
 * 解析统计抽样步长。
 *
 * stat_sample_by 为 0 时取 max(1, width/512)（与 stargate 的
 * STRECH_SAMPLE_SIZE = 0x1FF 同量级）。无论显式给定还是自动取值，都会再收紧到
 * 保证至少 EDS_RGB_STRETCH_MIN_SAMPLES 个样本——小图上一个过大的步长会让
 * median/MAD 退化成噪声，静默产出错误的拉伸参数比忽略调用方的步长更糟。
 */
static uint32_t eds_default_sample_by(uint32_t width, uint32_t height, uint32_t stat_sample_by) {
  uint32_t step;
  if (stat_sample_by != 0u) {
    step = stat_sample_by;
  } else {
    step = width / 512u;
    if (step < 1u) {
      step = 1u;
    }
  }

  const double budget = (double)width * (double)height / (double)EDS_RGB_STRETCH_MIN_SAMPLES;
  if (budget <= 1.0) {
    return 1u;
  }

  const uint32_t step_max = (uint32_t)sqrt(budget);
  if (step_max < 1u) {
    return 1u;
  }
  if (step > step_max) {
    step = step_max;
  }
  return step;
}

eds_error_t eds_rgb_lut_build_mtf(eds_rgb_lut_t *lut,
                                  const uint16_t *src_rgb48,
                                  uint32_t width,
                                  uint32_t height,
                                  const eds_rgb_mtf_params_t *params,
                                  eds_rgb_mtf_result_t *result) {
  if (lut == NULL || src_rgb48 == NULL || width == 0u || height == 0u) {
    return EDS_ERROR_INVALID_PARAM;
  }

  const eds_rgb_mtf_params_t *p = (params != NULL) ? params : &eds_rgb_mtf_default_params;

  if (p->data_bits < 8u || p->data_bits > 16u) {
    return EDS_ERROR_INVALID_PARAM;
  }
  if (p->data_bits != lut->data_bits) {
    return EDS_ERROR_INVALID_PARAM;
  }
  if (!(p->target_background > 0.0f && p->target_background < 0.5f)) {
    return EDS_ERROR_INVALID_PARAM;
  }
  if (!isfinite(p->clipping_point) || p->clipping_point > 0.0f || p->clipping_point < -10.0f) {
    return EDS_ERROR_INVALID_PARAM;
  }
  if (!isfinite(p->min_mad) || p->min_mad < 0.0f) {
    return EDS_ERROR_INVALID_PARAM;
  }

  uint32_t total_pixels;
  if (__builtin_mul_overflow(width, height, &total_pixels)) {
    return EDS_ERROR_INVALID_PARAM;
  }

  const uint16_t max_input = lut->max_input;
  if (p->min_mad > (float)max_input) {
    return EDS_ERROR_INVALID_PARAM;
  }

  /* 一趟统计：median 与 MAD 都从同一份值直方图取。 */
  eds_histogram_t *hist = NULL;
  const eds_error_t err = eds_histogram_alloc(&hist);
  if (err != EDS_SUCCESS) {
    return err;
  }

  eds_histogram_accumulate_rgb48(src_rgb48, width, height,
                                 eds_default_sample_by(width, height, p->stat_sample_by), max_input,
                                 hist);

  uint16_t median[EDS_HISTOGRAM_CHANNELS];
  uint16_t mad[EDS_HISTOGRAM_CHANNELS];
  for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
    median[ch] = eds_histogram_get_median(hist->bins[ch], hist->total, max_input);
    mad[ch] = eds_histogram_get_mad(hist->bins[ch], hist->total, median[ch], max_input);
  }
  eds_histogram_free(hist);

  /* MTF 参数：三通道各自一套（unlinked）。 */
  float shadows[EDS_HISTOGRAM_CHANNELS];
  float highlights[EDS_HISTOGRAM_CHANNELS];
  float midtones[EDS_HISTOGRAM_CHANNELS];
  bool linear[EDS_HISTOGRAM_CHANNELS];
  for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
    linear[ch] = !eds_compute_channel_mtf(median[ch], mad[ch], max_input, p->min_mad,
                                          p->clipping_point, p->target_background, &shadows[ch],
                                          &highlights[ch], &midtones[ch]);
  }

  eds_fill_lut_mtf(lut->table, max_input, shadows, highlights, midtones, linear);

  if (result != NULL) {
    for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
      result->shadows[ch] = (uint16_t)(shadows[ch] * (float)max_input);
      result->highlights[ch] = (uint16_t)(highlights[ch] * (float)max_input);
      result->midtones[ch] = midtones[ch];
    }
  }

  return EDS_SUCCESS;
}

eds_error_t eds_rgb_lut_build_linear(eds_rgb_lut_t *lut,
                                     const uint16_t *src_rgb48,
                                     uint32_t width,
                                     uint32_t height,
                                     const eds_rgb_linear_params_t *params,
                                     eds_rgb_linear_result_t *result) {
  if (lut == NULL) {
    return EDS_ERROR_INVALID_PARAM;
  }

  const eds_rgb_linear_params_t *p = (params != NULL) ? params : &eds_rgb_linear_default_params;

  if (p->data_bits < 8u || p->data_bits > 16u) {
    return EDS_ERROR_INVALID_PARAM;
  }
  if (p->data_bits != lut->data_bits) {
    return EDS_ERROR_INVALID_PARAM;
  }

  const uint16_t max_input = lut->max_input;
  uint16_t ns[EDS_HISTOGRAM_CHANNELS];
  uint16_t nh[EDS_HISTOGRAM_CHANNELS];

  switch (p->mode) {
  case EDS_RGB_LINEAR_FULL_RANGE:
    for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
      ns[ch] = 0u;
      nh[ch] = max_input;
    }
    break;

  case EDS_RGB_LINEAR_MANUAL:
    for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
      /* 黑白场由调用方明确给定，取反说明上层有 bug，不静默退化。 */
      if (p->shadows[ch] >= p->highlights[ch] || p->highlights[ch] > max_input) {
        return EDS_ERROR_INVALID_PARAM;
      }
      ns[ch] = p->shadows[ch];
      nh[ch] = p->highlights[ch];
    }
    break;

  case EDS_RGB_LINEAR_PERCENTILE: {
    if (src_rgb48 == NULL || width == 0u || height == 0u) {
      return EDS_ERROR_INVALID_PARAM;
    }
    if (!isfinite(p->lo_quantile) || !isfinite(p->hi_quantile) || p->lo_quantile < 0.0f ||
        p->hi_quantile > 1.0f || p->lo_quantile >= p->hi_quantile) {
      return EDS_ERROR_INVALID_PARAM;
    }

    uint32_t total_pixels;
    if (__builtin_mul_overflow(width, height, &total_pixels)) {
      return EDS_ERROR_INVALID_PARAM;
    }

    /* 一个直方图桶对应的 DN 宽度，即分位数的分辨率下限。 */
    uint32_t bucket_w = ((uint32_t)max_input + 1u) / EDS_HISTOGRAM_BINS;
    if (bucket_w < 1u) {
      bucket_w = 1u;
    }

    eds_histogram_t *hist = NULL;
    const eds_error_t err = eds_histogram_alloc(&hist);
    if (err != EDS_SUCCESS) {
      return err;
    }
    eds_histogram_accumulate_rgb48(src_rgb48, width, height,
                                   eds_default_sample_by(width, height, p->stat_sample_by),
                                   max_input, hist);
    for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
      ns[ch] = eds_histogram_get_quantile(hist->bins[ch], hist->total, p->lo_quantile, max_input);
      nh[ch] = eds_histogram_get_quantile(hist->bins[ch], hist->total, p->hi_quantile, max_input);
      /*
       * 常量图 / 两分位数落进同一个桶：黑白场是算出来的，回退全量程而非报错。
       * 判据是"窗口窄于一个桶宽"而不是 ns >= nh——分位数带桶内插值，常量图也会
       * 得到一个桶内的伪窗口（例如 5000..5003），此时窗口宽度低于统计分辨率，
       * 不构成有意义的黑白场。
       */
      if (nh[ch] <= ns[ch] || (uint32_t)(nh[ch] - ns[ch]) < bucket_w) {
        ns[ch] = 0u;
        nh[ch] = max_input;
      }
    }
    eds_histogram_free(hist);
    break;
  }

  default:
    return EDS_ERROR_INVALID_PARAM;
  }

  eds_fill_lut_linear(lut->table, max_input, ns, nh);

  if (result != NULL) {
    for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
      result->shadows[ch] = ns[ch];
      result->highlights[ch] = nh[ch];
    }
  }

  return EDS_SUCCESS;
}

/* ------------------------------------------------------------- 应用入口 */

eds_error_t eds_rgb48_to_rgb24_lut(const uint16_t *src_rgb48,
                                   uint32_t width,
                                   uint32_t height,
                                   uint8_t *dst_rgb24,
                                   const eds_rgb_lut_t *lut) {
  if (src_rgb48 == NULL || dst_rgb24 == NULL || lut == NULL || width == 0u || height == 0u) {
    return EDS_ERROR_INVALID_PARAM;
  }

  uint32_t total_pixels;
  if (__builtin_mul_overflow(width, height, &total_pixels)) {
    return EDS_ERROR_INVALID_PARAM;
  }

  size_t rgb24_bytes;
  if (__builtin_mul_overflow((size_t)total_pixels, (size_t)EDS_HISTOGRAM_CHANNELS, &rgb24_bytes)) {
    return EDS_ERROR_INVALID_PARAM;
  }
  size_t rgb48_bytes;
  if (__builtin_mul_overflow(rgb24_bytes, sizeof(uint16_t), &rgb48_bytes)) {
    return EDS_ERROR_INVALID_PARAM;
  }

  /* 源、目的不可重叠：RGB48 与 RGB24 像素大小不同，原地转换不安全。 */
  const uintptr_t src_lo = (uintptr_t)src_rgb48;
  const uintptr_t src_hi = src_lo + rgb48_bytes;
  const uintptr_t dst_lo = (uintptr_t)dst_rgb24;
  const uintptr_t dst_hi = dst_lo + rgb24_bytes;
  if (src_lo < dst_hi && dst_lo < src_hi) {
    return EDS_ERROR_INVALID_PARAM;
  }

  eds_apply_lut_rgb48_to_rgb24(src_rgb48, dst_rgb24, total_pixels, lut->max_input, lut->table);
  return EDS_SUCCESS;
}

/* --------------------------------------------------- 一次性便利封装 */

eds_error_t eds_rgb48_to_rgb24_mtf(const uint16_t *src_rgb48,
                                   uint32_t width,
                                   uint32_t height,
                                   uint8_t *dst_rgb24,
                                   const eds_rgb_mtf_params_t *params,
                                   eds_rgb_mtf_result_t *result) {
  const eds_rgb_mtf_params_t *p = (params != NULL) ? params : &eds_rgb_mtf_default_params;
  eds_rgb_lut_t *lut = NULL;

  eds_error_t err = eds_rgb_lut_alloc(p->data_bits, &lut);
  if (err != EDS_SUCCESS) {
    return err;
  }

  err = eds_rgb_lut_build_mtf(lut, src_rgb48, width, height, params, result);
  if (err == EDS_SUCCESS) {
    err = eds_rgb48_to_rgb24_lut(src_rgb48, width, height, dst_rgb24, lut);
  }

  eds_rgb_lut_free(lut);
  return err;
}

eds_error_t eds_rgb48_to_rgb24_linear(const uint16_t *src_rgb48,
                                      uint32_t width,
                                      uint32_t height,
                                      uint8_t *dst_rgb24,
                                      const eds_rgb_linear_params_t *params,
                                      eds_rgb_linear_result_t *result) {
  const eds_rgb_linear_params_t *p = (params != NULL) ? params : &eds_rgb_linear_default_params;
  eds_rgb_lut_t *lut = NULL;

  eds_error_t err = eds_rgb_lut_alloc(p->data_bits, &lut);
  if (err != EDS_SUCCESS) {
    return err;
  }

  err = eds_rgb_lut_build_linear(lut, src_rgb48, width, height, params, result);
  if (err == EDS_SUCCESS) {
    err = eds_rgb48_to_rgb24_lut(src_rgb48, width, height, dst_rgb24, lut);
  }

  eds_rgb_lut_free(lut);
  return err;
}

/* 供单元测试直接访问 static 子函数：测试文件 #include 本 .c 后可见。 */

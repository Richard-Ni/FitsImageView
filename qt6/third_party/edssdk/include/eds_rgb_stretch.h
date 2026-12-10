/**
 * @file eds_rgb_stretch.h
 * @brief RGB48 -> RGB24 preview stretch (MTF and linear), look-up table based
 *
 * 两类拉伸：
 *   - MTF（中间调传输函数）：深空预览，语义与 stargate 的 indigo_stretch_48 一致
 *   - 线性：ISP 输出核验 / 日间 / 对焦辅助
 *
 * 执行路径统一走查找表，把"分析"（统计 + 参数 + 填表）与"应用"（逐帧查表）
 * 拆成独立 API，调用方可自行控制建表节奏。查表结果与直接计算逐位相同。
 *
 * 设计见 doc/rgb48-to-rgb24-mtf-stretch-design.md。
 */

#ifndef EDS_RGB_STRETCH_H
#define EDS_RGB_STRETCH_H

#include <stdint.h>

#include "eds_histogram.h" /* EDS_HISTOGRAM_CHANNELS */
#include "eds_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ MTF */

typedef struct {
  /** 有效低位对齐位数，8..16。必须与实际传感器位深一致，没有"自动"取值。 */
  uint8_t data_bits;

  /** 目标背景 B，(0, 0.5)。>= 0.5 会有 MTF 分母为零的风险。 */
  float target_background;

  /** 裁剪点 C，以鲁棒 sigma 为单位，必须在 [-10, 0]。 */
  float clipping_point;

  /**
   * MAD 下限，DN；0 表示关闭。对齐 stargate 的 SUPERPIXEL_STRETCH_MIN_MAD。
   * 防止量化后的 MAD 归零时 shadows 塌到 0、背景点丢失。
   */
  float min_mad;

  /** 统计抽样步长，0 表示由实现取 max(1, width/512)。不影响像素变换。 */
  uint32_t stat_sample_by;
} eds_rgb_mtf_params_t;

typedef struct {
  uint16_t shadows[EDS_HISTOGRAM_CHANNELS];
  uint16_t highlights[EDS_HISTOGRAM_CHANNELS];
  float midtones[EDS_HISTOGRAM_CHANNELS];
} eds_rgb_mtf_result_t;

void eds_rgb_mtf_params_default(eds_rgb_mtf_params_t *params);

/* --------------------------------------------------------------- 线性 */

typedef enum {
  /** [0, max_input] -> [0, 255]。不做任何统计。 */
  EDS_RGB_LINEAR_FULL_RANGE = 0,
  /** 使用 params->shadows / params->highlights 给定的每通道黑白场。 */
  EDS_RGB_LINEAR_MANUAL,
  /** 由直方图按 lo_quantile / hi_quantile 求每通道黑白场。 */
  EDS_RGB_LINEAR_PERCENTILE
} eds_rgb_linear_mode_t;

typedef struct {
  uint8_t data_bits;
  eds_rgb_linear_mode_t mode;

  /** MANUAL only：原生 DN，要求 shadows[ch] < highlights[ch] <= max_input。 */
  uint16_t shadows[EDS_HISTOGRAM_CHANNELS];
  uint16_t highlights[EDS_HISTOGRAM_CHANNELS];

  /** PERCENTILE only：0 <= lo_quantile < hi_quantile <= 1。 */
  float lo_quantile;
  float hi_quantile;

  /** PERCENTILE only：统计抽样步长，0 表示由实现取 max(1, width/512)。 */
  uint32_t stat_sample_by;
} eds_rgb_linear_params_t;

typedef struct {
  /** 实际使用的每通道黑白场，原生 DN。三种模式都会填。 */
  uint16_t shadows[EDS_HISTOGRAM_CHANNELS];
  uint16_t highlights[EDS_HISTOGRAM_CHANNELS];
} eds_rgb_linear_result_t;

void eds_rgb_linear_params_default(eds_rgb_linear_params_t *params);

/* ------------------------------------------------------------- 查找表 */

typedef struct eds_rgb_lut eds_rgb_lut_t;

/** 分配一张 3 x (max_input+1) 字节的表。data_bits 必须在 [8, 16]。 */
eds_error_t eds_rgb_lut_alloc(uint8_t data_bits, eds_rgb_lut_t **lut);
void eds_rgb_lut_free(eds_rgb_lut_t *lut);

uint8_t eds_rgb_lut_data_bits(const eds_rgb_lut_t *lut);
uint16_t eds_rgb_lut_max_input(const eds_rgb_lut_t *lut);

/**
 * @brief 分析：统计 src 求 MTF 参数并填表。
 *
 * src 可以与后续 apply 的帧不同——通常传抽取后的小图或上一帧，用来把统计成本
 * 与逐帧应用解耦。params->data_bits 必须与 lut 分配时一致。
 */
eds_error_t eds_rgb_lut_build_mtf(eds_rgb_lut_t *lut,
                                  const uint16_t *src_rgb48,
                                  uint32_t width,
                                  uint32_t height,
                                  const eds_rgb_mtf_params_t *params,
                                  eds_rgb_mtf_result_t *result);

/** 同上。FULL_RANGE / MANUAL 模式下 src_rgb48 可为 NULL（无需统计）。 */
eds_error_t eds_rgb_lut_build_linear(eds_rgb_lut_t *lut,
                                     const uint16_t *src_rgb48,
                                     uint32_t width,
                                     uint32_t height,
                                     const eds_rgb_linear_params_t *params,
                                     eds_rgb_linear_result_t *result);

/**
 * @brief 应用：纯查表。无统计、无浮点、无分配。
 *
 * 调用方保证 src_rgb48 至少 width*height*3 个 uint16_t、dst_rgb24 至少
 * width*height*3 字节，且两者不重叠。
 */
eds_error_t eds_rgb48_to_rgb24_lut(const uint16_t *src_rgb48,
                                   uint32_t width,
                                   uint32_t height,
                                   uint8_t *dst_rgb24,
                                   const eds_rgb_lut_t *lut);

/* --------------------------------------------------- 一次性便利封装 */

/** 等价于 alloc + build_mtf + apply + free，输出逐位相同。 */
eds_error_t eds_rgb48_to_rgb24_mtf(const uint16_t *src_rgb48,
                                   uint32_t width,
                                   uint32_t height,
                                   uint8_t *dst_rgb24,
                                   const eds_rgb_mtf_params_t *params,
                                   eds_rgb_mtf_result_t *result);

/** 等价于 alloc + build_linear + apply + free，输出逐位相同。 */
eds_error_t eds_rgb48_to_rgb24_linear(const uint16_t *src_rgb48,
                                      uint32_t width,
                                      uint32_t height,
                                      uint8_t *dst_rgb24,
                                      const eds_rgb_linear_params_t *params,
                                      eds_rgb_linear_result_t *result);

#ifdef __cplusplus
}
#endif

#endif /* EDS_RGB_STRETCH_H */

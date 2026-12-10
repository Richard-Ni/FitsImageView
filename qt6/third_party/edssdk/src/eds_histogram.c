/**
 * @file eds_histogram.c
 * @brief 4096-bin three-channel histogram with robust statistics extraction
 */

#include "eds_histogram.h"

#include <stdlib.h>
#include <string.h>

/**
 * 正向映射（值 -> 桶）。必须提升到 uint32_t：16-bit 下 v*4096 会溢出 uint16_t，
 * max_input+1 会回绕为 0。中间量最大 65535*4096 ≈ 2.68e8，在 uint32_t 内安全。
 * 不使用 float：24-bit 尾数无法精确表示 2.68e8。
 */
static inline uint32_t eds_histogram_bin_of(uint16_t v, uint16_t max_input) {
  uint32_t bin = ((uint32_t)v * EDS_HISTOGRAM_BINS) / ((uint32_t)max_input + 1u);
  if (bin >= EDS_HISTOGRAM_BINS) {
    bin = EDS_HISTOGRAM_BINS - 1u;
  }
  return bin;
}

/**
 * 反向映射（桶 + 桶内比例 -> 值）。pos 以桶为单位，可含小数。
 * 用 double 而非 float：所有中间量都 <= 65536，double 的 53-bit 尾数可精确表示，
 * 而 float 的 24-bit 尾数在此处会引入舍入。
 */
static inline uint16_t eds_histogram_value_of(double pos, uint16_t max_input) {
  double v = pos * ((double)max_input + 1.0) / (double)EDS_HISTOGRAM_BINS;
  if (v <= 0.0) {
    return 0;
  }
  if (v >= (double)max_input) {
    return max_input;
  }
  return (uint16_t)v;
}

eds_error_t eds_histogram_alloc(eds_histogram_t **hist) {
  if (hist == NULL) {
    return EDS_ERROR_INVALID_PARAM;
  }
  *hist = (eds_histogram_t *)calloc(1, sizeof(eds_histogram_t));
  if (*hist == NULL) {
    return EDS_ERROR_MEMORY_ERROR;
  }
  return EDS_SUCCESS;
}

void eds_histogram_free(eds_histogram_t *hist) {
  free(hist);
}

void eds_histogram_clear(eds_histogram_t *hist) {
  if (hist == NULL) {
    return;
  }
  memset(hist, 0, sizeof(*hist));
}

void eds_histogram_accumulate_rgb48(const uint16_t *src,
                                    uint32_t width,
                                    uint32_t height,
                                    uint32_t sample_by,
                                    uint16_t max_input,
                                    eds_histogram_t *hist) {
  if (src == NULL || hist == NULL || width == 0u || height == 0u || max_input == 0u) {
    return;
  }

  const uint32_t step = (sample_by == 0u) ? 1u : sample_by;
  uint32_t counted = 0u;

  for (uint32_t y = 0u; y < height; y += step) {
    const uint16_t *row = src + (size_t)y * (size_t)width * EDS_HISTOGRAM_CHANNELS;
    for (uint32_t x = 0u; x < width; x += step) {
      const uint16_t *px = row + (size_t)x * EDS_HISTOGRAM_CHANNELS;
      for (uint32_t ch = 0u; ch < EDS_HISTOGRAM_CHANNELS; ch++) {
        uint16_t v = px[ch];
        if (v > max_input) {
          v = max_input;
        }
        hist->bins[ch][eds_histogram_bin_of(v, max_input)]++;
      }
      counted++;
    }
  }

  hist->total += counted;
}

uint16_t eds_histogram_get_quantile(const uint32_t *channel_bins,
                                    uint32_t total,
                                    float q,
                                    uint16_t max_input) {
  if (channel_bins == NULL || total == 0u || max_input == 0u) {
    return 0;
  }

  double qq = (double)q;
  if (qq < 0.0) {
    qq = 0.0;
  }
  if (qq > 1.0) {
    qq = 1.0;
  }

  const double target = qq * (double)total;
  double cum = 0.0;

  for (uint32_t b = 0u; b < EDS_HISTOGRAM_BINS; b++) {
    const double cnt = (double)channel_bins[b];
    if (cnt > 0.0 && cum + cnt > target) {
      /* 桶内线性插值：frac 为该桶内需要跨过的比例。 */
      double frac = (target - cum) / cnt;
      if (frac < 0.0) {
        frac = 0.0;
      }
      if (frac > 1.0) {
        frac = 1.0;
      }
      return eds_histogram_value_of((double)b + frac, max_input);
    }
    cum += cnt;
  }

  /* 全部样本都在 target 之前（q == 1.0 等）：返回最后一个非空桶的上沿。 */
  return max_input;
}

uint16_t eds_histogram_get_mad(const uint32_t *channel_bins,
                               uint32_t total,
                               uint16_t median,
                               uint16_t max_input) {
  if (channel_bins == NULL || total == 0u || max_input == 0u) {
    return 0;
  }

  const double half = (double)total / 2.0;
  const int32_t mb = (int32_t)eds_histogram_bin_of(median, max_input);
  const double bucket = ((double)max_input + 1.0) / (double)EDS_HISTOGRAM_BINS;

  double cum = (double)channel_bins[mb];

  if (cum > half) {
    /*
     * 中位数所在桶自身已过半：MAD 落在该桶内部。桶内分布未知，按均匀假设估计
     * 半径——偏差在桶内向两侧展开，故取半桶宽的比例。这条路径只在分布极窄时
     * 触发，此时 min_mad 通常已经接管。
     */
    const double radius = (half / cum) * bucket * 0.5;
    return eds_histogram_value_of(radius / bucket, max_input);
  }

  for (int32_t d = 1; d < (int32_t)EDS_HISTOGRAM_BINS; d++) {
    const int32_t lo = mb - d;
    const int32_t hi = mb + d;
    double add = 0.0;

    if (lo >= 0) {
      add += (double)channel_bins[lo];
    }
    if (hi < (int32_t)EDS_HISTOGRAM_BINS) {
      add += (double)channel_bins[hi];
    }

    if (add > 0.0 && cum + add > half) {
      /* 跨越发生在半径 [d-0.5, d+0.5) 桶之间，按累积比例插值。 */
      const double frac = (half - cum) / add;
      const double radius_bins = (double)d - 0.5 + frac;
      return eds_histogram_value_of(radius_bins, max_input);
    }

    cum += add;

    if (lo < 0 && hi >= (int32_t)EDS_HISTOGRAM_BINS) {
      break;
    }
  }

  return max_input;
}

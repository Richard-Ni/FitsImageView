/**
 * @file eds_histogram.h
 * @brief 4096-bin three-channel histogram with robust statistics extraction
 *
 * 服务于 RGB48 预览拉伸的统计层：一趟累加值直方图，median 与 MAD 都从同一份
 * 直方图取出，不需要第二趟扫描原始数据。设计见
 * doc/rgb48-to-rgb24-mtf-stretch-design.md 的"算法 1/2 节"。
 */

#ifndef EDS_HISTOGRAM_H
#define EDS_HISTOGRAM_H

#include <stdint.h>

#include "eds_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EDS_HISTOGRAM_CHANNELS 3U
#define EDS_HISTOGRAM_BINS     4096U

typedef struct {
  /* uint32 上限 42.9 亿样本，任何传感器全帧都远达不到，抽样后更是差几个数量级。 */
  uint32_t bins[EDS_HISTOGRAM_CHANNELS][EDS_HISTOGRAM_BINS];
  uint32_t total; /**< 每通道累加的样本数（抽样后） */
} eds_histogram_t;

/** 堆上分配一块清零的直方图。约 48 KiB，不要放栈上。 */
eds_error_t eds_histogram_alloc(eds_histogram_t **hist);
void eds_histogram_free(eds_histogram_t *hist);

/** 将 hist 内所有桶与 total 清零。 */
void eds_histogram_clear(eds_histogram_t *hist);

/**
 * @brief 从交错 RGB48 帧累加直方图。
 *
 * @param src        交错 RGB48，长度至少 width*height*3 个 uint16_t
 * @param sample_by  像素跨步，0 或 1 表示全像素。行列同时跨步。
 * @param max_input  有效量程，分量值超出会被截断
 *
 * 抽样必须是空间均匀的跨步采样（本函数即如此），不能取连续子区域——
 * 渐晕与天光梯度会把中位数带偏。
 */
void eds_histogram_accumulate_rgb48(const uint16_t *src,
                                    uint32_t width,
                                    uint32_t height,
                                    uint32_t sample_by,
                                    uint16_t max_input,
                                    eds_histogram_t *hist);

/**
 * @brief 从单个通道的直方图提取 q 分位数 (q ∈ [0, 1])。
 *
 * 定位跨越 q*total 的桶（累积规则 cumulative > q*total，q=0.5 时等价于
 * INDIGO 的 nth_element(begin + n/2)，即偶数样本取上中位数），再在桶内按累积
 * 比例线性插值，因此分辨率优于桶宽。
 *
 * @return 原生 DN 值，不是桶索引。total 或 max_input 为 0 时返回 0。
 */
uint16_t eds_histogram_get_quantile(const uint32_t *channel_bins,
                                    uint32_t total,
                                    float q,
                                    uint16_t max_input);

static inline uint16_t eds_histogram_get_median(const uint32_t *channel_bins,
                                                uint32_t total,
                                                uint16_t max_input) {
  return eds_histogram_get_quantile(channel_bins, total, 0.5f, max_input);
}

/**
 * @brief 直接从值直方图求中位绝对偏差，不需要第二趟扫描原始数据。
 *
 * 自 median 所在桶向两侧同步扩张累积，累积量跨越 total/2 时的偏差半径即 MAD，
 * 并在跨越处按累积比例线性插值。复杂度 O(EDS_HISTOGRAM_BINS)，与像素数无关。
 *
 * @param median 同一通道的中位数，原生 DN（通常来自 eds_histogram_get_median）
 * @return MAD，原生 DN。
 */
uint16_t eds_histogram_get_mad(const uint32_t *channel_bins,
                               uint32_t total,
                               uint16_t median,
                               uint16_t max_input);

#ifdef __cplusplus
}
#endif

#endif /* EDS_HISTOGRAM_H */

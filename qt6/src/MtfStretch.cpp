#include "MtfStretch.h"

#include <QtConcurrent>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

#ifdef FITSVIEWER_HAVE_EDS_MTF
#include "eds_rgb_stretch.h"
#endif

namespace fv {
namespace {

#ifdef FITSVIEWER_HAVE_EDS_MTF

int dataBitsForFullScale(double fullScale)
{
    if (fullScale == 1.0) // normalized float: use the full 16-bit container
        return 16;
    if (fullScale > 0.0 && fullScale <= 255.0)
        return 8;
    if (fullScale <= 1023.0)
        return 10;
    if (fullScale <= 4095.0)
        return 12;
    if (fullScale <= 16383.0)
        return 14;
    return 16;
}

uint16_t toNative(float sample, double fullScale, uint16_t maxInput)
{
    if (!std::isfinite(sample))
        return 0;
    float value = sample;
    if (fullScale == 1.0) // Float 0-1 range
        value *= static_cast<float>(maxInput);
    if (value <= 0.0f)
        return 0;
    if (value >= static_cast<float>(maxInput))
        return maxInput;
    return static_cast<uint16_t>(value); // truncate, matching the display path
}

/** Power-of-two-free uniform sampling used only for the MTF statistics. */
int statisticsStep(int width, int height)
{
    int step = std::max(1, std::max(width, height) / 512);
    while (step > 1) {
        const int sampledWidth = (width + step - 1) / step;
        const int sampledHeight = (height + step - 1) / step;
        if (static_cast<long long>(sampledWidth) * sampledHeight >= 4096)
            break;
        --step;
    }
    return step;
}

#endif // FITSVIEWER_HAVE_EDS_MTF

MtfOutcome failure(const QString& message)
{
    MtfOutcome outcome;
    outcome.ok = false;
    outcome.error = message;
    return outcome;
}

#ifdef FITSVIEWER_HAVE_EDS_MTF

QString edsErrorText(int error)
{
    switch (error) {
    case EDS_SUCCESS:
        return QString();
    case EDS_ERROR_INVALID_PARAM:
        return QStringLiteral("无效参数");
    case EDS_ERROR_MEMORY_ERROR:
        return QStringLiteral("内存不足");
    case EDS_ERROR_NOT_SUPPORTED:
        return QStringLiteral("不支持的操作");
    default:
        return QStringLiteral("edssdk 错误 %1").arg(error);
    }
}

struct LutGuard {
    eds_rgb_lut_t* lut = nullptr;
    ~LutGuard() { eds_rgb_lut_free(lut); }
};

#endif // FITSVIEWER_HAVE_EDS_MTF

} // namespace

bool mtfStretchAvailable()
{
#ifdef FITSVIEWER_HAVE_EDS_MTF
    return true;
#else
    return false;
#endif
}

MtfOutcome mtfStretch(const FrameView& view, double fullScale)
{
    if (!view.isValid())
        return failure(QStringLiteral("当前没有可拉伸的图像"));

#ifdef FITSVIEWER_HAVE_EDS_MTF
    const int dataBits = dataBitsForFullScale(fullScale);
    const uint16_t maxInput = static_cast<uint16_t>((1u << dataBits) - 1u);

    // 1. Build a spatially uniform statistics image.  edssdk's build_mtf uses
    //    the same histogram/median/MAD path; sampling here keeps the expensive
    //    uint16 RGB48 copy proportional to the preview, not the full sensor.
    const int step = statisticsStep(view.width, view.height);
    const int statsWidth = (view.width + step - 1) / step;
    const int statsHeight = (view.height + step - 1) / step;
    std::vector<uint16_t> stats(static_cast<std::size_t>(statsWidth) * statsHeight * 3);
    for (int sy = 0; sy < statsHeight; ++sy) {
        const int y = std::min(sy * step, view.height - 1);
        const float* row = view.row(y);
        uint16_t* target = stats.data() + static_cast<std::size_t>(sy) * statsWidth * 3;
        for (int sx = 0; sx < statsWidth; ++sx) {
            const int x = std::min(sx * step, view.width - 1);
            if (view.channels == 1) {
                const uint16_t value = toNative(row[x], fullScale, maxInput);
                target[sx * 3 + 0] = value;
                target[sx * 3 + 1] = value;
                target[sx * 3 + 2] = value;
            } else {
                const float* pixel = row + static_cast<std::size_t>(x) * 3;
                target[sx * 3 + 0] = toNative(pixel[0], fullScale, maxInput);
                target[sx * 3 + 1] = toNative(pixel[1], fullScale, maxInput);
                target[sx * 3 + 2] = toNative(pixel[2], fullScale, maxInput);
            }
        }
    }

    // 2. Analyze and fill the per-channel MTF LUT.
    LutGuard guard;
    int error = eds_rgb_lut_alloc(static_cast<uint8_t>(dataBits), &guard.lut);
    if (error != EDS_SUCCESS)
        return failure(QStringLiteral("MTF LUT 分配失败: %1").arg(edsErrorText(error)));

    eds_rgb_mtf_params_t params;
    eds_rgb_mtf_params_default(&params);
    params.data_bits = static_cast<uint8_t>(dataBits);
    params.stat_sample_by = 1; // the stats image is already sampled above

    eds_rgb_mtf_result_t mtfResult{};
    error = eds_rgb_lut_build_mtf(guard.lut, stats.data(), static_cast<uint32_t>(statsWidth),
                                  static_cast<uint32_t>(statsHeight), &params, &mtfResult);
    if (error != EDS_SUCCESS)
        return failure(QStringLiteral("MTF 参数计算失败: %1").arg(edsErrorText(error)));

    // 3. Apply the LUT tile by tile.  edssdk writes tightly packed RGB24 rows;
    //    QImage rows may have padding, so copy through a contiguous tile.
    QImage image(view.width, view.height, QImage::Format_RGB888);
    if (image.isNull())
        return failure(QStringLiteral("无法分配 MTF 输出图像"));

    uchar* const imageBits = image.bits(); // detach once before worker threads
    if (!imageBits)
        return failure(QStringLiteral("无法访问 MTF 输出图像"));
    const qsizetype imageStride = image.bytesPerLine();
    const int tileRows = std::max(1, std::min(64, 4 * 1024 * 1024 / (view.width * 3)));
    QVector<int> starts;
    for (int y0 = 0; y0 < view.height; y0 += tileRows)
        starts.append(y0);

    std::atomic<int> applyError{EDS_SUCCESS};
    QtConcurrent::blockingMap(starts, [&](int y0) {
        if (applyError.load(std::memory_order_relaxed) != EDS_SUCCESS)
            return;
        const int rows = std::min(tileRows, view.height - y0);
        std::vector<uint16_t> native(static_cast<std::size_t>(view.width) * rows * 3);
        std::vector<uint8_t> rgb(static_cast<std::size_t>(view.width) * rows * 3);

        for (int rowIndex = 0; rowIndex < rows; ++rowIndex) {
            const float* source = view.row(y0 + rowIndex);
            uint16_t* target = native.data() + static_cast<std::size_t>(rowIndex) * view.width * 3;
            if (view.channels == 1) {
                for (int x = 0; x < view.width; ++x) {
                    const uint16_t value = toNative(source[x], fullScale, maxInput);
                    target[x * 3 + 0] = value;
                    target[x * 3 + 1] = value;
                    target[x * 3 + 2] = value;
                }
            } else {
                for (int x = 0; x < view.width; ++x) {
                    const float* pixel = source + static_cast<std::size_t>(x) * 3;
                    target[x * 3 + 0] = toNative(pixel[0], fullScale, maxInput);
                    target[x * 3 + 1] = toNative(pixel[1], fullScale, maxInput);
                    target[x * 3 + 2] = toNative(pixel[2], fullScale, maxInput);
                }
            }
        }

        const int result = eds_rgb48_to_rgb24_lut(
            native.data(), static_cast<uint32_t>(view.width), static_cast<uint32_t>(rows),
            rgb.data(), guard.lut);
        if (result != EDS_SUCCESS) {
            applyError.store(result, std::memory_order_relaxed);
            return;
        }

        for (int rowIndex = 0; rowIndex < rows; ++rowIndex) {
            std::memcpy(imageBits + static_cast<std::size_t>(y0 + rowIndex) * imageStride,
                        rgb.data() + static_cast<std::size_t>(rowIndex) * view.width * 3,
                        static_cast<std::size_t>(view.width) * 3);
        }
    });

    if (applyError.load() != EDS_SUCCESS)
        return failure(QStringLiteral("MTF 查表失败: %1").arg(edsErrorText(applyError.load())));

    MtfOutcome outcome;
    outcome.ok = true;
    outcome.image = image;
    outcome.info.dataBits = dataBits;
    for (int channel = 0; channel < 3; ++channel) {
        outcome.info.shadows[channel] = mtfResult.shadows[channel];
        outcome.info.highlights[channel] = mtfResult.highlights[channel];
        outcome.info.midtones[channel] = mtfResult.midtones[channel];
    }
    return outcome;
#else
    Q_UNUSED(fullScale);
    return failure(QStringLiteral("此构建未启用 edssdk MTF 拉伸"));
#endif
}

} // namespace fv

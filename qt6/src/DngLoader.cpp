#include "DngLoader.h"

#include "ImageAlgorithms.h"
#include "TiffReader.h"

#include <QFile>
#include <QString>
#include <QVector>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

#ifdef FITSVIEWER_HAVE_LIBRAW
#include <libraw/libraw.h>
#endif

namespace fv {
namespace {

#ifdef FITSVIEWER_HAVE_LIBRAW

QString librawError(int code)
{
    const char* text = libraw_strerror(code);
    return text ? QString::fromLatin1(text) : QStringLiteral("LibRaw error %1").arg(code);
}

QString patternFromColorGrid(const int* colors, quint32 filterCode, const char* description)
{
    if (filterCode < 1000) // 9 is X-Trans, smaller values are non-Bayer layouts
        return QString();
    const QString colorDescription = QString::fromLatin1(description);
    if (colorDescription.size() < 4)
        return QString();

    QString pattern;
    pattern.reserve(4);
    for (int index = 0; index < 4; ++index) {
        const int color = colors[index];
        if (color < 0 || color >= colorDescription.size())
            return QString();
        pattern.append(colorDescription.at(color));
    }
    if (pattern.count(QLatin1Char('G')) != 2
        || !pattern.contains(QLatin1Char('R')) || !pattern.contains(QLatin1Char('B'))) {
        return QString();
    }
    return pattern;
}

std::array<float, 4> blackLevels(const LibRaw& raw)
{
    std::array<float, 4> levels{};
    const auto& color = raw.imgdata.color;
    bool anyPerChannel = false;
    for (int index = 0; index < 4; ++index) {
        levels[index] = static_cast<float>(color.cblack[index]);
        anyPerChannel = anyPerChannel || levels[index] != 0.0f;
    }
    if (!anyPerChannel)
        levels.fill(static_cast<float>(color.black));
    return levels;
}

float whiteLevel(const LibRaw& raw)
{
    const auto& color = raw.imgdata.color;
    if (color.maximum > 0)
        return static_cast<float>(color.maximum);
    if (color.data_maximum > 0)
        return static_cast<float>(color.data_maximum);
    return 65535.0f;
}

LoadedImage decodeRgbWithLibRaw(LibRaw& raw, const TiffMetadata& tiff)
{
    raw.imgdata.params.output_bps = 16;
    raw.imgdata.params.no_auto_bright = 1;
    raw.imgdata.params.use_camera_wb = 1;
    raw.imgdata.params.output_color = 1; // sRGB

    int error = raw.dcraw_process();
    if (error != LIBRAW_SUCCESS)
        throw std::runtime_error(("LibRaw 处理失败: " + librawError(error)).toStdString());

    error = 0;
    libraw_processed_image_t* processed = raw.dcraw_make_mem_image(&error);
    if (!processed)
        throw std::runtime_error(("LibRaw 输出图像失败: " + librawError(error)).toStdString());

    LoadedImage loaded;
    loaded.isRgb = true;
    loaded.isBayer = false;
    loaded.pattern = QStringLiteral("RGGB");
    loaded.metadata = tiff.rows;
    loaded.image.width = static_cast<int>(processed->width);
    loaded.image.height = static_cast<int>(processed->height);
    loaded.image.channels = 3;
    const std::size_t pixelCount = loaded.image.pixelCount();
    loaded.image.samples.resize(pixelCount * 3);

    const double maximum = processed->bits == 8 ? 255.0 : 65535.0;
    const float scale = static_cast<float>(kDisplayMax / maximum);
    if (processed->colors == 3 && processed->type == LIBRAW_IMAGE_BITMAP) {
        const auto* source = reinterpret_cast<const unsigned short*>(processed->data);
        for (std::size_t index = 0; index < pixelCount * 3; ++index)
            loaded.image.samples[index] = static_cast<float>(source[index]) * scale;
    } else {
        raw.dcraw_clear_mem(processed);
        throw std::runtime_error("LibRaw 返回了不支持的图像格式");
    }
    raw.dcraw_clear_mem(processed);
    return loaded;
}

#endif // FITSVIEWER_HAVE_LIBRAW

} // namespace

bool dngSupportAvailable()
{
#ifdef FITSVIEWER_HAVE_LIBRAW
    return true;
#else
    return false;
#endif
}

LoadedImage loadDng(const QString& path)
{
    const TiffMetadata tiff = readTiffMetadata(path);

#ifdef FITSVIEWER_HAVE_LIBRAW
    LibRaw raw;
    int error = raw.open_file(QFile::encodeName(path).constData());
    if (error != LIBRAW_SUCCESS)
        throw std::runtime_error(("无法打开 DNG: " + librawError(error)).toStdString());

    error = raw.unpack();
    if (error != LIBRAW_SUCCESS)
        throw std::runtime_error(("无法解码 DNG 原始数据: " + librawError(error)).toStdString());

    const auto& idata = raw.imgdata.idata;
    const auto& sizes = raw.imgdata.sizes;

    const int grid[4] = {raw.COLOR(0, 0), raw.COLOR(0, 1), raw.COLOR(1, 0), raw.COLOR(1, 1)};
    const QString pattern = patternFromColorGrid(grid, idata.filters, idata.cdesc);

    if (pattern.isEmpty())
        return decodeRgbWithLibRaw(raw, tiff);

    const unsigned short* pixels = raw.imgdata.rawdata.raw_image;
    if (!pixels)
        throw std::runtime_error("LibRaw 未能提供原始像素数据");

    LoadedImage loaded;
    loaded.isRgb = false;
    loaded.isBayer = true;
    loaded.pattern = normalizeBayerPattern(pattern);
    loaded.metadata = tiff.rows;

    const int width = static_cast<int>(sizes.raw_width);
    const int height = static_cast<int>(sizes.raw_height);
    if (width <= 0 || height <= 0)
        throw std::runtime_error("DNG 原始尺寸无效");

    loaded.image.width = width;
    loaded.image.height = height;
    loaded.image.channels = 1;
    const std::size_t pixelCount = loaded.image.pixelCount();
    loaded.image.samples.resize(pixelCount);

    const std::array<float, 4> black = blackLevels(raw);
    const float maximumBlack = *std::max_element(black.begin(), black.end());
    const float white = whiteLevel(raw);
    float span = white - maximumBlack;
    if (!std::isfinite(span) || span <= 0.0f)
        span = static_cast<float>(kDisplayMax);
    const float scale = static_cast<float>(kDisplayMax) / span;

    const std::size_t stride = static_cast<std::size_t>(width);
    for (int y = 0; y < height; ++y) {
        const unsigned short* sourceRow = pixels + static_cast<std::size_t>(y) * stride;
        float* targetRow = loaded.image.samples.data() + static_cast<std::size_t>(y) * stride;
        for (int x = 0; x < width; ++x) {
            const int channel = raw.COLOR(y, x);
            const float blackValue = (channel >= 0 && channel < 4) ? black[channel] : maximumBlack;
            const float value = static_cast<float>(sourceRow[x]) - blackValue;
            targetRow[x] = value > 0.0f ? value * scale : 0.0f;
        }
    }

    std::optional<ActiveArea> active = resolveActiveArea(
        tiff.activeArea, QSize(width, height), sizes.top_margin, sizes.left_margin, sizes.height,
        sizes.width);
    if (active.has_value()) {
        loaded.hasActiveArea = true;
        loaded.activeArea = *active;
    }
    return loaded;
#else
    Q_UNUSED(tiff);
    throw std::runtime_error("读取 DNG 需要 LibRaw 支持，请安装 libraw-dev 后重新编译");
#endif
}

} // namespace fv

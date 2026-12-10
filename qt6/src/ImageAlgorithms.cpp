#include "ImageAlgorithms.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fv {
namespace {

constexpr double kAutoScales[] = {255.0, 1023.0, 4095.0, 16383.0, 65535.0};

inline float sanitizedFullScale(double fullScale)
{
    return static_cast<float>(fullScale > 0.0 ? fullScale : 1.0);
}

inline int levelForSample(float sample, float fullScale, float inverseSpan)
{
    if (!std::isfinite(sample))
        return 0;
    const float clipped = std::clamp(sample, 0.0f, fullScale);
    const int level = static_cast<int>(std::floor(clipped * inverseSpan));
    return std::clamp(level, 0, 255);
}

inline void addSample(std::array<qint64, kHistogramBins>& counts, float sample,
                      float inverseSpan)
{
    if (!std::isfinite(sample))
        return;
    double bin = std::floor(static_cast<double>(sample) * inverseSpan);
    bin = std::clamp(bin, 0.0, 255.0);
    ++counts[static_cast<int>(bin)];
}

} // namespace

QString normalizeBayerPattern(const QString& pattern)
{
    QString cleaned = pattern.toUpper();
    cleaned.remove(QLatin1Char(' '));
    if (cleaned == QLatin1String("RGGB") || cleaned == QLatin1String("BGGR")
        || cleaned == QLatin1String("GRBG") || cleaned == QLatin1String("GBRG")) {
        return cleaned;
    }
    return QStringLiteral("RGGB");
}

QString shiftBayerPattern(const QString& pattern, int top, int left)
{
    const QString grid = normalizeBayerPattern(pattern);
    QString shifted;
    shifted.reserve(4);
    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 2; ++col) {
            const int sourceRow = ((row + top) % 2 + 2) % 2;
            const int sourceCol = ((col + left) % 2 + 2) % 2;
            shifted.append(grid.at(sourceRow * 2 + sourceCol));
        }
    }
    return shifted;
}

ImageData debayerBayer(const FrameView& raw, const QString& pattern)
{
    ImageData result;
    if (!raw.isValid() || raw.channels != 1)
        return result;

    const int height = raw.height - (raw.height % 2);
    const int width = raw.width - (raw.width % 2);
    if (height <= 0 || width <= 0)
        return result;

    const QString grid = normalizeBayerPattern(pattern);
    const int rIndex = grid.indexOf(QLatin1Char('R'));
    const int bIndex = grid.indexOf(QLatin1Char('B'));
    const int g1Index = grid.indexOf(QLatin1Char('G'));
    const int g2Index = grid.indexOf(QLatin1Char('G'), g1Index + 1);

    result.width = width / 2;
    result.height = height / 2;
    result.channels = 3;
    result.samples.resize(result.pixelCount() * 3);

    const int rRow = rIndex / 2;
    const int rCol = rIndex % 2;
    const int bRow = bIndex / 2;
    const int bCol = bIndex % 2;
    const int g1Row = g1Index / 2;
    const int g1Col = g1Index % 2;
    const int g2Row = g2Index / 2;
    const int g2Col = g2Index % 2;

    float* out = result.samples.data();
    for (int y = 0; y < result.height; ++y) {
        const float* row0 = raw.row(2 * y);
        const float* row1 = raw.row(2 * y + 1);
        for (int x = 0; x < result.width; ++x) {
            const int sx = 2 * x;
            const float red = (rRow == 0 ? row0 : row1)[sx + rCol];
            const float green1 = (g1Row == 0 ? row0 : row1)[sx + g1Col];
            const float green2 = (g2Row == 0 ? row0 : row1)[sx + g2Col];
            const float blue = (bRow == 0 ? row0 : row1)[sx + bCol];
            out[0] = red;
            out[1] = (green1 + green2) * 0.5f;
            out[2] = blue;
            out += 3;
        }
    }
    return result;
}

QImage normalizeForDisplay(const FrameView& view, double fullScale)
{
    if (!view.isValid())
        return QImage();

    const double span = scaleSpan(fullScale > 0.0 ? fullScale : 1.0);
    const float fs = sanitizedFullScale(fullScale);
    const float inverseSpan = static_cast<float>(kHistogramBins / span);

    if (view.channels == 3) {
        QImage image(view.width, view.height, QImage::Format_RGB888);
        for (int y = 0; y < view.height; ++y) {
            const float* source = view.row(y);
            uchar* target = image.scanLine(y);
            for (int x = 0; x < view.width; ++x) {
                const int offset = x * 3;
                target[offset] = static_cast<uchar>(
                    levelForSample(source[offset], fs, inverseSpan));
                target[offset + 1] = static_cast<uchar>(
                    levelForSample(source[offset + 1], fs, inverseSpan));
                target[offset + 2] = static_cast<uchar>(
                    levelForSample(source[offset + 2], fs, inverseSpan));
            }
        }
        return image;
    }

    QImage image(view.width, view.height, QImage::Format_Grayscale8);
    for (int y = 0; y < view.height; ++y) {
        const float* source = view.row(y);
        uchar* target = image.scanLine(y);
        for (int x = 0; x < view.width; ++x)
            target[x] = static_cast<uchar>(levelForSample(source[x], fs, inverseSpan));
    }
    return image;
}

HistogramCounts computeHistogramMap(const FrameView& view, double fullScale)
{
    HistogramCounts histogram;
    if (!view.isValid())
        return histogram;

    const double span = scaleSpan(fullScale > 0.0 ? fullScale : 1.0);
    const float inverseSpan = static_cast<float>(kHistogramBins / span);

    if (view.channels == 1) {
        histogram.grayscale = true;
        for (int y = 0; y < view.height; ++y) {
            const float* source = view.row(y);
            for (int x = 0; x < view.width; ++x)
                addSample(histogram.r, source[x], inverseSpan);
        }
        return histogram;
    }

    for (int y = 0; y < view.height; ++y) {
        const float* source = view.row(y);
        for (int x = 0; x < view.width; ++x) {
            addSample(histogram.r, source[x * 3], inverseSpan);
            addSample(histogram.g, source[x * 3 + 1], inverseSpan);
            addSample(histogram.b, source[x * 3 + 2], inverseSpan);
        }
    }
    return histogram;
}

HistogramCounts computeBayerHistogramMap(const FrameView& view, const QString& pattern,
                                         double fullScale)
{
    HistogramCounts histogram;
    if (!view.isValid() || view.channels != 1)
        return histogram;

    const QString grid = normalizeBayerPattern(pattern);
    const double span = scaleSpan(fullScale > 0.0 ? fullScale : 1.0);
    const float inverseSpan = static_cast<float>(kHistogramBins / span);

    for (int y = 0; y < view.height; ++y) {
        const float* source = view.row(y);
        const int rowOffset = (y & 1) * 2;
        for (int x = 0; x < view.width; ++x) {
            const QChar color = grid.at(rowOffset + (x & 1));
            if (color == QLatin1Char('R'))
                addSample(histogram.r, source[x], inverseSpan);
            else if (color == QLatin1Char('G'))
                addSample(histogram.g, source[x], inverseSpan);
            else
                addSample(histogram.b, source[x], inverseSpan);
        }
    }
    return histogram;
}

HistogramCounts computeBayerHistogramMap(const QImage& image, const QString& pattern,
                                         double fullScale)
{
    HistogramCounts histogram;
    if (image.isNull())
        return histogram;

    QImage source = image;
    if (source.format() != QImage::Format_Grayscale8 && source.format() != QImage::Format_RGB888)
        source = source.convertToFormat(QImage::Format_RGB888);
    if (source.isNull())
        return histogram;

    const QString grid = normalizeBayerPattern(pattern);
    const double span = scaleSpan(fullScale > 0.0 ? fullScale : 1.0);
    const float inverseSpan = static_cast<float>(kHistogramBins / span);
    const bool grayscale = source.format() == QImage::Format_Grayscale8;

    for (int y = 0; y < source.height(); ++y) {
        const uchar* row = source.constScanLine(y);
        const int rowOffset = (y & 1) * 2;
        for (int x = 0; x < source.width(); ++x) {
            const float value = grayscale ? static_cast<float>(row[x])
                                          : static_cast<float>(row[x * 3]);
            const QChar color = grid.at(rowOffset + (x & 1));
            if (color == QLatin1Char('R'))
                addSample(histogram.r, value, inverseSpan);
            else if (color == QLatin1Char('G'))
                addSample(histogram.g, value, inverseSpan);
            else
                addSample(histogram.b, value, inverseSpan);
        }
    }
    return histogram;
}

HistogramCounts computeHistogramMap(const QImage& image, double fullScale, bool grayscale)
{
    HistogramCounts histogram;
    if (image.isNull())
        return histogram;

    QImage source = image;
    if (source.format() != QImage::Format_Grayscale8 && source.format() != QImage::Format_RGB888)
        source = source.convertToFormat(QImage::Format_RGB888);
    if (source.isNull())
        return histogram;

    const double span = scaleSpan(fullScale > 0.0 ? fullScale : 1.0);
    const float inverseSpan = static_cast<float>(kHistogramBins / span);
    if (source.format() == QImage::Format_Grayscale8)
        grayscale = true;
    histogram.grayscale = grayscale;

    for (int y = 0; y < source.height(); ++y) {
        const uchar* row = source.constScanLine(y);
        if (grayscale) {
            for (int x = 0; x < source.width(); ++x) {
                const float value = source.format() == QImage::Format_Grayscale8
                    ? static_cast<float>(row[x])
                    : static_cast<float>(row[x * 3]);
                addSample(histogram.r, value, inverseSpan);
            }
        } else {
            for (int x = 0; x < source.width(); ++x) {
                addSample(histogram.r, static_cast<float>(row[x * 3]), inverseSpan);
                addSample(histogram.g, static_cast<float>(row[x * 3 + 1]), inverseSpan);
                addSample(histogram.b, static_cast<float>(row[x * 3 + 2]), inverseSpan);
            }
        }
    }
    return histogram;
}

QVector<QPair<double, double>> histogramBinRanges(double fullScale)
{
    const double span = scaleSpan(fullScale > 0.0 ? fullScale : 1.0);
    const double width = span / kHistogramBins;
    QVector<QPair<double, double>> ranges;
    ranges.reserve(kHistogramBins);
    for (int index = 0; index < kHistogramBins; ++index) {
        if (fullScale >= 255.0) {
            const int low = static_cast<int>(index * width);
            const int high = static_cast<int>((index + 1) * width) - 1;
            ranges.append(qMakePair(static_cast<double>(low), static_cast<double>(high)));
        } else {
            ranges.append(qMakePair(index * width, (index + 1) * width));
        }
    }
    return ranges;
}

QString formatLevel(double value, double fullScale)
{
    if (fullScale < 255.0)
        return QString::number(value, 'f', 4);
    return QString::number(static_cast<long long>(value));
}

double detectFullScale(const FrameView& view)
{
    if (!view.isValid())
        return kDisplayMax;

    float peak = -std::numeric_limits<float>::infinity();
    for (int y = 0; y < view.height; ++y) {
        const float* row = view.row(y);
        const int samples = view.width * view.channels;
        for (int index = 0; index < samples; ++index) {
            const float value = row[index];
            if (std::isfinite(value))
                peak = std::max(peak, value);
        }
    }
    if (!std::isfinite(peak))
        return kDisplayMax;
    if (peak <= 1.0f)
        return 1.0;
    for (double scale : kAutoScales) {
        if (peak <= scale)
            return scale;
    }
    return static_cast<double>(peak);
}

double scaleSpan(double fullScale)
{
    return fullScale >= 255.0 ? fullScale + 1.0 : fullScale;
}

double displayScale(QSize frameSize, QSize canvasSize, double zoom, bool enlarge)
{
    const int width = std::max(1, frameSize.width());
    const int height = std::max(1, frameSize.height());
    const int maxWidth = std::max(1, canvasSize.width());
    const int maxHeight = std::max(1, canvasSize.height());
    double fit = std::min(static_cast<double>(maxWidth) / width,
                          static_cast<double>(maxHeight) / height);
    if (!enlarge)
        fit = std::min(fit, 1.0);
    return fit * zoom;
}

double nextZoom(double zoom, int direction, double step)
{
    const double next = direction > 0 ? zoom * step : zoom / step;
    return std::clamp(next, kMinZoom, kMaxZoom);
}

int reductionFactor(double scale, int limit)
{
    int factor = 1;
    while (factor * 2 <= limit && scale * factor * 2 <= 1.0)
        factor *= 2;
    return factor;
}

double imageAnchor(double position, int length)
{
    if (length <= 0)
        return 0.0;
    return std::clamp(position / length, 0.0, 1.0);
}

double anchorScrollFraction(double anchor, int length, int pointer)
{
    if (length <= 0)
        return 0.0;
    return std::clamp((anchor * length - pointer) / length, 0.0, 1.0);
}

int viewportOffset(double position, int viewLength, int totalLength)
{
    const double maximum = std::max(0, totalLength - viewLength);
    return static_cast<int>(std::min(std::max(0.0, position), maximum));
}

QRectF viewportBox(QPointF offset, QSize view, QSize displaySize, QSize sourceSize)
{
    const int width = displaySize.width();
    const int height = displaySize.height();
    const int sourceWidth = sourceSize.width();
    const int sourceHeight = sourceSize.height();
    if (width <= 0 || height <= 0)
        return QRectF(0.0, 0.0, sourceWidth, sourceHeight);

    const double sx = static_cast<double>(sourceWidth) / width;
    const double sy = static_cast<double>(sourceHeight) / height;
    const double left = std::clamp(offset.x() * sx, 0.0, static_cast<double>(sourceWidth));
    const double top = std::clamp(offset.y() * sy, 0.0, static_cast<double>(sourceHeight));
    const double right = std::clamp((offset.x() + view.width()) * sx,
                                    left, static_cast<double>(sourceWidth));
    const double bottom = std::clamp((offset.y() + view.height()) * sy,
                                     top, static_cast<double>(sourceHeight));
    return QRectF(left, top, right - left, bottom - top);
}

QPoint viewportPixel(QPoint displayPosition, QSize displaySize, QSize imageSize)
{
    if (displaySize.width() <= 0 || displaySize.height() <= 0 || imageSize.width() <= 0
        || imageSize.height() <= 0 || displayPosition.x() < 0 || displayPosition.y() < 0
        || displayPosition.x() >= displaySize.width()
        || displayPosition.y() >= displaySize.height()) {
        return QPoint(-1, -1);
    }

    const int x = std::clamp(
        static_cast<int>(std::floor(static_cast<double>(displayPosition.x()) * imageSize.width()
                                    / displaySize.width())),
        0, imageSize.width() - 1);
    const int y = std::clamp(
        static_cast<int>(std::floor(static_cast<double>(displayPosition.y()) * imageSize.height()
                                    / displaySize.height())),
        0, imageSize.height() - 1);
    return QPoint(x, y);
}

std::optional<ActiveArea> resolveActiveArea(std::optional<ActiveArea> tagged, QSize rawShape,
                                            int topMargin, int leftMargin, int height, int width)
{
    ActiveArea candidate{topMargin, leftMargin, topMargin + height, leftMargin + width};
    if (tagged.has_value() && tagged->width() == width && tagged->height() == height)
        candidate = *tagged;

    if (candidate.isValid() && candidate.bottom <= rawShape.height()
        && candidate.right <= rawShape.width()) {
        return candidate;
    }
    return std::nullopt;
}

QString formatMetadataValue(const QString& text, int limit)
{
    const QString flattened = text.simplified();
    if (flattened.size() <= limit)
        return flattened;
    if (limit <= 0)
        return QString();
    return flattened.left(limit - 1) + QChar(0x2026);
}

QString formatMetadataValue(const QByteArray& bytes, int limit)
{
    QString text;
    bool printable = true;
    for (char raw : bytes) {
        const unsigned char value = static_cast<unsigned char>(raw);
        if (value == 0)
            continue;
        if ((value < 0x20 && value != '\t' && value != '\n' && value != '\r')
            || (value >= 0x7f && value <= 0x9f) || value == 0xa0) {
            printable = false;
            break;
        }
        text.append(QChar(value));
    }

    if (!printable)
        text = QString::fromLatin1(bytes.toHex(' '));
    return formatMetadataValue(text, limit);
}

} // namespace fv

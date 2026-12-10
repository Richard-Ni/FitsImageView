#pragma once

#include <QByteArray>
#include <QSize>
#include <QString>
#include <QVector>

#include <cstddef>
#include <vector>

namespace fv {

/// A decoded frame in the viewer's float sample space: 1 channel (Bayer or
/// monochrome) or 3 interleaved channels (RGB).
struct ImageData {
    int width = 0;
    int height = 0;
    int channels = 1;
    std::vector<float> samples;

    bool isEmpty() const { return width <= 0 || height <= 0 || samples.empty(); }
    std::size_t pixelCount() const
    {
        return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    }
    std::size_t sampleCount() const
    {
        return pixelCount() * static_cast<std::size_t>(channels);
    }
};

/// (top, left, bottom, right) rectangle, matching the DNG ActiveArea tag and
/// the Python viewer's tuple order.
struct ActiveArea {
    int top = 0;
    int left = 0;
    int bottom = 0;
    int right = 0;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
    bool isValid() const { return top >= 0 && left >= 0 && top < bottom && left < right; }

    bool operator==(const ActiveArea& other) const
    {
        return top == other.top && left == other.left && bottom == other.bottom
            && right == other.right;
    }
    bool operator!=(const ActiveArea& other) const { return !(*this == other); }
};

/// A non-owning rectangular window into an ImageData.  Cropping the DNG active
/// area is a view, not a copy, which keeps the full raw frame cheap to keep.
struct FrameView {
    const ImageData* image = nullptr;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int channels = 1;

    bool isValid() const
    {
        return image != nullptr && width > 0 && height > 0
            && x >= 0 && y >= 0 && x + width <= image->width && y + height <= image->height
            && (channels == 1 || channels == 3) && channels <= image->channels;
    }

    const float* row(int r) const
    {
        const std::size_t stride = static_cast<std::size_t>(image->width) * image->channels;
        return image->samples.data() + (static_cast<std::size_t>(y + r) * stride)
            + static_cast<std::size_t>(x) * channels;
    }

    const float* at(int r, int c) const { return row(r) + static_cast<std::size_t>(c) * channels; }

    QSize size() const { return QSize(width, height); }
};

struct MetadataRow {
    QString group;
    QString keyword;
    QString value;
    QString comment;
};

struct LoadedImage {
    ImageData image;
    QString pattern = QStringLiteral("RGGB");
    bool isRgb = false;
    /// True only when the source is a single-channel CFA/Bayer frame.
    bool isBayer = false;
    QVector<MetadataRow> metadata;
    bool hasActiveArea = false;
    ActiveArea activeArea;
};

} // namespace fv

#pragma once

#include "ImageTypes.h"

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

#include <array>
#include <optional>

namespace fv {

constexpr double kDisplayMax = 16383.0;
constexpr double kZoomStep = 1.2;
constexpr double kMinZoom = 0.05;
constexpr double kMaxZoom = 32.0;
constexpr int kHistogramBins = 256;
constexpr int kMetadataValueLimit = 160;

/// Counts for all three displayed channels.  For a monochrome/Bayer frame the
/// three arrays are identical, mirroring the Python viewer.
struct HistogramCounts {
    std::array<qint64, kHistogramBins> r{};
    std::array<qint64, kHistogramBins> g{};
    std::array<qint64, kHistogramBins> b{};
    /// True for a single-channel grayscale frame; only `r` is populated.
    bool grayscale = false;
};

// ---- Bayer -------------------------------------------------------------

QString normalizeBayerPattern(const QString& pattern);
QString shiftBayerPattern(const QString& pattern, int top, int left);

/// Simple 2x2 Bayer decode (half resolution), preserving sample values.  Both
/// green samples are averaged; no interpolation is performed.
ImageData debayerBayer(const FrameView& raw, const QString& pattern);

// ---- Display / histogram ----------------------------------------------

/// Map samples onto 8-bit levels for a given full-scale value.  Overflow
/// saturates instead of wrapping; non-finite samples become 0.
QImage normalizeForDisplay(const FrameView& view, double fullScale = kDisplayMax);

HistogramCounts computeHistogramMap(const FrameView& view, double fullScale = kDisplayMax);

/// Histogram of a Bayer frame, assigning samples to R/G/B by the 2x2 CFA
/// pattern at the frame's origin (pass the pattern already shifted for crops).
HistogramCounts computeBayerHistogramMap(const FrameView& view, const QString& pattern,
                                         double fullScale = kDisplayMax);

/// Same CFA split for an already-rendered image; the red channel carries the
/// stretched value (MTF output for a Bayer frame is replicated grayscale).
HistogramCounts computeBayerHistogramMap(const QImage& image, const QString& pattern,
                                         double fullScale = 255.0);

/// Histogram of an already-rendered 8-bit image (used by the MTF preview).
/// `grayscale` forces one Gray channel for RGB images that hold replicated
/// grayscale data.
HistogramCounts computeHistogramMap(const QImage& image, double fullScale = 255.0,
                                    bool grayscale = false);

/// 256 [low, high] pairs.  Integer ranges are inclusive and truncated the same
/// way as the Python implementation.
QVector<QPair<double, double>> histogramBinRanges(double fullScale = kDisplayMax);

QString formatLevel(double value, double fullScale);

/// Full-scale guess used by the "Auto" range option.
double detectFullScale(const FrameView& view);

/// Width of the value space: integer ranges cover fullScale + 1 levels.
double scaleSpan(double fullScale);

// ---- Geometry ----------------------------------------------------------

double displayScale(QSize frameSize, QSize canvasSize, double zoom = 1.0, bool enlarge = true);
double nextZoom(double zoom, int direction, double step = kZoomStep);
int reductionFactor(double scale, int limit = 64);
double imageAnchor(double position, int length);
double anchorScrollFraction(double anchor, int length, int pointer);
int viewportOffset(double position, int viewLength, int totalLength);
QRectF viewportBox(QPointF offset, QSize view, QSize displaySize, QSize sourceSize);

/// Map a display-space position to the source image pixel under it.  Returns
/// (-1, -1) when the position is outside the displayed image.
QPoint viewportPixel(QPoint displayPosition, QSize displaySize, QSize imageSize);

std::optional<ActiveArea> resolveActiveArea(std::optional<ActiveArea> tagged, QSize rawShape,
                                            int topMargin, int leftMargin, int height, int width);

// ---- Metadata formatting ----------------------------------------------

QString formatMetadataValue(const QString& text, int limit = kMetadataValueLimit);
QString formatMetadataValue(const QByteArray& bytes, int limit = kMetadataValueLimit);

} // namespace fv

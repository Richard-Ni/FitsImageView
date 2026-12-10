#pragma once

#include "ImageTypes.h"

#include <QImage>
#include <QString>

#include <array>
#include <cstdint>

namespace fv {

/// Parameters recovered by edssdk's per-channel MTF analysis, kept for status
/// tooltips and tests.
struct MtfInfo {
    int dataBits = 0;
    std::array<uint16_t, 3> shadows{};
    std::array<uint16_t, 3> highlights{};
    std::array<float, 3> midtones{};
};

struct MtfOutcome {
    bool ok = false;
    QString error;
    QImage image;
    MtfInfo info;
};

/// True when this build compiled edssdk's eds_rgb_stretch/eds_histogram.
bool mtfStretchAvailable();

/// Apply edssdk's RGB48 MTF stretch to the current frame.
///
/// The viewer's float samples are converted to the native DN space selected by
/// `fullScale` (8/10/12/14/16-bit), grayscale frames are replicated to RGB, and
/// the result is returned as an RGB24 image.  edssdk's default MTF parameters
/// are used (target background 0.25, clipping point -2.8, min MAD 1.0).
MtfOutcome mtfStretch(const FrameView& view, double fullScale);

} // namespace fv

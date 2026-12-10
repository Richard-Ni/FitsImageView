#pragma once

#include "ImageTypes.h"

#include <QString>

namespace fv {

/// Dispatch on the file suffix: .dng goes through LibRaw, everything else is
/// opened as FITS, matching the Python viewer.
LoadedImage loadImage(const QString& path);

} // namespace fv

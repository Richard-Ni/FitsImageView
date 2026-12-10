#pragma once

#include "ImageTypes.h"

#include <QString>

namespace fv {

/// Decode a DNG file with LibRaw.  Throws std::runtime_error with a
/// user-facing message on failure.
LoadedImage loadDng(const QString& path);

/// True when this build was compiled with LibRaw support.
bool dngSupportAvailable();

} // namespace fv

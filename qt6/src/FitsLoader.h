#pragma once

#include "ImageTypes.h"

#include <QString>
#include <QVector>

namespace fv {

struct HeaderCard {
    QString keyword;
    QString value;
    QString comment;
};

/// Parse one 80-column FITS header card into keyword/value/comment.
HeaderCard parseFitsCard(const QString& card);

/// Decode the first displayable image HDU of a FITS file.  Throws
/// std::runtime_error with a user-facing message on failure.
LoadedImage loadFits(const QString& path);

} // namespace fv

#pragma once

#include "ImageTypes.h"

#include <QString>
#include <QVector>

#include <optional>

namespace fv {

struct TiffMetadata {
    bool ok = false;
    QVector<MetadataRow> rows;
    std::optional<ActiveArea> activeArea;
};

/// Read the TIFF/DNG tags used by the "File Header" tab: IFD0, the raw
/// SubIFDs and the EXIF IFD.  Failures simply yield an empty result so a
/// damaged tag table can never stop an image from being decoded.
TiffMetadata readTiffMetadata(const QString& path);

QString tiffTagName(quint16 tag);

} // namespace fv

#include "TiffReader.h"

#include "ImageAlgorithms.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <system_error>

namespace fv {
namespace {

constexpr quint16 kTagSubIfds = 330;
constexpr quint16 kTagExifIfd = 34665;
constexpr quint16 kTagActiveArea = 50829;
constexpr int kMaxIfdCount = 32;
constexpr quint64 kMaxValueBytes = 32ull * 1024 * 1024;

struct Entry {
    quint16 tag = 0;
    quint16 type = 0;
    quint32 count = 0;
    QByteArray data;
};

struct Ifd {
    QVector<Entry> entries;
};

int typeSize(quint16 type)
{
    switch (type) {
    case 1: // BYTE
    case 2: // ASCII
    case 6: // SBYTE
    case 7: // UNDEFINED
        return 1;
    case 3: // SHORT
    case 8: // SSHORT
        return 2;
    case 4: // LONG
    case 9: // SLONG
    case 11: // FLOAT
    case 13: // IFD
        return 4;
    case 5: // RATIONAL
    case 10: // SRATIONAL
    case 12: // DOUBLE
        return 8;
    default:
        return 0;
    }
}

quint16 readU16(const char* data, bool little)
{
    const auto* bytes = reinterpret_cast<const unsigned char*>(data);
    if (little)
        return static_cast<quint16>(bytes[0] | (bytes[1] << 8));
    return static_cast<quint16>((bytes[0] << 8) | bytes[1]);
}

quint32 readU32(const char* data, bool little)
{
    const auto* bytes = reinterpret_cast<const unsigned char*>(data);
    if (little) {
        return static_cast<quint32>(bytes[0]) | (static_cast<quint32>(bytes[1]) << 8)
            | (static_cast<quint32>(bytes[2]) << 16) | (static_cast<quint32>(bytes[3]) << 24);
    }
    return (static_cast<quint32>(bytes[0]) << 24) | (static_cast<quint32>(bytes[1]) << 16)
        | (static_cast<quint32>(bytes[2]) << 8) | static_cast<quint32>(bytes[3]);
}

quint64 readU64(const char* data, bool little)
{
    const quint32 low = readU32(data + (little ? 0 : 4), little);
    const quint32 high = readU32(data + (little ? 4 : 0), little);
    return (static_cast<quint64>(high) << 32) | low;
}

QVector<quint64> readOffsetList(const Entry& entry, bool little)
{
    QVector<quint64> values;
    if (entry.type != 4 && entry.type != 13 && entry.type != 3)
        return values;
    const int size = typeSize(entry.type);
    const int count = static_cast<int>(std::min<quint32>(entry.count, 256));
    for (int index = 0; index < count; ++index) {
        const char* item = entry.data.constData() + index * size;
        if (entry.data.size() < (index + 1) * size)
            break;
        values.append(entry.type == 3 ? readU16(item, little) : readU32(item, little));
    }
    return values;
}

QVector<qint64> readIntegerList(const Entry& entry, bool little)
{
    QVector<qint64> values;
    const int size = typeSize(entry.type);
    if (size == 0)
        return values;
    const int count = static_cast<int>(std::min<quint32>(entry.count, 4096));
    for (int index = 0; index < count; ++index) {
        if (entry.data.size() < (index + 1) * size)
            break;
        const char* item = entry.data.constData() + index * size;
        switch (entry.type) {
        case 1:
            values.append(static_cast<unsigned char>(*item));
            break;
        case 3:
            values.append(readU16(item, little));
            break;
        case 6:
            values.append(static_cast<signed char>(*item));
            break;
        case 8:
            values.append(static_cast<qint16>(readU16(item, little)));
            break;
        case 4:
        case 13:
            values.append(readU32(item, little));
            break;
        case 9:
            values.append(static_cast<qint32>(readU32(item, little)));
            break;
        default:
            break;
        }
    }
    return values;
}

QString shortestNumber(double value)
{
    if (!std::isfinite(value))
        return QString::number(value);
    char buffer[64] = {0};
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer) - 1, value);
    if (result.ec != std::errc())
        return QString::number(value, 'g', 17);
    QString text = QString::fromLatin1(buffer, static_cast<int>(result.ptr - buffer));
    if (!text.contains(QLatin1Char('.')) && !text.contains(QLatin1Char('e'))
        && !text.contains(QLatin1Char('E'))) {
        text.append(QStringLiteral(".0"));
    }
    return text;
}

QString formatUnsignedList(const QVector<qint64>& values)
{
    QStringList parts;
    const int shown = std::min<int>(values.size(), 64);
    for (int index = 0; index < shown; ++index)
        parts.append(QString::number(values.at(index)));
    if (values.size() > shown)
        parts.append(QStringLiteral("..."));
    return parts.join(QStringLiteral(", "));
}

QString formatFloatList(const Entry& entry, bool little)
{
    QStringList parts;
    const int size = typeSize(entry.type);
    const int count = static_cast<int>(std::min<quint32>(entry.count, 64));
    for (int index = 0; index < count; ++index) {
        if (entry.data.size() < (index + 1) * size)
            break;
        const char* item = entry.data.constData() + index * size;
        if (entry.type == 11) {
            const quint32 bits = readU32(item, little);
            float value = 0.0f;
            std::memcpy(&value, &bits, sizeof(value));
            parts.append(shortestNumber(static_cast<double>(value)));
        } else {
            const quint64 bits = readU64(item, little);
            double value = 0.0;
            std::memcpy(&value, &bits, sizeof(value));
            parts.append(shortestNumber(value));
        }
    }
    if (entry.count > static_cast<quint32>(count))
        parts.append(QStringLiteral("..."));
    return parts.join(QStringLiteral(", "));
}

QString formatRationalList(const Entry& entry, bool little, bool isSigned)
{
    QStringList parts;
    const int count = static_cast<int>(std::min<quint32>(entry.count, 64));
    for (int index = 0; index < count; ++index) {
        if (entry.data.size() < (index + 1) * 8)
            break;
        const char* item = entry.data.constData() + index * 8;
        const qint64 numerator = isSigned ? static_cast<qint32>(readU32(item, little))
                                          : static_cast<qint64>(readU32(item, little));
        const qint64 denominator = isSigned ? static_cast<qint32>(readU32(item + 4, little))
                                            : static_cast<qint64>(readU32(item + 4, little));
        parts.append(denominator == 0 ? QStringLiteral("nan")
                                      : shortestNumber(static_cast<double>(numerator)
                                                       / static_cast<double>(denominator)));
    }
    return parts.join(QStringLiteral(", "));
}

QString formatEntry(const Entry& entry, bool little)
{
    if (entry.data.isEmpty() && entry.count > 0)
        return QString();

    switch (entry.type) {
    case 2: { // ASCII
        QByteArray text = entry.data;
        const int nul = text.indexOf('\0');
        if (nul >= 0)
            text.truncate(nul);
        return formatMetadataValue(text);
    }
    case 1:
    case 6:
    case 7:
        return formatMetadataValue(entry.data);
    case 3:
    case 4:
    case 8:
    case 9:
    case 13:
        return formatMetadataValue(formatUnsignedList(readIntegerList(entry, little)));
    case 5:
    case 10:
        return formatMetadataValue(formatRationalList(entry, little, entry.type == 10));
    case 11:
    case 12:
        return formatMetadataValue(formatFloatList(entry, little));
    default:
        return formatMetadataValue(QStringLiteral("(%1 bytes)").arg(entry.data.size()));
    }
}

class Reader
{
public:
    bool open(const QString& path)
    {
        m_file.setFileName(path);
        if (!m_file.open(QIODevice::ReadOnly))
            return false;

        const QByteArray header = readAt(0, 8);
        if (header.size() < 8)
            return false;
        if (header.startsWith("II"))
            m_little = true;
        else if (header.startsWith("MM"))
            m_little = false;
        else
            return false;

        const quint16 magic = readU16(header.constData() + 2, m_little);
        if (magic == 43) // BigTIFF is not needed for the tags we show.
            return false;
        if (magic != 42)
            return false;
        m_ifd0 = readU32(header.constData() + 4, m_little);
        return m_ifd0 != 0;
    }

    TiffMetadata read()
    {
        TiffMetadata metadata;
        if (m_ifd0 == 0)
            return metadata;

        Ifd mainIfd;
        if (!readIfd(m_ifd0, mainIfd))
            return metadata;

        QVector<Ifd> subIfds;
        const Entry* subEntry = findEntry(mainIfd, kTagSubIfds);
        if (subEntry) {
            QVector<quint64> offsets = readOffsetList(*subEntry, m_little);
            offsets = offsets.mid(0, 8);
            for (quint64 offset : offsets) {
                Ifd subIfd;
                if (offset != 0 && readIfd(static_cast<quint32>(offset), subIfd))
                    subIfds.append(subIfd);
            }
        }

        Ifd exifIfd;
        bool hasExif = false;
        if (const Entry* exifEntry = findEntry(mainIfd, kTagExifIfd)) {
            const QVector<quint64> offsets = readOffsetList(*exifEntry, m_little);
            if (!offsets.isEmpty() && offsets.first() != 0)
                hasExif = readIfd(static_cast<quint32>(offsets.first()), exifIfd);
        }

        appendRows(metadata.rows, mainIfd, QStringLiteral("IFD0"));
        for (int index = 0; index < subIfds.size(); ++index)
            appendRows(metadata.rows, subIfds.at(index), QStringLiteral("SubIFD%1").arg(index));
        if (hasExif)
            appendRows(metadata.rows, exifIfd, QStringLiteral("Exif"));

        // Same candidate order as the Python viewer: SubIFD tags first.
        for (const Ifd& ifd : subIfds) {
            if (metadata.activeArea.has_value())
                break;
            metadata.activeArea = activeAreaFrom(ifd);
        }
        if (!metadata.activeArea.has_value())
            metadata.activeArea = activeAreaFrom(mainIfd);

        metadata.ok = true;
        return metadata;
    }

private:
    QByteArray readAt(quint64 offset, qint64 size)
    {
        if (size <= 0 || !m_file.isOpen())
            return QByteArray();
        if (!m_file.seek(static_cast<qint64>(offset)))
            return QByteArray();
        return m_file.read(size);
    }

    bool readIfd(quint32 offset, Ifd& ifd)
    {
        if (offset == 0 || m_seenIfds.contains(offset) || m_seenIfds.size() >= kMaxIfdCount)
            return false;
        m_seenIfds.insert(offset);

        const QByteArray countBytes = readAt(offset, 2);
        if (countBytes.size() < 2)
            return false;
        const quint16 count = readU16(countBytes.constData(), m_little);
        if (count == 0 || count > 4096)
            return false;

        const QByteArray entries = readAt(static_cast<quint64>(offset) + 2, count * 12);
        if (entries.size() < count * 12)
            return false;

        ifd.entries.reserve(count);
        for (quint16 index = 0; index < count; ++index) {
            const char* raw = entries.constData() + index * 12;
            Entry entry;
            entry.tag = readU16(raw, m_little);
            entry.type = readU16(raw + 2, m_little);
            entry.count = readU32(raw + 4, m_little);

            const int elementSize = typeSize(entry.type);
            if (elementSize == 0)
                continue;
            const quint64 byteCount = static_cast<quint64>(elementSize) * entry.count;
            if (byteCount == 0 || byteCount > kMaxValueBytes) {
                ifd.entries.append(entry);
                continue;
            }
            if (byteCount <= 4) {
                entry.data = QByteArray(raw + 8, static_cast<int>(byteCount));
            } else {
                entry.data = readAt(readU32(raw + 8, m_little), static_cast<qint64>(byteCount));
            }
            ifd.entries.append(entry);
        }
        return true;
    }

    static const Entry* findEntry(const Ifd& ifd, quint16 tag)
    {
        for (const Entry& entry : ifd.entries) {
            if (entry.tag == tag)
                return &entry;
        }
        return nullptr;
    }

    void appendRows(QVector<MetadataRow>& rows, const Ifd& ifd, const QString& group)
    {
        for (const Entry& entry : ifd.entries) {
            rows.append(MetadataRow{group, tiffTagName(entry.tag), formatEntry(entry, m_little),
                                    QString()});
        }
    }

    std::optional<ActiveArea> activeAreaFrom(const Ifd& ifd) const
    {
        const Entry* entry = findEntry(ifd, kTagActiveArea);
        if (!entry || entry->count != 4)
            return std::nullopt;
        const QVector<qint64> values = readIntegerList(*entry, m_little);
        if (values.size() != 4)
            return std::nullopt;
        ActiveArea area{static_cast<int>(values[0]), static_cast<int>(values[1]),
                        static_cast<int>(values[2]), static_cast<int>(values[3])};
        return area.isValid() ? std::optional<ActiveArea>(area) : std::nullopt;
    }

    QFile m_file;
    bool m_little = true;
    quint32 m_ifd0 = 0;
    QSet<quint32> m_seenIfds;
};

QHash<quint16, QString> buildTagNames()
{
    QHash<quint16, QString> names;
    names.insert(254, QStringLiteral("NewSubfileType"));
    names.insert(256, QStringLiteral("ImageWidth"));
    names.insert(257, QStringLiteral("ImageLength"));
    names.insert(258, QStringLiteral("BitsPerSample"));
    names.insert(259, QStringLiteral("Compression"));
    names.insert(262, QStringLiteral("PhotometricInterpretation"));
    names.insert(271, QStringLiteral("Make"));
    names.insert(272, QStringLiteral("Model"));
    names.insert(273, QStringLiteral("StripOffsets"));
    names.insert(274, QStringLiteral("Orientation"));
    names.insert(277, QStringLiteral("SamplesPerPixel"));
    names.insert(278, QStringLiteral("RowsPerStrip"));
    names.insert(279, QStringLiteral("StripByteCounts"));
    names.insert(282, QStringLiteral("XResolution"));
    names.insert(283, QStringLiteral("YResolution"));
    names.insert(284, QStringLiteral("PlanarConfiguration"));
    names.insert(296, QStringLiteral("ResolutionUnit"));
    names.insert(305, QStringLiteral("Software"));
    names.insert(306, QStringLiteral("DateTime"));
    names.insert(315, QStringLiteral("Artist"));
    names.insert(330, QStringLiteral("SubIFDs"));
    names.insert(339, QStringLiteral("SampleFormat"));
    names.insert(700, QStringLiteral("XMP"));
    names.insert(34665, QStringLiteral("ExifIFD"));
    names.insert(33421, QStringLiteral("CFARepeatPatternDim"));
    names.insert(33422, QStringLiteral("CFAPattern"));
    names.insert(33434, QStringLiteral("ExposureTime"));
    names.insert(33437, QStringLiteral("FNumber"));
    names.insert(34855, QStringLiteral("ISOSpeedRatings"));
    names.insert(36867, QStringLiteral("DateTimeOriginal"));
    names.insert(36880, QStringLiteral("OffsetTime"));
    names.insert(36881, QStringLiteral("OffsetTimeOriginal"));
    names.insert(36882, QStringLiteral("OffsetTimeDigitized"));
    names.insert(37386, QStringLiteral("FocalLength"));
    names.insert(37500, QStringLiteral("MakerNote"));
    names.insert(42036, QStringLiteral("LensModel"));
    names.insert(50706, QStringLiteral("DNGVersion"));
    names.insert(50707, QStringLiteral("DNGBackwardVersion"));
    names.insert(50708, QStringLiteral("UniqueCameraModel"));
    names.insert(50709, QStringLiteral("LocalizedCameraModel"));
    names.insert(50710, QStringLiteral("CFAPlaneColor"));
    names.insert(50711, QStringLiteral("CFALayout"));
    names.insert(50712, QStringLiteral("LinearizationTable"));
    names.insert(50713, QStringLiteral("BlackLevelRepeatDim"));
    names.insert(50714, QStringLiteral("BlackLevel"));
    names.insert(50715, QStringLiteral("BlackLevelDeltaH"));
    names.insert(50716, QStringLiteral("BlackLevelDeltaV"));
    names.insert(50717, QStringLiteral("WhiteLevel"));
    names.insert(50718, QStringLiteral("DefaultScale"));
    names.insert(50719, QStringLiteral("DefaultCropOrigin"));
    names.insert(50720, QStringLiteral("DefaultCropSize"));
    names.insert(50721, QStringLiteral("ColorMatrix1"));
    names.insert(50722, QStringLiteral("ColorMatrix2"));
    names.insert(50723, QStringLiteral("CameraCalibration1"));
    names.insert(50724, QStringLiteral("CameraCalibration2"));
    names.insert(50725, QStringLiteral("ReductionMatrix1"));
    names.insert(50726, QStringLiteral("ReductionMatrix2"));
    names.insert(50727, QStringLiteral("AnalogBalance"));
    names.insert(50728, QStringLiteral("AsShotNeutral"));
    names.insert(50729, QStringLiteral("AsShotWhiteXY"));
    names.insert(50730, QStringLiteral("BaselineExposure"));
    names.insert(50731, QStringLiteral("BaselineNoise"));
    names.insert(50732, QStringLiteral("BaselineSharpness"));
    names.insert(50733, QStringLiteral("BayerGreenSplit"));
    names.insert(50734, QStringLiteral("LinearResponseLimit"));
    names.insert(50735, QStringLiteral("CameraSerialNumber"));
    names.insert(50736, QStringLiteral("LensInfo"));
    names.insert(50737, QStringLiteral("ChromaBlurRadius"));
    names.insert(50738, QStringLiteral("AntiAliasStrength"));
    names.insert(50740, QStringLiteral("DNGPrivateData"));
    names.insert(50741, QStringLiteral("MakerNoteSafety"));
    names.insert(50778, QStringLiteral("CalibrationIlluminant1"));
    names.insert(50779, QStringLiteral("CalibrationIlluminant2"));
    names.insert(50780, QStringLiteral("BestQualityScale"));
    names.insert(50781, QStringLiteral("RawDataUniqueID"));
    names.insert(50827, QStringLiteral("OriginalRawFileName"));
    names.insert(50828, QStringLiteral("OriginalRawFileData"));
    names.insert(50829, QStringLiteral("ActiveArea"));
    names.insert(50830, QStringLiteral("MaskedAreas"));
    names.insert(50831, QStringLiteral("AsShotICCProfile"));
    names.insert(50832, QStringLiteral("AsShotPreProfileMatrix"));
    names.insert(50833, QStringLiteral("CurrentICCProfile"));
    names.insert(50834, QStringLiteral("CurrentPreProfileMatrix"));
    names.insert(51041, QStringLiteral("NoiseProfile"));
    names.insert(51043, QStringLiteral("TimeCodes"));
    names.insert(51044, QStringLiteral("FrameRate"));
    names.insert(51058, QStringLiteral("TStop"));
    names.insert(51081, QStringLiteral("ReelName"));
    names.insert(51089, QStringLiteral("OriginalDefaultFinalSize"));
    names.insert(51090, QStringLiteral("OriginalBestQualityFinalSize"));
    names.insert(51091, QStringLiteral("OriginalDefaultCropSize"));
    names.insert(51125, QStringLiteral("DefaultUserCrop"));
    return names;
}

} // namespace

QString tiffTagName(quint16 tag)
{
    static const QHash<quint16, QString> names = buildTagNames();
    const auto it = names.constFind(tag);
    if (it != names.constEnd())
        return it.value();
    return QStringLiteral("Tag %1").arg(tag);
}

TiffMetadata readTiffMetadata(const QString& path)
{
    Reader reader;
    if (!reader.open(path))
        return TiffMetadata();
    return reader.read();
}

} // namespace fv

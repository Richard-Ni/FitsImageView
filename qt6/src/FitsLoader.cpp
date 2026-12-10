#include "FitsLoader.h"

#include "ImageAlgorithms.h"

#include <QFile>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

#include <fitsio.h>

namespace fv {
namespace {

class FitsFile
{
public:
    FitsFile() = default;
    ~FitsFile() { close(); }

    void open(const QString& path)
    {
        int status = 0;
        const QByteArray encoded = QFile::encodeName(path);
        if (fits_open_file(&m_file, encoded.constData(), READONLY, &status) != 0)
            throw std::runtime_error(errorText(status).toStdString());
    }

    void close()
    {
        if (m_file) {
            int status = 0;
            fits_close_file(m_file, &status);
            m_file = nullptr;
        }
    }

    fitsfile* get() const { return m_file; }

    static QString errorText(int status)
    {
        char message[FLEN_ERRMSG] = {0};
        fits_get_errstatus(status, message);
        return QString::fromLatin1(message);
    }

private:
    fitsfile* m_file = nullptr;
};

void checkStatus(int status, const QString& context)
{
    if (status != 0)
        throw std::runtime_error(QStringLiteral("%1: %2").arg(context, FitsFile::errorText(status))
                                     .toStdString());
}

QString parseFitsString(const QString& text)
{
    QString result;
    for (int index = 1; index < text.size(); ++index) {
        const QChar character = text.at(index);
        if (character == QLatin1Char('\'')) {
            if (index + 1 < text.size() && text.at(index + 1) == QLatin1Char('\'')) {
                result.append(QLatin1Char('\''));
                ++index;
            } else {
                break;
            }
        } else {
            result.append(character);
        }
    }
    return result;
}

QString formatFitsNumber(const QString& token)
{
    QString normalized = token;
    normalized.replace(QLatin1Char('D'), QLatin1Char('E'));
    normalized.replace(QLatin1Char('d'), QLatin1Char('e'));

    const bool looksFloating = token.contains(QLatin1Char('.')) || token.contains(QLatin1Char('E'))
        || token.contains(QLatin1Char('e')) || token.contains(QLatin1Char('D'))
        || token.contains(QLatin1Char('d'));

    if (!looksFloating) {
        bool ok = false;
        const qlonglong integer = token.toLongLong(&ok);
        if (ok)
            return QString::number(integer);
    }

    bool ok = false;
    const double value = normalized.toDouble(&ok);
    if (!ok)
        return token;
    QString formatted = QString::number(value, 'g', 15);
    if (std::isfinite(value) && !formatted.contains(QLatin1Char('.'))
        && !formatted.contains(QLatin1Char('e')) && !formatted.contains(QLatin1Char('E'))) {
        formatted.append(QStringLiteral(".0"));
    }
    return formatted;
}

QString formatFitsValue(const QString& raw)
{
    const QString text = raw.trimmed();
    if (text.isEmpty())
        return QString();
    if (text.startsWith(QLatin1Char('\'')))
        return formatMetadataValue(parseFitsString(text));
    if (text == QLatin1String("T") || text == QLatin1String("F"))
        return text;

    if (text.startsWith(QLatin1Char('(')) && text.endsWith(QLatin1Char(')'))) {
        QString inner = text.mid(1, text.size() - 2);
        QStringList formatted;
        for (const QString& item : inner.split(QLatin1Char(',')))
            formatted.append(formatFitsNumber(item.trimmed()));
        return formatMetadataValue(formatted.join(QStringLiteral(", ")));
    }
    return formatMetadataValue(formatFitsNumber(text));
}

int findCommentSlash(const QString& card)
{
    bool inQuote = false;
    for (int index = 10; index < card.size(); ++index) {
        const QChar character = card.at(index);
        if (inQuote) {
            if (character == QLatin1Char('\'')) {
                if (index + 1 < card.size() && card.at(index + 1) == QLatin1Char('\''))
                    ++index;
                else
                    inQuote = false;
            }
        } else if (character == QLatin1Char('\'')) {
            inQuote = true;
        } else if (character == QLatin1Char('/')) {
            return index;
        }
    }
    return -1;
}

QVector<HeaderCard> readHeaderCards(fitsfile* file)
{
    QVector<HeaderCard> cards;
    int status = 0;
    int keywordCount = 0;
    int moreKeys = 0;
    fits_get_hdrspace(file, &keywordCount, &moreKeys, &status);
    checkStatus(status, QStringLiteral("读取 FITS 头失败"));

    for (int index = 1; index <= keywordCount; ++index) {
        char record[FLEN_CARD + 1] = {0};
        status = 0;
        if (fits_read_record(file, index, record, &status) != 0) {
            status = 0;
            continue;
        }
        record[FLEN_CARD] = '\0';
        cards.append(parseFitsCard(QString::fromLatin1(record, FLEN_CARD)));
    }
    return cards;
}

struct HduShape {
    int width = 0;
    int height = 0;
    bool rgb = false;
    bool planeMajor = false;
};

bool decodeShape(const std::vector<long>& naxes, HduShape& shape)
{
    // cfitsio reports NAXIS1..NAXISn; NumPy/astropy expose the reverse order.
    std::vector<long long> numpyShape;
    for (auto it = naxes.rbegin(); it != naxes.rend(); ++it) {
        if (*it == 1) // squeeze degenerate axes, like the Python viewer
            continue;
        numpyShape.push_back(*it);
    }

    if (numpyShape.size() == 2) {
        shape.height = static_cast<int>(numpyShape[0]);
        shape.width = static_cast<int>(numpyShape[1]);
        shape.rgb = false;
        return shape.width > 0 && shape.height > 0;
    }
    if (numpyShape.size() == 3) {
        if (numpyShape[0] == 3) {
            shape.height = static_cast<int>(numpyShape[1]);
            shape.width = static_cast<int>(numpyShape[2]);
            shape.rgb = true;
            shape.planeMajor = true;
            return shape.width > 0 && shape.height > 0;
        }
        if (numpyShape[2] == 3) {
            shape.height = static_cast<int>(numpyShape[0]);
            shape.width = static_cast<int>(numpyShape[1]);
            shape.rgb = true;
            shape.planeMajor = false;
            return shape.width > 0 && shape.height > 0;
        }
    }
    return false;
}

ImageData readImageData(fitsfile* file, const HduShape& shape)
{
    ImageData image;
    image.width = shape.width;
    image.height = shape.height;
    image.channels = shape.rgb ? 3 : 1;

    const std::size_t pixelCount = image.pixelCount();
    if (pixelCount == 0)
        return image;

    int status = 0;
    int anyNull = 0;
    if (!shape.rgb) {
        image.samples.resize(pixelCount);
        fits_read_img(file, TFLOAT, 1, static_cast<LONGLONG>(pixelCount), nullptr,
                      image.samples.data(), &anyNull, &status);
        checkStatus(status, QStringLiteral("读取 FITS 图像数据失败"));
        return image;
    }

    image.samples.resize(pixelCount * 3);
    if (!shape.planeMajor) {
        // FITS axis 1 is the fastest: RGB triplets are already interleaved.
        fits_read_img(file, TFLOAT, 1, static_cast<LONGLONG>(pixelCount * 3), nullptr,
                      image.samples.data(), &anyNull, &status);
        checkStatus(status, QStringLiteral("读取 FITS 图像数据失败"));
        return image;
    }

    // Plane-major (3, H, W): read one plane at a time so we never hold two
    // full copies of a large RGB frame at once.
    std::vector<float> plane(pixelCount);
    for (int channel = 0; channel < 3; ++channel) {
        fits_read_img(file, TFLOAT, static_cast<LONGLONG>(channel) * pixelCount + 1,
                      static_cast<LONGLONG>(pixelCount), nullptr, plane.data(), &anyNull,
                      &status);
        checkStatus(status, QStringLiteral("读取 FITS 图像数据失败"));
        for (std::size_t index = 0; index < pixelCount; ++index)
            image.samples[index * 3 + channel] = plane[index];
    }
    return image;
}

} // namespace

HeaderCard parseFitsCard(const QString& rawCard)
{
    QString card = rawCard;
    // cfitsio pads records with NUL bytes; FITS cards use spaces instead.
    for (QChar& character : card) {
        if (character.unicode() == 0)
            character = QLatin1Char(' ');
    }
    if (card.size() < 80)
        card = card.leftJustified(80, QLatin1Char(' '));

    const QString keyword = card.left(8).trimmed();
    if (keyword.isEmpty() || keyword == QLatin1String("COMMENT")
        || keyword == QLatin1String("HISTORY")) {
        return HeaderCard{keyword.isEmpty() ? QStringLiteral("COMMENT") : keyword,
                          formatMetadataValue(card.mid(8)), QString()};
    }

    if (card.size() > 8 && card.at(8) == QLatin1Char('=')) {
        const int commentSlash = findCommentSlash(card);
        const QString valueText = commentSlash >= 0 ? card.mid(10, commentSlash - 10) : card.mid(10);
        const QString comment = commentSlash >= 0 ? card.mid(commentSlash + 1) : QString();
        return HeaderCard{keyword, formatFitsValue(valueText),
                          formatMetadataValue(comment)};
    }

    return HeaderCard{keyword, formatMetadataValue(card.mid(8)), QString()};
}

LoadedImage loadFits(const QString& path)
{
    FitsFile file;
    file.open(path);

    int status = 0;
    int hduCount = 0;
    fits_get_num_hdus(file.get(), &hduCount, &status);
    checkStatus(status, QStringLiteral("读取 FITS HDU 列表失败"));

    const QVector<HeaderCard> primaryCards = readHeaderCards(file.get());

    for (int hduNumber = 1; hduNumber <= hduCount; ++hduNumber) {
        int hduType = 0;
        status = 0;
        if (fits_movabs_hdu(file.get(), hduNumber, &hduType, &status) != 0) {
            status = 0;
            continue;
        }
        if (hduType != IMAGE_HDU)
            continue;

        int dimension = 0;
        status = 0;
        if (fits_get_img_dim(file.get(), &dimension, &status) != 0) {
            status = 0;
            continue;
        }
        if (dimension < 2)
            continue;

        std::vector<long> naxes(static_cast<std::size_t>(dimension), 0);
        status = 0;
        if (fits_get_img_size(file.get(), dimension, naxes.data(), &status) != 0) {
            status = 0;
            continue;
        }

        HduShape shape;
        if (!decodeShape(naxes, shape))
            continue;

        const QVector<HeaderCard> currentCards = readHeaderCards(file.get());
        LoadedImage loaded;
        loaded.image = readImageData(file.get(), shape);
        loaded.isRgb = shape.rgb;

        QString pattern = QStringLiteral("RGGB");
        bool hasBayerPattern = false;
        for (const HeaderCard& card : currentCards) {
            if (card.keyword == QLatin1String("BAYERPAT")) {
                pattern = card.value;
                hasBayerPattern = true;
                break;
            }
        }
        loaded.pattern = normalizeBayerPattern(pattern);
        loaded.isBayer = !shape.rgb && hasBayerPattern;

        const QString currentGroup = QStringLiteral("HDU %1").arg(hduNumber - 1);
        if (hduNumber > 1) {
            for (const HeaderCard& card : primaryCards) {
                loaded.metadata.append(MetadataRow{QStringLiteral("HDU 0"), card.keyword, card.value,
                                                   card.comment});
            }
        }
        for (const HeaderCard& card : currentCards) {
            loaded.metadata.append(MetadataRow{currentGroup, card.keyword, card.value, card.comment});
        }
        return loaded;
    }

    throw std::runtime_error("没有找到二维图像或 RGB 三通道 HDU");
}

} // namespace fv

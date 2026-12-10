#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

#include <cstdint>
#include <stdexcept>
#include <vector>

#include <fitsio.h>

namespace testutil {

inline void checkFits(int status)
{
    if (status == 0)
        return;
    char message[FLEN_ERRMSG] = {0};
    fits_get_errstatus(status, message);
    throw std::runtime_error(message);
}

/// Write a small Bayer FITS file with BAYERPAT and EXPTIME cards.
inline void writeBayerFits(const QString& path, int width, int height)
{
    fitsfile* file = nullptr;
    int status = 0;
    const QByteArray encoded = QFile::encodeName(path);
    fits_create_file(&file, encoded.constData(), &status);
    checkFits(status);

    long naxes[2] = {width, height};
    fits_create_img(file, SHORT_IMG, 2, naxes, &status);
    checkFits(status);

    const std::size_t count = static_cast<std::size_t>(width) * height;
    std::vector<short> samples(count);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            samples[static_cast<std::size_t>(y) * width + x] =
                static_cast<short>(100 + (x * 37 + y * 17) % 16000);
    }
    fits_write_img(file, TSHORT, 1, static_cast<LONGLONG>(count), samples.data(), &status);
    checkFits(status);

    char pattern[] = "RGGB";
    fits_update_key(file, TSTRING, "BAYERPAT", pattern, "Bayer pattern", &status);
    checkFits(status);
    float exposure = 120.0f;
    fits_update_key(file, TFLOAT, "EXPTIME", &exposure, "Exposure time in seconds", &status);
    checkFits(status);
    fits_write_comment(file, "written by a test", &status);
    checkFits(status);

    fits_close_file(file, &status);
    checkFits(status);
}

/// Write a plain 2D grayscale FITS file without a BAYERPAT card.
inline void writeGrayscaleFits(const QString& path, int width, int height)
{
    fitsfile* file = nullptr;
    int status = 0;
    const QByteArray encoded = QFile::encodeName(path);
    fits_create_file(&file, encoded.constData(), &status);
    checkFits(status);

    long naxes[2] = {width, height};
    fits_create_img(file, SHORT_IMG, 2, naxes, &status);
    checkFits(status);

    const std::size_t count = static_cast<std::size_t>(width) * height;
    std::vector<short> samples(count);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            samples[static_cast<std::size_t>(y) * width + x] =
                static_cast<short>(100 + (x * 37 + y * 17) % 16000);
    }
    fits_write_img(file, TSHORT, 1, static_cast<LONGLONG>(count), samples.data(), &status);
    checkFits(status);

    fits_close_file(file, &status);
    checkFits(status);
}

/// Write a plane-major RGB FITS image: (3, height, width).
inline void writeRgbFits(const QString& path, int width, int height)
{
    fitsfile* file = nullptr;
    int status = 0;
    const QByteArray encoded = QFile::encodeName(path);
    fits_create_file(&file, encoded.constData(), &status);
    checkFits(status);

    long naxes[3] = {width, height, 3};
    fits_create_img(file, SHORT_IMG, 3, naxes, &status);
    checkFits(status);

    const std::size_t pixels = static_cast<std::size_t>(width) * height;
    std::vector<short> samples(pixels * 3);
    for (std::size_t index = 0; index < pixels; ++index) {
        samples[index] = 10;
        samples[pixels + index] = 20;
        samples[2 * pixels + index] = 30;
    }
    fits_write_img(file, TSHORT, 1, static_cast<LONGLONG>(samples.size()), samples.data(),
                   &status);
    checkFits(status);

    fits_close_file(file, &status);
    checkFits(status);
}

/// Write a null primary HDU plus one image extension.
inline void writeExtensionFits(const QString& path, int width, int height)
{
    fitsfile* file = nullptr;
    int status = 0;
    const QByteArray encoded = QFile::encodeName(path);
    fits_create_file(&file, encoded.constData(), &status);
    checkFits(status);

    fits_create_img(file, BYTE_IMG, 0, nullptr, &status);
    checkFits(status);

    long naxes[2] = {width, height};
    fits_create_img(file, SHORT_IMG, 2, naxes, &status);
    checkFits(status);

    const std::size_t count = static_cast<std::size_t>(width) * height;
    std::vector<short> samples(count);
    for (std::size_t index = 0; index < count; ++index)
        samples[index] = static_cast<short>(index);
    fits_write_img(file, TSHORT, 1, static_cast<LONGLONG>(count), samples.data(), &status);
    checkFits(status);

    char pattern[] = "BGGR";
    fits_update_key(file, TSTRING, "BAYERPAT", pattern, "Bayer pattern", &status);
    checkFits(status);

    fits_close_file(file, &status);
    checkFits(status);
}

} // namespace testutil

#include "ImageAlgorithms.h"
#include "ImageTypes.h"
#include "MtfStretch.h"

#include <QImage>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#ifdef FITSVIEWER_HAVE_EDS_MTF
#include "eds_rgb_stretch.h"
#endif

using namespace fv;

namespace {

ImageData makeRgbImage(int width, int height)
{
    ImageData image;
    image.width = width;
    image.height = height;
    image.channels = 3;
    image.samples.resize(static_cast<std::size_t>(width) * height * 3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int channel = 0; channel < 3; ++channel) {
                int value = 1200 + (x * 37 + y * 17 + channel * 211) % 900;
                if ((x * 13 + y * 7 + channel) % 97 == 0)
                    value += 8000;
                image.samples[(static_cast<std::size_t>(y) * width + x) * 3 + channel] =
                    static_cast<float>(value);
            }
        }
    }
    return image;
}

ImageData makeGrayImage(int width, int height)
{
    ImageData image;
    image.width = width;
    image.height = height;
    image.channels = 1;
    image.samples.resize(static_cast<std::size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int value = 900 + (x * 41 + y * 23) % 1100;
            if ((x * 5 + y * 3) % 89 == 0)
                value += 7000;
            image.samples[static_cast<std::size_t>(y) * width + x] = static_cast<float>(value);
        }
    }
    return image;
}

ImageData makeNormalizedFloatImage(int width, int height)
{
    ImageData image;
    image.width = width;
    image.height = height;
    image.channels = 3;
    image.samples.resize(static_cast<std::size_t>(width) * height * 3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int channel = 0; channel < 3; ++channel) {
                const float value = static_cast<float>((x * 31 + y * 19 + channel * 13) % 1000)
                    / 999.0f;
                image.samples[(static_cast<std::size_t>(y) * width + x) * 3 + channel] = value;
            }
        }
    }
    return image;
}

FrameView fullView(const ImageData& image)
{
    FrameView view;
    view.image = &image;
    view.width = image.width;
    view.height = image.height;
    view.channels = image.channels;
    return view;
}

#ifdef FITSVIEWER_HAVE_EDS_MTF

uint16_t toNativeReference(float sample, double fullScale, uint16_t maxInput)
{
    if (!std::isfinite(sample))
        return 0;
    float value = sample;
    if (fullScale == 1.0)
        value *= static_cast<float>(maxInput);
    if (value <= 0.0f)
        return 0;
    if (value >= static_cast<float>(maxInput))
        return maxInput;
    return static_cast<uint16_t>(value);
}

bool buildReference(const ImageData& image, double fullScale, int dataBits,
                    std::vector<uint8_t>& rgb, eds_rgb_mtf_result_t& info, QString* error)
{
    const uint16_t maxInput = static_cast<uint16_t>((1u << dataBits) - 1u);
    std::vector<uint16_t> native(static_cast<std::size_t>(image.width) * image.height * 3);
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const std::size_t pixel = static_cast<std::size_t>(y) * image.width + x;
            if (image.channels == 1) {
                const uint16_t value = toNativeReference(
                    image.samples[pixel], fullScale, maxInput);
                native[pixel * 3 + 0] = value;
                native[pixel * 3 + 1] = value;
                native[pixel * 3 + 2] = value;
            } else {
                for (int channel = 0; channel < 3; ++channel)
                    native[pixel * 3 + channel] = toNativeReference(
                        image.samples[pixel * 3 + channel], fullScale, maxInput);
            }
        }
    }

    eds_rgb_lut_t* lut = nullptr;
    int status = eds_rgb_lut_alloc(static_cast<uint8_t>(dataBits), &lut);
    if (status != EDS_SUCCESS) {
        *error = QStringLiteral("reference LUT allocation failed");
        return false;
    }

    eds_rgb_mtf_params_t params;
    eds_rgb_mtf_params_default(&params);
    params.data_bits = static_cast<uint8_t>(dataBits);
    params.stat_sample_by = 1;
    status = eds_rgb_lut_build_mtf(lut, native.data(), static_cast<uint32_t>(image.width),
                                   static_cast<uint32_t>(image.height), &params, &info);
    if (status != EDS_SUCCESS) {
        eds_rgb_lut_free(lut);
        *error = QStringLiteral("reference LUT build failed");
        return false;
    }

    rgb.resize(static_cast<std::size_t>(image.width) * image.height * 3);
    status = eds_rgb48_to_rgb24_lut(native.data(), static_cast<uint32_t>(image.width),
                                    static_cast<uint32_t>(image.height), rgb.data(), lut);
    eds_rgb_lut_free(lut);
    if (status != EDS_SUCCESS) {
        *error = QStringLiteral("reference LUT apply failed");
        return false;
    }
    return true;
}

#endif // FITSVIEWER_HAVE_EDS_MTF

} // namespace

class MtfTest : public QObject
{
    Q_OBJECT

private slots:
    void rgb14BitMatchesEdssdkReference();
    void rgb8BitMatchesEdssdkReference();
    void grayscaleIsReplicatedBeforeStretch();
    void normalizedFloatUses16BitContainer();
};

void MtfTest::rgb14BitMatchesEdssdkReference()
{
    if (!mtfStretchAvailable())
        QSKIP("edssdk MTF support not built");

#ifdef FITSVIEWER_HAVE_EDS_MTF
    const ImageData image = makeRgbImage(32, 24);
    const MtfOutcome outcome = mtfStretch(fullView(image), 16383.0);
    QVERIFY2(outcome.ok, qPrintable(outcome.error));
    QCOMPARE(outcome.image.size(), QSize(32, 24));
    QCOMPARE(outcome.image.format(), QImage::Format_RGB888);
    QCOMPARE(outcome.info.dataBits, 14);

    std::vector<uint8_t> reference;
    eds_rgb_mtf_result_t info{};
    QString error;
    QVERIFY2(buildReference(image, 16383.0, 14, reference, info, &error), qPrintable(error));

    for (int y = 0; y < image.height; ++y) {
        QVERIFY2(std::memcmp(outcome.image.constScanLine(y),
                             reference.data() + static_cast<std::size_t>(y) * image.width * 3,
                             static_cast<std::size_t>(image.width) * 3)
                     == 0,
                 qPrintable(QStringLiteral("row %1 differs").arg(y)));
    }
    for (int channel = 0; channel < 3; ++channel) {
        QCOMPARE(outcome.info.shadows[channel], info.shadows[channel]);
        QCOMPARE(outcome.info.highlights[channel], info.highlights[channel]);
        QCOMPARE(outcome.info.midtones[channel], info.midtones[channel]);
    }
#endif
}

void MtfTest::rgb8BitMatchesEdssdkReference()
{
    if (!mtfStretchAvailable())
        QSKIP("edssdk MTF support not built");

#ifdef FITSVIEWER_HAVE_EDS_MTF
    ImageData image = makeRgbImage(32, 24);
    for (float& value : image.samples)
        value = std::fmod(value, 256.0f);

    const MtfOutcome outcome = mtfStretch(fullView(image), 255.0);
    QVERIFY2(outcome.ok, qPrintable(outcome.error));
    QCOMPARE(outcome.info.dataBits, 8);

    std::vector<uint8_t> reference;
    eds_rgb_mtf_result_t info{};
    QString error;
    QVERIFY2(buildReference(image, 255.0, 8, reference, info, &error), qPrintable(error));

    for (int y = 0; y < image.height; ++y) {
        QVERIFY2(std::memcmp(outcome.image.constScanLine(y),
                             reference.data() + static_cast<std::size_t>(y) * image.width * 3,
                             static_cast<std::size_t>(image.width) * 3)
                     == 0,
                 qPrintable(QStringLiteral("row %1 differs").arg(y)));
    }
    for (int channel = 0; channel < 3; ++channel) {
        QCOMPARE(outcome.info.shadows[channel], info.shadows[channel]);
        QCOMPARE(outcome.info.highlights[channel], info.highlights[channel]);
        QCOMPARE(outcome.info.midtones[channel], info.midtones[channel]);
    }
#endif
}

void MtfTest::grayscaleIsReplicatedBeforeStretch()
{
    if (!mtfStretchAvailable())
        QSKIP("edssdk MTF support not built");

#ifdef FITSVIEWER_HAVE_EDS_MTF
    const ImageData image = makeGrayImage(24, 18);
    const MtfOutcome outcome = mtfStretch(fullView(image), 16383.0);
    QVERIFY2(outcome.ok, qPrintable(outcome.error));
    QCOMPARE(outcome.image.size(), QSize(24, 18));

    std::vector<uint8_t> reference;
    eds_rgb_mtf_result_t info{};
    QString error;
    QVERIFY2(buildReference(image, 16383.0, 14, reference, info, &error), qPrintable(error));

    for (int y = 0; y < image.height; ++y) {
        QVERIFY2(std::memcmp(outcome.image.constScanLine(y),
                             reference.data() + static_cast<std::size_t>(y) * image.width * 3,
                             static_cast<std::size_t>(image.width) * 3)
                     == 0,
                 qPrintable(QStringLiteral("row %1 differs").arg(y)));
    }
    // A replicated grayscale input must produce equal RGB bytes.
    for (int y = 0; y < image.height; ++y) {
        const uchar* row = outcome.image.constScanLine(y);
        for (int x = 0; x < image.width; ++x) {
            QCOMPARE(int(row[x * 3 + 0]), int(row[x * 3 + 1]));
            QCOMPARE(int(row[x * 3 + 1]), int(row[x * 3 + 2]));
        }
    }
#endif
}

void MtfTest::normalizedFloatUses16BitContainer()
{
    if (!mtfStretchAvailable())
        QSKIP("edssdk MTF support not built");

#ifdef FITSVIEWER_HAVE_EDS_MTF
    const ImageData image = makeNormalizedFloatImage(20, 16);
    const MtfOutcome outcome = mtfStretch(fullView(image), 1.0);
    QVERIFY2(outcome.ok, qPrintable(outcome.error));
    QCOMPARE(outcome.info.dataBits, 16);

    std::vector<uint8_t> reference;
    eds_rgb_mtf_result_t info{};
    QString error;
    QVERIFY2(buildReference(image, 1.0, 16, reference, info, &error), qPrintable(error));

    for (int y = 0; y < image.height; ++y) {
        QVERIFY2(std::memcmp(outcome.image.constScanLine(y),
                             reference.data() + static_cast<std::size_t>(y) * image.width * 3,
                             static_cast<std::size_t>(image.width) * 3)
                     == 0,
                 qPrintable(QStringLiteral("row %1 differs").arg(y)));
    }
#endif
}

QTEST_MAIN(MtfTest)
#include "test_mtf.moc"

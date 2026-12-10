#include "DngLoader.h"
#include "FitsLoader.h"
#include "ImageAlgorithms.h"
#include "ImageTypes.h"
#include "Loader.h"
#include "TiffReader.h"

#include "TestFitsFactory.h"

#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

using namespace fv;

namespace {

FrameView fullView(const ImageData& image)
{
    FrameView view;
    view.image = &image;
    view.width = image.width;
    view.height = image.height;
    view.channels = image.channels;
    return view;
}

bool hasRow(const QVector<MetadataRow>& rows, const QString& group, const QString& keyword,
            const QString& value)
{
    for (const MetadataRow& row : rows) {
        if (row.group == group && row.keyword == keyword && row.value == value)
            return true;
    }
    return false;
}

bool hasGroup(const QVector<MetadataRow>& rows, const QString& group)
{
    for (const MetadataRow& row : rows) {
        if (row.group == group)
            return true;
    }
    return false;
}

QString samplePath(const QString& name)
{
    return QString::fromUtf8(FITSVIEWER_SAMPLE_DIR) + QLatin1Char('/') + name;
}

} // namespace

class LoadersTest : public QObject
{
    Q_OBJECT

private slots:
    void bayerFitsLoadsHeaderAndSamples();
    void grayscaleFitsStaysNonBayer();
    void rgbFitsPlaneMajorIsInterleaved();
    void extensionHduIncludesPrimaryHeader();
    void missingFileThrows();
    void dngSampleLoads();
    void dngTiffTagsExposeActiveArea();
    void realFitsSampleLoads();
};

void LoadersTest::bayerFitsLoadsHeaderAndSamples()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("bayer.fits"));
    try {
        testutil::writeBayerFits(path, 6, 4);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    LoadedImage loaded;
    try {
        loaded = loadFits(path);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    QCOMPARE(loaded.image.width, 6);
    QCOMPARE(loaded.image.height, 4);
    QCOMPARE(loaded.image.channels, 1);
    QCOMPARE(loaded.pattern, QStringLiteral("RGGB"));
    QVERIFY(!loaded.isRgb);
    QVERIFY(loaded.isBayer);
    QCOMPARE(loaded.image.samples.size(), std::size_t(24));
    QCOMPARE(loaded.image.samples[0], 100.0f);
    QVERIFY(hasRow(loaded.metadata, QStringLiteral("HDU 0"), QStringLiteral("BAYERPAT"),
                   QStringLiteral("RGGB")));
    QVERIFY(hasRow(loaded.metadata, QStringLiteral("HDU 0"), QStringLiteral("EXPTIME"),
                   QStringLiteral("120.0")));
    QVERIFY(hasRow(loaded.metadata, QStringLiteral("HDU 0"), QStringLiteral("COMMENT"),
                   QStringLiteral("written by a test")));
}

void LoadersTest::grayscaleFitsStaysNonBayer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("gray.fits"));
    try {
        testutil::writeGrayscaleFits(path, 8, 6);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    LoadedImage loaded;
    try {
        loaded = loadFits(path);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    QCOMPARE(loaded.image.width, 8);
    QCOMPARE(loaded.image.height, 6);
    QCOMPARE(loaded.image.channels, 1);
    QVERIFY(!loaded.isRgb);
    QVERIFY(!loaded.isBayer);

    const HistogramCounts histogram = computeHistogramMap(fullView(loaded.image), 16383.0);
    QVERIFY(histogram.grayscale);
    QCOMPARE(int(std::accumulate(histogram.r.begin(), histogram.r.end(), qint64(0))), 48);
    QCOMPARE(int(std::accumulate(histogram.g.begin(), histogram.g.end(), qint64(0))), 0);
}

void LoadersTest::rgbFitsPlaneMajorIsInterleaved()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("rgb.fits"));
    try {
        testutil::writeRgbFits(path, 6, 4);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    LoadedImage loaded;
    try {
        loaded = loadFits(path);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    QCOMPARE(loaded.image.width, 6);
    QCOMPARE(loaded.image.height, 4);
    QCOMPARE(loaded.image.channels, 3);
    QVERIFY(loaded.isRgb);
    QVERIFY(!loaded.isBayer);
    QCOMPARE(loaded.image.samples.size(), std::size_t(24 * 3));
    QCOMPARE(loaded.image.samples[0], 10.0f);
    QCOMPARE(loaded.image.samples[1], 20.0f);
    QCOMPARE(loaded.image.samples[2], 30.0f);
    QCOMPARE(loaded.image.samples[3], 10.0f);
}

void LoadersTest::extensionHduIncludesPrimaryHeader()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("extension.fits"));
    try {
        testutil::writeExtensionFits(path, 4, 3);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    LoadedImage loaded;
    try {
        loaded = loadFits(path);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    QCOMPARE(loaded.image.width, 4);
    QCOMPARE(loaded.image.height, 3);
    QCOMPARE(loaded.pattern, QStringLiteral("BGGR"));
    QVERIFY(loaded.isBayer);
    QVERIFY(hasGroup(loaded.metadata, QStringLiteral("HDU 0")));
    QVERIFY(hasGroup(loaded.metadata, QStringLiteral("HDU 1")));
    QVERIFY(hasRow(loaded.metadata, QStringLiteral("HDU 1"), QStringLiteral("BAYERPAT"),
                   QStringLiteral("BGGR")));
}

void LoadersTest::missingFileThrows()
{
    QVERIFY_EXCEPTION_THROWN(loadImage(QStringLiteral("/definitely/not/here.fits")),
                             std::runtime_error);
}

void LoadersTest::dngSampleLoads()
{
    const QString path = samplePath(QStringLiteral("20260902-142604_FreeShoot_01.dng"));
    if (!QFileInfo::exists(path))
        QSKIP("sample DNG is not present");

    LoadedImage loaded;
    try {
        loaded = loadDng(path);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    QCOMPARE(loaded.image.width, 8352);
    QCOMPARE(loaded.image.height, 5528);
    QCOMPARE(loaded.image.channels, 1);
    QCOMPARE(loaded.pattern, QStringLiteral("RGGB"));
    QVERIFY(!loaded.isRgb);
    QVERIFY(loaded.isBayer);
    QVERIFY(loaded.hasActiveArea);
    QVERIFY(loaded.activeArea == (ActiveArea{0, 52, 5528, 8348}));
    QVERIFY(!loaded.metadata.isEmpty());
    QVERIFY(hasRow(loaded.metadata, QStringLiteral("IFD0"), QStringLiteral("Make"),
                   QStringLiteral("ArcBlue Imaging")));
    QCOMPARE(detectFullScale(fullView(loaded.image)), 16383.0);

    // Values validated against rawpy + the Python viewer's scaling code.
    const auto& samples = loaded.image.samples;
    QVERIFY(std::abs(samples[0] - 2.031874f) < 1e-4f);
    QVERIFY(std::abs(samples[static_cast<std::size_t>(1000) * 8352 + 2000] - 718.26746f) < 0.01f);

    const HistogramCounts histogram =
        computeBayerHistogramMap(fullView(loaded.image), QStringLiteral("RGGB"), 16383.0);
    QVERIFY(!histogram.grayscale);
    QCOMPARE(int(histogram.r[0]), 77145);
    QCOMPARE(int(histogram.g[0]), 154225);
    QCOMPARE(int(histogram.b[0]), 77096);
    QCOMPARE(int(std::accumulate(histogram.r.begin(), histogram.r.end(), qint64(0))), 11542464);
    QCOMPARE(int(std::accumulate(histogram.g.begin(), histogram.g.end(), qint64(0))), 23084928);
    QCOMPARE(int(std::accumulate(histogram.b.begin(), histogram.b.end(), qint64(0))), 11542464);
}

void LoadersTest::dngTiffTagsExposeActiveArea()
{
    const QString path = samplePath(QStringLiteral("20260902-142604_FreeShoot_01.dng"));
    if (!QFileInfo::exists(path))
        QSKIP("sample DNG is not present");

    const TiffMetadata metadata = readTiffMetadata(path);
    QVERIFY(metadata.ok);
    QVERIFY(metadata.activeArea.has_value());
    QVERIFY(*metadata.activeArea == (ActiveArea{0, 52, 5528, 8348}));
    QVERIFY(hasGroup(metadata.rows, QStringLiteral("IFD0")));
    QVERIFY(hasGroup(metadata.rows, QStringLiteral("SubIFD0")));
    QVERIFY(hasRow(metadata.rows, QStringLiteral("SubIFD0"), QStringLiteral("ActiveArea"),
                   QStringLiteral("0, 52, 5528, 8348")));
    QVERIFY(hasRow(metadata.rows, QStringLiteral("IFD0"), QStringLiteral("ColorMatrix1"),
                   QStringLiteral("1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0")));
}

void LoadersTest::realFitsSampleLoads()
{
    const QString path = samplePath(QStringLiteral("20260902-142604_FreeShoot_01.fit"));
    if (!QFileInfo::exists(path))
        QSKIP("sample FITS is not present");

    LoadedImage loaded;
    try {
        loaded = loadImage(path);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    QCOMPARE(loaded.image.width, 8296);
    QCOMPARE(loaded.image.height, 5528);
    QCOMPARE(loaded.image.channels, 3);
    QVERIFY(loaded.isRgb);
    QVERIFY(!loaded.isBayer);
    QVERIFY(hasRow(loaded.metadata, QStringLiteral("HDU 0"), QStringLiteral("PROGRAM"),
                   QStringLiteral("PixInsight 1.9.3")));

    // Values validated against astropy for the same sample file.
    const auto& samples = loaded.image.samples;
    const auto sample = [&samples](int y, int x, int channel) {
        return samples[(static_cast<std::size_t>(y) * 8296 + x) * 3 + channel];
    };
    QCOMPARE(sample(0, 0, 0), 1341.0f);
    QCOMPARE(sample(0, 0, 1), 1627.0f);
    QCOMPARE(sample(0, 0, 2), 1259.0f);
    QCOMPARE(sample(1000, 2000, 0), 2385.0f);
    QCOMPARE(sample(1000, 2000, 1), 3270.0f);
    QCOMPARE(sample(1000, 2000, 2), 2318.0f);

    const HistogramCounts histogram = computeHistogramMap(fullView(loaded.image), 16383.0);
    QCOMPARE(int(histogram.r[0]), 186);
    QCOMPARE(int(std::accumulate(histogram.r.begin(), histogram.r.end(), qint64(0))), 45860288);
}

QTEST_GUILESS_MAIN(LoadersTest)
#include "test_loaders.moc"

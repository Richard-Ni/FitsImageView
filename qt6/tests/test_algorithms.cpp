#include "FitsLoader.h"
#include "ImageAlgorithms.h"
#include "ImageTypes.h"
#include "TiffReader.h"

#include <QImage>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

using namespace fv;

namespace {

ImageData makeImage2d(int width, int height, const std::vector<float>& samples)
{
    ImageData image;
    image.width = width;
    image.height = height;
    image.channels = 1;
    image.samples = samples;
    return image;
}

ImageData makeImageRgb(int width, int height, const std::vector<float>& samples)
{
    ImageData image;
    image.width = width;
    image.height = height;
    image.channels = 3;
    image.samples = samples;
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

void fuzzy(double actual, double expected, double epsilon = 1e-9)
{
    QVERIFY2(std::abs(actual - expected) <= epsilon,
             qPrintable(QStringLiteral("actual %1 != expected %2").arg(actual).arg(expected)));
}

int grayAt(const QImage& image, int x, int y)
{
    return qGray(image.pixel(x, y));
}

QVector<int> rgbAt(const QImage& image, int x, int y)
{
    const QColor color = image.pixelColor(x, y);
    return {color.red(), color.green(), color.blue()};
}

QString leftPadded(const QString& text)
{
    return text.leftJustified(80, QLatin1Char(' '));
}

} // namespace

class AlgorithmsTest : public QObject
{
    Q_OBJECT

private slots:
    void rggbDecodeKeepsBothGreenSamples();
    void bggrDecodeSwapsRedAndBlue();
    void normalizeReturnsFiniteBytes();
    void overflowSaturatesInsteadOfWrapping();
    void normalizeScalesEachRangeToFullBrightness();
    void normalizedFloatDataUsesWholeRange();
    void histogramReturnsSingleGrayChannel();
    void histogramSplitsBayerByPattern();
    void histogramReturnsRgbSpecificCounts();
    void overflowFoldsIntoTopHistogramBin();
    void histogramBinRangesCoverTheRange();
    void normalizedBayerPatternFallsBackToRggb();
    void shiftPatternFollowsCropOrigin();
    void detectFullScalePicksSmallestContainer();
    void scaleSpanCountsDiscreteLevels();
    void formatLevelFollowsScale();
    void activeAreaPrefersMatchingTag();
    void activeAreaFallsBackToMargins();
    void activeAreaRejectsRectOutsideFrame();
    void displayScaleFitsCanvas();
    void displayScaleWithoutEnlargeOnlyShrinks();
    void nextZoomStepsAndClamps();
    void imageAnchorClamps();
    void anchorScrollKeepsPointUnderCursor();
    void viewportOffsetClampsInsideImage();
    void viewportBoxMapsVisibleWindow();
    void hoverMapsDisplayToImagePixels();
    void reductionFactorKeepsFrameAtOrAboveScreen();
    void metadataFormattingJoinsAndCaps();
    void metadataFormattingRendersBinaryAsHex();
    void tiffTagNames();
    void fitsCardParserReadsKeywordValueComment();
    void fitsCardParserHandlesQuotedSlashesAndEscapes();
    void fitsCardParserKeepsCommentsAndTypes();
};

void AlgorithmsTest::rggbDecodeKeepsBothGreenSamples()
{
    const ImageData raw = makeImage2d(
        4, 4, {10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150, 160});
    const ImageData rgb = debayerBayer(fullView(raw), QStringLiteral("RGGB"));
    QCOMPARE(rgb.width, 2);
    QCOMPARE(rgb.height, 2);
    QCOMPARE(rgb.channels, 3);
    QCOMPARE(rgb.samples[0], 10.0f);
    QCOMPARE(rgb.samples[1], 35.0f);
    QCOMPARE(rgb.samples[2], 60.0f);
    const std::size_t last = (2 * 2 - 1) * 3;
    QCOMPARE(rgb.samples[last], 110.0f);
    QCOMPARE(rgb.samples[last + 1], 135.0f);
    QCOMPARE(rgb.samples[last + 2], 160.0f);
}

void AlgorithmsTest::bggrDecodeSwapsRedAndBlue()
{
    const ImageData raw = makeImage2d(2, 2, {10, 20, 30, 40});
    const ImageData rgb = debayerBayer(fullView(raw), QStringLiteral("BGGR"));
    QCOMPARE(rgb.samples[0], 40.0f);
    QCOMPARE(rgb.samples[1], 25.0f);
    QCOMPARE(rgb.samples[2], 10.0f);
}

void AlgorithmsTest::normalizeReturnsFiniteBytes()
{
    const ImageData image = makeImage2d(2, 2, {0.0f, 63.0f, 64.0f,
                                               std::numeric_limits<float>::quiet_NaN()});
    const QImage displayed = normalizeForDisplay(fullView(image));
    QCOMPARE(displayed.format(), QImage::Format_Grayscale8);
    QCOMPARE(grayAt(displayed, 0, 0), 0);
    QCOMPARE(grayAt(displayed, 1, 0), 0);
    QCOMPARE(grayAt(displayed, 0, 1), 1);
    QCOMPARE(grayAt(displayed, 1, 1), 0);
}

void AlgorithmsTest::overflowSaturatesInsteadOfWrapping()
{
    const ImageData image = makeImage2d(2, 2, {0.0f, 4095.0f, 40000.0f, 65535.0f});
    const QImage displayed = normalizeForDisplay(fullView(image), 4095.0);
    QCOMPARE(grayAt(displayed, 0, 0), 0);
    QCOMPARE(grayAt(displayed, 1, 0), 255);
    QCOMPARE(grayAt(displayed, 0, 1), 255);
    QCOMPARE(grayAt(displayed, 1, 1), 255);
}

void AlgorithmsTest::normalizeScalesEachRangeToFullBrightness()
{
    for (double fullScale : {255.0, 1023.0, 4095.0, 16383.0, 65535.0}) {
        const ImageData peak = makeImage2d(1, 1, {static_cast<float>(fullScale)});
        QCOMPARE(grayAt(normalizeForDisplay(fullView(peak), fullScale), 0, 0), 255);
        const ImageData zero = makeImage2d(1, 1, {0.0f});
        QCOMPARE(grayAt(normalizeForDisplay(fullView(zero), fullScale), 0, 0), 0);
    }
}

void AlgorithmsTest::normalizedFloatDataUsesWholeRange()
{
    const ImageData image = makeImage2d(3, 1, {0.0f, 0.5f, 1.0f});
    const QImage displayed = normalizeForDisplay(fullView(image), 1.0);
    QCOMPARE(grayAt(displayed, 0, 0), 0);
    QCOMPARE(grayAt(displayed, 1, 0), 128);
    QCOMPARE(grayAt(displayed, 2, 0), 255);
}

void AlgorithmsTest::histogramReturnsSingleGrayChannel()
{
    const ImageData image = makeImage2d(2, 2, {0.0f, 63.0f, 64.0f, 16383.0f});
    const HistogramCounts histogram = computeHistogramMap(fullView(image));
    QVERIFY(histogram.grayscale);
    QCOMPARE(int(histogram.r[0]), 2);
    QCOMPARE(int(histogram.r[1]), 1);
    QCOMPARE(int(histogram.r[255]), 1);
    QCOMPARE(int(std::accumulate(histogram.r.begin(), histogram.r.end(), qint64(0))), 4);
    QCOMPARE(int(std::accumulate(histogram.g.begin(), histogram.g.end(), qint64(0))), 0);
    QCOMPARE(int(std::accumulate(histogram.b.begin(), histogram.b.end(), qint64(0))), 0);
}

void AlgorithmsTest::histogramSplitsBayerByPattern()
{
    // RGGB 4x4: every R sample is 0, every G sample 64, every B sample 16383.
    const ImageData image = makeImage2d(
        4, 4,
        {0.0f, 64.0f, 0.0f, 64.0f,
         64.0f, 16383.0f, 64.0f, 16383.0f,
         0.0f, 64.0f, 0.0f, 64.0f,
         64.0f, 16383.0f, 64.0f, 16383.0f});
    const HistogramCounts histogram =
        computeBayerHistogramMap(fullView(image), QStringLiteral("RGGB"));
    QVERIFY(!histogram.grayscale);
    QCOMPARE(int(histogram.r[0]), 4);
    QCOMPARE(int(histogram.g[1]), 8);
    QCOMPARE(int(histogram.b[255]), 4);
    QCOMPARE(int(std::accumulate(histogram.r.begin(), histogram.r.end(), qint64(0))), 4);
    QCOMPARE(int(std::accumulate(histogram.g.begin(), histogram.g.end(), qint64(0))), 8);
    QCOMPARE(int(std::accumulate(histogram.b.begin(), histogram.b.end(), qint64(0))), 4);
}

void AlgorithmsTest::histogramReturnsRgbSpecificCounts()
{
    std::vector<float> samples;
    for (int index = 0; index < 16; ++index) {
        samples.push_back(0.0f);
        samples.push_back(64.0f);
        samples.push_back(16383.0f);
    }
    const ImageData image = makeImageRgb(4, 4, samples);
    const HistogramCounts histogram = computeHistogramMap(fullView(image));
    QCOMPARE(int(histogram.r[0]), 16);
    QCOMPARE(int(histogram.g[1]), 16);
    QCOMPARE(int(histogram.b[255]), 16);
    QCOMPARE(int(std::accumulate(histogram.r.begin(), histogram.r.end(), qint64(0))), 16);
}

void AlgorithmsTest::overflowFoldsIntoTopHistogramBin()
{
    const ImageData image = makeImage2d(
        4, 1, {4095.0f, 5000.0f, 60000.0f, std::numeric_limits<float>::infinity()});
    const HistogramCounts histogram = computeHistogramMap(fullView(image), 4095.0);
    QCOMPARE(int(histogram.r[255]), 3);
    QCOMPARE(int(std::accumulate(histogram.r.begin(), histogram.r.end(), qint64(0))), 3);
}

void AlgorithmsTest::histogramBinRangesCoverTheRange()
{
    const auto ranges14 = histogramBinRanges(16383.0);
    QCOMPARE(ranges14.size(), 256);
    QCOMPARE(ranges14.first().first, 0.0);
    QCOMPARE(ranges14.first().second, 63.0);
    QCOMPARE(ranges14.last().first, 16320.0);
    QCOMPARE(ranges14.last().second, 16383.0);

    const auto ranges12 = histogramBinRanges(4095.0);
    QCOMPARE(ranges12.first().first, 0.0);
    QCOMPARE(ranges12.first().second, 15.0);
    QCOMPARE(ranges12.last().first, 4080.0);
    QCOMPARE(ranges12.last().second, 4095.0);

    const auto ranges16 = histogramBinRanges(65535.0);
    QCOMPARE(ranges16.last().first, 65280.0);
    QCOMPARE(ranges16.last().second, 65535.0);

    const auto ranges8 = histogramBinRanges(255.0);
    QCOMPARE(ranges8.last().first, 255.0);
    QCOMPARE(ranges8.last().second, 255.0);

    const auto rangesFloat = histogramBinRanges(1.0);
    fuzzy(rangesFloat.last().first, 255.0 / 256.0, 1e-5);
    fuzzy(rangesFloat.last().second, 1.0, 1e-9);
}

void AlgorithmsTest::normalizedBayerPatternFallsBackToRggb()
{
    QCOMPARE(normalizeBayerPattern(QStringLiteral("gbrg")), QStringLiteral("GBRG"));
    QCOMPARE(normalizeBayerPattern(QStringLiteral("RG GB")), QStringLiteral("RGGB"));
    QCOMPARE(normalizeBayerPattern(QStringLiteral("XYZW")), QStringLiteral("RGGB"));
    QCOMPARE(normalizeBayerPattern(QString()), QStringLiteral("RGGB"));
}

void AlgorithmsTest::shiftPatternFollowsCropOrigin()
{
    QCOMPARE(shiftBayerPattern(QStringLiteral("RGGB"), 0, 0), QStringLiteral("RGGB"));
    QCOMPARE(shiftBayerPattern(QStringLiteral("RGGB"), 0, 1), QStringLiteral("GRBG"));
    QCOMPARE(shiftBayerPattern(QStringLiteral("RGGB"), 1, 0), QStringLiteral("GBRG"));
    QCOMPARE(shiftBayerPattern(QStringLiteral("RGGB"), 3, 5), QStringLiteral("BGGR"));
}

void AlgorithmsTest::detectFullScalePicksSmallestContainer()
{
    fuzzy(detectFullScale(fullView(makeImage2d(2, 1, {0.0f, 0.87f}))), 1.0);
    fuzzy(detectFullScale(fullView(makeImage2d(2, 1, {0.0f, 4092.0f}))), 4095.0);
    fuzzy(detectFullScale(fullView(makeImage2d(2, 1, {0.0f, 16383.0f}))), 16383.0);
    fuzzy(detectFullScale(fullView(makeImage2d(2, 1, {0.0f, 65535.0f}))), 65535.0);
    fuzzy(detectFullScale(fullView(makeImage2d(
              2, 1, {std::numeric_limits<float>::quiet_NaN(),
                     std::numeric_limits<float>::quiet_NaN()}))),
          16383.0);
}

void AlgorithmsTest::scaleSpanCountsDiscreteLevels()
{
    fuzzy(scaleSpan(16383.0), 16384.0);
    fuzzy(scaleSpan(255.0), 256.0);
    fuzzy(scaleSpan(1.0), 1.0);
}

void AlgorithmsTest::formatLevelFollowsScale()
{
    QCOMPARE(formatLevel(16383.0, 16383.0), QStringLiteral("16383"));
    QCOMPARE(formatLevel(0.5, 1.0), QStringLiteral("0.5000"));
}

void AlgorithmsTest::activeAreaPrefersMatchingTag()
{
    const auto result = resolveActiveArea(ActiveArea{0, 52, 5528, 8348}, QSize(8352, 5528),
                                          0, 52, 5528, 8296);
    QVERIFY(result.has_value());
    QVERIFY(*result == (ActiveArea{0, 52, 5528, 8348}));
}

void AlgorithmsTest::activeAreaFallsBackToMargins()
{
    auto result = resolveActiveArea(std::nullopt, QSize(216, 108), 4, 8, 100, 200);
    QVERIFY(result.has_value());
    QVERIFY(*result == (ActiveArea{4, 8, 104, 208}));

    result = resolveActiveArea(ActiveArea{0, 0, 50, 50}, QSize(216, 108), 4, 8, 100, 200);
    QVERIFY(result.has_value());
    QVERIFY(*result == (ActiveArea{4, 8, 104, 208}));
}

void AlgorithmsTest::activeAreaRejectsRectOutsideFrame()
{
    const auto result = resolveActiveArea(std::nullopt, QSize(10, 10), 0, 0, 40, 40);
    QVERIFY(!result.has_value());
}

void AlgorithmsTest::displayScaleFitsCanvas()
{
    fuzzy(displayScale(QSize(200, 100), QSize(400, 400)), 2.0);
    fuzzy(displayScale(QSize(200, 100), QSize(400, 400), 1.5), 3.0);
    fuzzy(displayScale(QSize(2000, 4000), QSize(400, 400)), 0.1);
}

void AlgorithmsTest::displayScaleWithoutEnlargeOnlyShrinks()
{
    fuzzy(displayScale(QSize(200, 100), QSize(400, 400), 1.0, false), 1.0);
    fuzzy(displayScale(QSize(200, 100), QSize(400, 400), 2.0, false), 2.0);
    fuzzy(displayScale(QSize(2000, 4000), QSize(400, 400), 1.0, false), 0.1);
}

void AlgorithmsTest::nextZoomStepsAndClamps()
{
    fuzzy(nextZoom(1.0, 1, 2.0), 2.0);
    fuzzy(nextZoom(1.0, -1, 2.0), 0.5);
    fuzzy(nextZoom(1000.0, 1), 32.0);
    fuzzy(nextZoom(0.001, -1), 0.05);
}

void AlgorithmsTest::imageAnchorClamps()
{
    fuzzy(imageAnchor(50, 200), 0.25);
    fuzzy(imageAnchor(-10, 200), 0.0);
    fuzzy(imageAnchor(500, 200), 1.0);
    fuzzy(imageAnchor(50, 0), 0.0);
}

void AlgorithmsTest::anchorScrollKeepsPointUnderCursor()
{
    fuzzy(anchorScrollFraction(0.25, 400, 40), 0.15);
    fuzzy(anchorScrollFraction(0.0, 400, 40), 0.0);
    fuzzy(anchorScrollFraction(1.0, 400, 0), 1.0);
    fuzzy(anchorScrollFraction(0.5, 0, 10), 0.0);
}

void AlgorithmsTest::viewportOffsetClampsInsideImage()
{
    QCOMPARE(viewportOffset(120.7, 400, 1000), 120);
    QCOMPARE(viewportOffset(-30, 400, 1000), 0);
    QCOMPARE(viewportOffset(900, 400, 1000), 600);
    QCOMPARE(viewportOffset(50, 400, 300), 0);
}

void AlgorithmsTest::viewportBoxMapsVisibleWindow()
{
    QRectF box = viewportBox(QPointF(400, 200), QSize(400, 200), QSize(800, 400),
                            QSize(200, 100));
    fuzzy(box.x(), 100.0);
    fuzzy(box.y(), 50.0);
    fuzzy(box.width(), 100.0);
    fuzzy(box.height(), 50.0);

    box = viewportBox(QPointF(0, 0), QSize(400, 200), QSize(800, 400), QSize(200, 100));
    fuzzy(box.x(), 0.0);
    fuzzy(box.y(), 0.0);
    fuzzy(box.width(), 100.0);
    fuzzy(box.height(), 50.0);

    box = viewportBox(QPointF(0, 0), QSize(900, 500), QSize(800, 400), QSize(200, 100));
    fuzzy(box.width(), 200.0);
    fuzzy(box.height(), 100.0);

    box = viewportBox(QPointF(0, 0), QSize(10, 10), QSize(0, 0), QSize(200, 100));
    fuzzy(box.width(), 200.0);
    fuzzy(box.height(), 100.0);
}

void AlgorithmsTest::hoverMapsDisplayToImagePixels()
{
    QCOMPARE(viewportPixel(QPoint(0, 0), QSize(800, 400), QSize(200, 100)), QPoint(0, 0));
    QCOMPARE(viewportPixel(QPoint(400, 200), QSize(800, 400), QSize(200, 100)), QPoint(100, 50));
    QCOMPARE(viewportPixel(QPoint(799, 399), QSize(800, 400), QSize(200, 100)),
             QPoint(199, 99));
    QCOMPARE(viewportPixel(QPoint(500, 300), QSize(1000, 600), QSize(200, 120)),
             QPoint(100, 60));
    QCOMPARE(viewportPixel(QPoint(800, 400), QSize(800, 400), QSize(200, 100)),
             QPoint(-1, -1));
    QCOMPARE(viewportPixel(QPoint(-1, 0), QSize(800, 400), QSize(200, 100)),
             QPoint(-1, -1));
    QCOMPARE(viewportPixel(QPoint(0, 0), QSize(0, 0), QSize(200, 100)), QPoint(-1, -1));
}

void AlgorithmsTest::reductionFactorKeepsFrameAtOrAboveScreen()
{
    QCOMPARE(reductionFactor(1.0), 1);
    QCOMPARE(reductionFactor(4.0), 1);
    QCOMPARE(reductionFactor(0.6), 1);
    QCOMPARE(reductionFactor(0.5), 2);
    QCOMPARE(reductionFactor(0.2), 4);
    QCOMPARE(reductionFactor(0.01, 8), 8);
}

void AlgorithmsTest::metadataFormattingJoinsAndCaps()
{
    QCOMPARE(formatMetadataValue(QStringLiteral("  a  b\tc  ")), QStringLiteral("a b c"));
    QCOMPARE(formatMetadataValue(QString(20, QLatin1Char('a')), 8),
             QStringLiteral("aaaaaaa") + QChar(0x2026));
}

void AlgorithmsTest::metadataFormattingRendersBinaryAsHex()
{
    QCOMPARE(formatMetadataValue(QByteArray("ArcBlue\0", 8)), QStringLiteral("ArcBlue"));
    QCOMPARE(formatMetadataValue(QByteArray("\x01\x01\x00\x00", 4)),
             QStringLiteral("01 01 00 00"));
}

void AlgorithmsTest::tiffTagNames()
{
    QCOMPARE(tiffTagName(271), QStringLiteral("Make"));
    QCOMPARE(tiffTagName(33422), QStringLiteral("CFAPattern"));
    QCOMPARE(tiffTagName(65000), QStringLiteral("Tag 65000"));
}

void AlgorithmsTest::fitsCardParserReadsKeywordValueComment()
{
    const HeaderCard card =
        parseFitsCard(leftPadded(QStringLiteral("EXPTIME = 120.0 / Exposure time in seconds")));
    QCOMPARE(card.keyword, QStringLiteral("EXPTIME"));
    QCOMPARE(card.value, QStringLiteral("120.0"));
    QCOMPARE(card.comment, QStringLiteral("Exposure time in seconds"));

    const HeaderCard comment =
        parseFitsCard(leftPadded(QStringLiteral("COMMENT   written by a test")));
    QCOMPARE(comment.keyword, QStringLiteral("COMMENT"));
    QCOMPARE(comment.value, QStringLiteral("written by a test"));
    QCOMPARE(comment.comment, QString());
}

void AlgorithmsTest::fitsCardParserHandlesQuotedSlashesAndEscapes()
{
    const HeaderCard card =
        parseFitsCard(leftPadded(QStringLiteral("OBJECT  = 'M 42 / Orion' / target")));
    QCOMPARE(card.value, QStringLiteral("M 42 / Orion"));
    QCOMPARE(card.comment, QStringLiteral("target"));

    const HeaderCard escaped =
        parseFitsCard(leftPadded(QStringLiteral("OBJECT  = 'O''Brien' / star")));
    QCOMPARE(escaped.value, QStringLiteral("O'Brien"));
}

void AlgorithmsTest::fitsCardParserKeepsCommentsAndTypes()
{
    const HeaderCard integer =
        parseFitsCard(leftPadded(QStringLiteral("NAXIS1  =                    6 / width")));
    QCOMPARE(integer.value, QStringLiteral("6"));
    QCOMPARE(integer.comment, QStringLiteral("width"));

    const HeaderCard logical =
        parseFitsCard(leftPadded(QStringLiteral("SIMPLE  =                    T")));
    QCOMPARE(logical.value, QStringLiteral("T"));

    const HeaderCard floating =
        parseFitsCard(leftPadded(QStringLiteral("BSCALE  = 1.000000000000E+00")));
    QCOMPARE(floating.value, QStringLiteral("1.0"));
}

QTEST_MAIN(AlgorithmsTest)
#include "test_algorithms.moc"

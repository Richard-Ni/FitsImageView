#include "ImageAlgorithms.h"
#include "ImageView.h"
#include "MainWindow.h"

#include "TestFitsFactory.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QWheelEvent>

using namespace fv;

class UiTest : public QObject
{
    Q_OBJECT

private slots:
    void loadsDebayersAndRenders();
    void grayscaleHistogramHasOneColumn();
    void zoomDropAndPasteInteract();
};

void UiTest::loadsDebayersAndRenders()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fitsPath = directory.filePath(QStringLiteral("ui.fits"));
    try {
        testutil::writeBayerFits(fitsPath, 256, 192);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    const QString outputDirectory = QString::fromUtf8(FITSVIEWER_TEST_OUTPUT_DIR);
    QDir().mkpath(outputDirectory);

    MainWindow window;
    window.resize(1280, 820);
    window.show();
    QCoreApplication::processEvents();

    QVERIFY(window.loadFile(fitsPath));
    QCoreApplication::processEvents();

    auto* view = window.findChild<ImageView*>(QStringLiteral("imageView"));
    QVERIFY(view);
    auto* histogramTable = window.findChild<QTableView*>(QStringLiteral("histogramTable"));
    QVERIFY(histogramTable);
    auto* metadataTable = window.findChild<QTableView*>(QStringLiteral("metadataTable"));
    QVERIFY(metadataTable);
    auto* status = window.findChild<QLabel*>(QStringLiteral("statusLabel"));
    QVERIFY(status);
    auto* debayer = window.findChild<QAction*>(QStringLiteral("debayerAction"));
    QVERIFY(debayer);
    auto* fullFrame = window.findChild<QCheckBox*>(QStringLiteral("fullFrameCheck"));
    QVERIFY(fullFrame);
    auto* range = window.findChild<QComboBox*>(QStringLiteral("rangeCombo"));
    QVERIFY(range);
    auto* autoEnlarge = window.findChild<QCheckBox*>(QStringLiteral("autoEnlargeCheck"));
    QVERIFY(autoEnlarge);
    auto* tabs = window.findChild<QTabWidget*>(QStringLiteral("tabs"));
    QVERIFY(tabs);
    auto* mtf = window.findChild<QAction*>(QStringLiteral("mtfAction"));
    QVERIFY(mtf);
    auto* pixelLabel = window.findChild<QLabel*>(QStringLiteral("pixelLabel"));
    QVERIFY(pixelLabel);

    QCOMPARE(view->imageSize(), QSize(256, 192));
    QCOMPARE(histogramTable->model()->rowCount(), 256);
    QVERIFY(metadataTable->model()->rowCount() > 4);
    QVERIFY(status->text().contains(QStringLiteral("Bayer RGGB")));
    QVERIFY(debayer->isEnabled());
    QVERIFY(debayer->isCheckable());
    QVERIFY(!debayer->isChecked());
    QVERIFY(!fullFrame->isEnabled());
    QVERIFY(mtf->isEnabled());
    QCOMPARE(histogramTable->model()->columnCount(), 5);
    QCOMPARE(histogramTable->model()->headerData(2, Qt::Horizontal).toString(),
             QStringLiteral("R"));
    QCOMPARE(pixelLabel->text(), QStringLiteral("x=--, y=--"));
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-default.png")));

    const QSize display = view->displaySize();
    const auto hoverAt = [&](double imageX, double imageY) {
        const QPoint position(
            static_cast<int>((imageX + 0.5) * display.width() / 256.0),
            static_cast<int>((imageY + 0.5) * display.height() / 192.0));
        QMouseEvent move(QEvent::MouseMove, QPointF(position), QPointF(position), Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &move);
        QCoreApplication::processEvents();
    };
    hoverAt(10, 5);
    QVERIFY(pixelLabel->text().contains(QStringLiteral("x=10")));
    QVERIFY(pixelLabel->text().contains(QStringLiteral("y=5")));
    QVERIFY(pixelLabel->text().contains(QStringLiteral("555")));
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-hover.png")));

    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(view->viewport(), &leave);
    QCoreApplication::processEvents();
    QCOMPARE(pixelLabel->text(), QStringLiteral("x=--, y=--"));

    // MTF on the raw Bayer frame exercises the grayscale-replication path.
    const QImage rawBeforeMtf = view->currentImage();
    mtf->trigger();
    QCoreApplication::processEvents();
    QVERIFY(mtf->isChecked());
    QVERIFY(status->text().contains(QStringLiteral("MTF")));
    QVERIFY(view->currentImage() != rawBeforeMtf);
    hoverAt(10, 5);
    QVERIFY(pixelLabel->text().contains(QStringLiteral("MTF=")));
    QCOMPARE(histogramTable->model()->columnCount(), 5);
    QCOMPARE(histogramTable->model()->headerData(2, Qt::Horizontal).toString(),
             QStringLiteral("R"));
    mtf->trigger();
    QCoreApplication::processEvents();
    QVERIFY(!mtf->isChecked());
    QCOMPARE(view->currentImage(), rawBeforeMtf);
    QCOMPARE(histogramTable->model()->columnCount(), 5);

    // Debayer is a toggle: on, off, then on again for the MTF tests below.
    debayer->trigger();
    QCoreApplication::processEvents();
    QVERIFY(debayer->isChecked());
    QCOMPARE(view->imageSize(), QSize(128, 96));
    QVERIFY(status->text().contains(QStringLiteral("Debayered RGB")));
    QCOMPARE(histogramTable->model()->rowCount(), 256);
    QCOMPARE(histogramTable->model()->columnCount(), 5);
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-debayer.png")));

    debayer->trigger();
    QCoreApplication::processEvents();
    QVERIFY(!debayer->isChecked());
    QCOMPARE(view->imageSize(), QSize(256, 192));
    QVERIFY(status->text().contains(QStringLiteral("Bayer RGGB")));
    QCOMPARE(histogramTable->model()->columnCount(), 5);
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-debayer-off.png")));

    debayer->trigger();
    QCoreApplication::processEvents();
    QVERIFY(debayer->isChecked());
    QCOMPARE(view->imageSize(), QSize(128, 96));

    QVERIFY(mtf->isEnabled());
    QVERIFY(!mtf->isChecked());
    const QImage beforeMtf = view->currentImage();
    mtf->trigger();
    QCoreApplication::processEvents();
    QVERIFY(mtf->isChecked());
    QVERIFY(status->text().contains(QStringLiteral("MTF")));
    QVERIFY(view->currentImage() != beforeMtf);
    QCOMPARE(histogramTable->model()->rowCount(), 256);
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-mtf.png")));

    mtf->trigger();
    QCoreApplication::processEvents();
    QVERIFY(!mtf->isChecked());
    QVERIFY(!status->text().contains(QStringLiteral("MTF")));
    QCOMPARE(view->currentImage(), beforeMtf);

    range->setCurrentIndex(4); // 14-bit
    QCoreApplication::processEvents();
    QVERIFY(status->text().contains(QStringLiteral("%")));
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-range14.png")));

    autoEnlarge->setChecked(false);
    QCoreApplication::processEvents();
    QVERIFY(status->text().contains(QStringLiteral("100%")));
    autoEnlarge->setChecked(true);
    QCoreApplication::processEvents();

    const QString dngPath = QString::fromUtf8(FITSVIEWER_SAMPLE_DIR)
        + QStringLiteral("/20260902-142604_FreeShoot_01.dng");
    if (!QFileInfo::exists(dngPath))
        QSKIP("sample DNG is not present");

    range->setCurrentIndex(0); // Auto for the DNG screenshots
    QVERIFY(window.loadFile(dngPath));
    QCoreApplication::processEvents();
    QVERIFY(status->text().contains(QStringLiteral("Active area")));
    QVERIFY(fullFrame->isEnabled());
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-dng-active.png")));

    tabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-dng-headers.png")));
    tabs->setCurrentIndex(0);

    window.showFullFrame(true);
    QCoreApplication::processEvents();
    QVERIFY(fullFrame->isChecked());
    QVERIFY(status->text().contains(QStringLiteral("Full raw frame")));
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-dng-full.png")));
}

void UiTest::grayscaleHistogramHasOneColumn()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("gray.fits"));
    try {
        testutil::writeGrayscaleFits(path, 64, 48);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    const QString outputDirectory = QString::fromUtf8(FITSVIEWER_TEST_OUTPUT_DIR);
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    QCoreApplication::processEvents();
    QVERIFY(window.loadFile(path));
    QCoreApplication::processEvents();
    QTest::qWait(50);

    auto* view = window.findChild<ImageView*>(QStringLiteral("imageView"));
    QVERIFY(view);
    auto* histogramTable = window.findChild<QTableView*>(QStringLiteral("histogramTable"));
    QVERIFY(histogramTable);
    auto* status = window.findChild<QLabel*>(QStringLiteral("statusLabel"));
    QVERIFY(status);
    auto* debayer = window.findChild<QAction*>(QStringLiteral("debayerAction"));
    QVERIFY(debayer);
    auto* mtf = window.findChild<QAction*>(QStringLiteral("mtfAction"));
    QVERIFY(mtf);
    auto* pixelLabel = window.findChild<QLabel*>(QStringLiteral("pixelLabel"));
    QVERIFY(pixelLabel);

    QVERIFY(status->text().contains(QStringLiteral("Grayscale")));
    QVERIFY(!debayer->isEnabled());
    QCOMPARE(histogramTable->model()->columnCount(), 3);
    QCOMPARE(histogramTable->model()->rowCount(), 256);
    QCOMPARE(histogramTable->model()->headerData(2, Qt::Horizontal).toString(),
             QStringLiteral("Gray"));

    const QPoint expected = viewportPixel(QPoint(10, 10), view->displaySize(), view->imageSize());
    QVERIFY(expected.x() >= 0);
    const int expectedGray = 100 + (expected.x() * 37 + expected.y() * 17) % 16000;
    QMouseEvent move(QEvent::MouseMove, QPointF(10, 10), QPointF(10, 10), Qt::NoButton,
                     Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &move);
    QCoreApplication::processEvents();
    QVERIFY2(pixelLabel->text().contains(QStringLiteral("x=%1").arg(expected.x())),
             qPrintable(pixelLabel->text()));
    QVERIFY2(pixelLabel->text().contains(QStringLiteral("gray=%1").arg(expectedGray)),
             qPrintable(pixelLabel->text()));

    mtf->trigger();
    QCoreApplication::processEvents();
    QVERIFY(mtf->isChecked());
    QVERIFY(status->text().contains(QStringLiteral("MTF")));
    QCOMPARE(histogramTable->model()->columnCount(), 3);
    QVERIFY(window.grab().save(outputDirectory + QStringLiteral("/ui-gray-mtf.png")));
}

void UiTest::zoomDropAndPasteInteract()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fitsPath = directory.filePath(QStringLiteral("interact.fits"));
    try {
        testutil::writeBayerFits(fitsPath, 128, 96);
    } catch (const std::exception& error) {
        QFAIL(error.what());
    }

    MainWindow window;
    window.resize(1024, 700);
    window.show();
    QCoreApplication::processEvents();
    QVERIFY(window.loadFile(fitsPath));
    QCoreApplication::processEvents();

    auto* view = window.findChild<ImageView*>(QStringLiteral("imageView"));
    QVERIFY(view);
    auto* status = window.findChild<QLabel*>(QStringLiteral("statusLabel"));
    QVERIFY(status);
    QCOMPARE(view->zoom(), 1.0);

    QWheelEvent zoomIn(QPointF(100, 100), QPointF(100, 100), QPoint(), QPoint(0, 120),
                       Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(view->viewport(), &zoomIn);
    QVERIFY(view->zoom() > 1.0);

    const double zoomed = view->zoom();
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(100, 100), QPointF(100, 100),
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &doubleClick);
    QCOMPARE(view->zoom(), 1.0);
    QVERIFY(zoomed > 1.0);

    auto* mime = new QMimeData;
    mime->setUrls({QUrl::fromLocalFile(fitsPath)});
    QDragEnterEvent enterEvent(QPoint(100, 100), Qt::CopyAction, mime, Qt::LeftButton,
                               Qt::NoModifier);
    QApplication::sendEvent(&window, &enterEvent);
    QVERIFY(enterEvent.isAccepted());

    QDropEvent dropEvent(QPointF(100, 100), Qt::CopyAction, mime, Qt::LeftButton,
                         Qt::NoModifier);
    QApplication::sendEvent(&window, &dropEvent);
    QVERIFY(dropEvent.isAccepted());
    QCOMPARE(view->imageSize(), QSize(128, 96));
    delete mime;

    QApplication::clipboard()->setText(fitsPath);
    auto* paste = window.findChild<QAction*>(QStringLiteral("pasteAction"));
    QVERIFY(paste);
    paste->trigger();
    QCoreApplication::processEvents();
    QCOMPARE(view->imageSize(), QSize(128, 96));
    QVERIFY(status->text().contains(QStringLiteral("128×96")));
}

QTEST_MAIN(UiTest)
#include "test_ui.moc"

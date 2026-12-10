#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QDebug>
#include <QIcon>
#include <QPixmap>
#include <QRegularExpression>
#include <QTimer>

int main(int argc, char* argv[])
{
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("fitsviewer"));
    QApplication::setApplicationDisplayName(QStringLiteral("FITS / DNG Image Viewer"));
    QApplication::setApplicationVersion(QStringLiteral(FITSVIEWER_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("fitsviewer"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("View FITS and DNG astronomy images with Bayer debayering, RGB "
                       "histograms and header inspection."));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption screenshotOption(
        QStringList{QStringLiteral("s"), QStringLiteral("screenshot")},
        QStringLiteral("Render the window to a PNG file and exit."),
        QStringLiteral("path"));
    QCommandLineOption sizeOption(
        QStringList{QStringLiteral("size")},
        QStringLiteral("Window size for --screenshot, for example 1280x820."),
        QStringLiteral("WxH"));
    QCommandLineOption debayerOption(
        QStringList{QStringLiteral("debayer")},
        QStringLiteral("Debayer the loaded Bayer frame before showing the window."));
    QCommandLineOption fullFrameOption(
        QStringList{QStringLiteral("full-frame")},
        QStringLiteral("Show the full raw frame (including masked borders) if available."));
    QCommandLineOption mtfOption(
        QStringList{QStringLiteral("mtf")},
        QStringLiteral("Apply the edssdk MTF stretch after loading."));
    parser.addOption(screenshotOption);
    parser.addOption(sizeOption);
    parser.addOption(debayerOption);
    parser.addOption(fullFrameOption);
    parser.addOption(mtfOption);
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QStringLiteral("FITS or DNG file to open."),
                                 QStringLiteral("[file]"));
    parser.process(application);

    fv::MainWindow window;
    window.setWindowIcon(QIcon(QStringLiteral(":/icons/fitsviewer.png")));

    if (parser.isSet(sizeOption)) {
        const QString value = parser.value(sizeOption);
        static const QRegularExpression pattern(QStringLiteral("^(\\d+)x(\\d+)$"));
        const QRegularExpressionMatch match = pattern.match(value);
        if (match.hasMatch()) {
            window.resize(match.captured(1).toInt(), match.captured(2).toInt());
        } else {
            qWarning() << "Ignoring invalid --size value:" << value;
        }
    }

    window.show();

    const QString screenshotPath = parser.value(screenshotOption);
    const QStringList arguments = parser.positionalArguments();
    bool loaded = true;
    if (!arguments.isEmpty())
        loaded = window.loadFile(arguments.first(), screenshotPath.isEmpty());
    if (!loaded && !screenshotPath.isEmpty())
        return 1;

    if (parser.isSet(debayerOption))
        window.debayerCurrentImage();
    if (parser.isSet(fullFrameOption))
        window.showFullFrame(true);
    if (parser.isSet(mtfOption)) {
        if (QAction* action = window.findChild<QAction*>(QStringLiteral("mtfAction")))
            action->trigger();
    }

    if (!screenshotPath.isEmpty()) {
        QTimer::singleShot(500, &window, [&window, screenshotPath] {
            const QPixmap pixmap = window.grab();
            if (pixmap.isNull() || !pixmap.save(screenshotPath)) {
                qWarning() << "Could not save screenshot to" << screenshotPath;
                QCoreApplication::exit(1);
                return;
            }
            QCoreApplication::quit();
        });
    }

    return application.exec();
}

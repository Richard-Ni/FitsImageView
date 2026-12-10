#include "MainWindow.h"

#include "HistogramWidget.h"
#include "ImageView.h"
#include "Loader.h"
#include "TableModels.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableView>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <exception>

namespace fv {
namespace {

QString formatPixelValue(float value)
{
    if (std::isnan(value))
        return QStringLiteral("nan");
    if (std::isinf(value))
        return value > 0.0f ? QStringLiteral("inf") : QStringLiteral("-inf");
    if (value == 0.0f)
        return QStringLiteral("0");
    return QString::number(static_cast<double>(value), 'g', 7);
}

QString firstLocalPath(const QMimeData* mime)
{
    if (!mime)
        return QString();

    if (mime->hasUrls()) {
        for (const QUrl& url : mime->urls()) {
            if (!url.isLocalFile())
                continue;
            const QString path = url.toLocalFile();
            if (QFileInfo(path).isFile())
                return path;
        }
    }

    if (mime->hasText()) {
        const QStringList lines = mime->text().split(QLatin1Char('\n'));
        for (QString line : lines) {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                continue;
            const QUrl url(line);
            QString path = url.isLocalFile() ? url.toLocalFile() : line;
            if (path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
                path = path.mid(1, path.size() - 2);
            if (QFileInfo(path).isFile())
                return path;
        }
    }
    return QString();
}

void configureTable(QTableView* table)
{
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->setWordWrap(false);
    table->setTextElideMode(Qt::ElideRight);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(20);
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setStretchLastSection(true);
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("FITS / DNG Image Viewer (Qt6)"));
    resize(1280, 820);
    setMinimumSize(900, 620);
    setAcceptDrops(true);
    buildUi();
}

void MainWindow::buildUi()
{
    QToolBar* toolbar = addToolBar(QStringLiteral("Main"));
    toolbar->setObjectName(QStringLiteral("mainToolbar"));
    toolbar->setMovable(false);
    toolbar->setFloatable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    QAction* openAction = new QAction(QStringLiteral("Open Image"), this);
    openAction->setObjectName(QStringLiteral("openAction"));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::openFileDialog);
    toolbar->addAction(openAction);

    m_debayerAction = new QAction(QStringLiteral("Debayer"), this);
    m_debayerAction->setObjectName(QStringLiteral("debayerAction"));
    m_debayerAction->setCheckable(true);
    m_debayerAction->setEnabled(false);
    m_debayerAction->setToolTip(QStringLiteral("切换 Bayer 原始帧与 Debayer 后的 RGB"));
    connect(m_debayerAction, &QAction::triggered, this,
            [this](bool checked) { setDebayerActive(checked); });
    toolbar->addAction(m_debayerAction);

    m_mtfAction = new QAction(QStringLiteral("MTF Stretch"), this);
    m_mtfAction->setObjectName(QStringLiteral("mtfAction"));
    m_mtfAction->setCheckable(true);
    m_mtfAction->setEnabled(false);
    m_mtfAction->setToolTip(
        mtfStretchAvailable()
            ? QStringLiteral("点击应用 edssdk MTF 拉伸；再次点击恢复原显示")
            : QStringLiteral("此构建未启用 edssdk MTF 拉伸"));
    connect(m_mtfAction, &QAction::toggled, this, &MainWindow::setMtfActive);
    toolbar->addAction(m_mtfAction);

    const auto addGap = [toolbar](int width) {
        QWidget* gap = new QWidget(toolbar);
        gap->setFixedWidth(width);
        gap->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        toolbar->addWidget(gap);
    };

    addGap(12);
    toolbar->addWidget(new QLabel(QStringLiteral("Y scale:"), toolbar));
    addGap(4);

    QRadioButton* logButton = new QRadioButton(QStringLiteral("Log"), toolbar);
    logButton->setObjectName(QStringLiteral("logScaleButton"));
    logButton->setChecked(true);
    QRadioButton* linearButton = new QRadioButton(QStringLiteral("Linear"), toolbar);
    linearButton->setObjectName(QStringLiteral("linearScaleButton"));
    connect(logButton, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            m_histogramWidget->setLogScale(true);
    });
    connect(linearButton, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            m_histogramWidget->setLogScale(false);
    });
    toolbar->addWidget(logButton);
    addGap(2);
    toolbar->addWidget(linearButton);

    addGap(12);
    toolbar->addWidget(new QLabel(QStringLiteral("Range:"), toolbar));
    addGap(4);
    m_rangeCombo = new QComboBox(toolbar);
    m_rangeCombo->setObjectName(QStringLiteral("rangeCombo"));
    m_rangeCombo->addItem(QStringLiteral("Auto"));
    m_rangeCombo->addItem(QStringLiteral("8-bit (255)"), 255.0);
    m_rangeCombo->addItem(QStringLiteral("10-bit (1023)"), 1023.0);
    m_rangeCombo->addItem(QStringLiteral("12-bit (4095)"), 4095.0);
    m_rangeCombo->addItem(QStringLiteral("14-bit (16383)"), 16383.0);
    m_rangeCombo->addItem(QStringLiteral("16-bit (65535)"), 65535.0);
    m_rangeCombo->addItem(QStringLiteral("Float 0-1"), 1.0);
    connect(m_rangeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
                invalidateDisplayCaches();
                rebuildDisplay(true);
            });
    toolbar->addWidget(m_rangeCombo);

    addGap(12);
    m_fullFrameCheck = new QCheckBox(QStringLiteral("Full raw frame"), toolbar);
    m_fullFrameCheck->setObjectName(QStringLiteral("fullFrameCheck"));
    m_fullFrameCheck->setEnabled(false);
    connect(m_fullFrameCheck, &QCheckBox::toggled, this, &MainWindow::toggleFullFrame);
    toolbar->addWidget(m_fullFrameCheck);
    addGap(8);

    m_autoEnlargeCheck = new QCheckBox(QStringLiteral("Auto enlarge"), toolbar);
    m_autoEnlargeCheck->setObjectName(QStringLiteral("autoEnlargeCheck"));
    m_autoEnlargeCheck->setChecked(true);
    connect(m_autoEnlargeCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_imageView)
            m_imageView->setAutoEnlarge(checked);
    });
    toolbar->addWidget(m_autoEnlargeCheck);

    m_statusLabel = new QLabel(
        QStringLiteral("Open Image / drop a FITS or DNG file / paste a path with Ctrl+V"), this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_statusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusBar()->addWidget(m_statusLabel, 1);

    m_pixelLabel = new QLabel(QStringLiteral("x=--, y=--"), this);
    m_pixelLabel->setObjectName(QStringLiteral("pixelLabel"));
    m_pixelLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_pixelLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_pixelLabel->setMinimumWidth(170);
    statusBar()->addPermanentWidget(m_pixelLabel);

    QAction* pasteAction = new QAction(this);
    pasteAction->setObjectName(QStringLiteral("pasteAction"));
    pasteAction->setShortcut(QKeySequence::Paste);
    pasteAction->setShortcutContext(Qt::WindowShortcut);
    addAction(pasteAction);
    connect(pasteAction, &QAction::triggered, this, &MainWindow::pasteFile);

    QSplitter* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setObjectName(QStringLiteral("bodySplitter"));
    splitter->setChildrenCollapsible(false);

    m_imageView = new ImageView(splitter);
    m_imageView->setObjectName(QStringLiteral("imageView"));
    splitter->addWidget(m_imageView);
    connect(m_imageView, &ImageView::viewChanged, this, &MainWindow::updateStatus);
    connect(m_imageView, &ImageView::hoverPositionChanged, this,
            &MainWindow::updatePixelReadout);

    QTabWidget* tabs = new QTabWidget(splitter);
    tabs->setObjectName(QStringLiteral("tabs"));

    QWidget* histogramTab = new QWidget(tabs);
    QVBoxLayout* histogramLayout = new QVBoxLayout(histogramTab);
    histogramLayout->setContentsMargins(8, 8, 8, 8);
    histogramLayout->setSpacing(8);

    m_histogramWidget = new HistogramWidget(histogramTab);
    m_histogramWidget->setObjectName(QStringLiteral("histogramWidget"));
    histogramLayout->addWidget(m_histogramWidget, 3);

    m_histogramTable = new QTableView(histogramTab);
    m_histogramTable->setObjectName(QStringLiteral("histogramTable"));
    m_histogramModel = new HistogramTableModel(this);
    m_histogramTable->setModel(m_histogramModel);
    configureTable(m_histogramTable);
    QHeaderView* histogramHeader = m_histogramTable->horizontalHeader();
    histogramHeader->setStretchLastSection(false);
    histogramHeader->setSectionResizeMode(QHeaderView::ResizeToContents);
    histogramLayout->addWidget(m_histogramTable, 2);
    tabs->addTab(histogramTab, QStringLiteral("RGB Histogram"));

    QWidget* metadataTab = new QWidget(tabs);
    QVBoxLayout* metadataLayout = new QVBoxLayout(metadataTab);
    metadataLayout->setContentsMargins(8, 8, 8, 8);
    m_metadataTable = new QTableView(metadataTab);
    m_metadataTable->setObjectName(QStringLiteral("metadataTable"));
    m_metadataModel = new MetadataTableModel(this);
    m_metadataTable->setModel(m_metadataModel);
    configureTable(m_metadataTable);
    m_metadataTable->setColumnWidth(0, 74);
    m_metadataTable->setColumnWidth(1, 185);
    m_metadataTable->setColumnWidth(2, 240);
    m_metadataTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    metadataLayout->addWidget(m_metadataTable);
    tabs->addTab(metadataTab, QStringLiteral("File Header"));

    splitter->addWidget(tabs);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({850, 430});
    setCentralWidget(splitter);
}

void MainWindow::openFileDialog()
{
    const QString initial = m_path.isEmpty() ? QDir::homePath() : m_path;
    const QString filename = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open Image"), initial,
        QStringLiteral("FITS/DNG files (*.fits *.fit *.fts *.dng);;FITS files (*.fits *.fit *.fts);;"
                       "DNG files (*.dng);;All files (*)"));
    if (!filename.isEmpty())
        loadFile(filename);
}

void MainWindow::pasteFile()
{
    const QString path = firstLocalPath(QGuiApplication::clipboard()->mimeData());
    if (path.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("剪贴板里没有可用的文件路径"));
        return;
    }
    loadFile(path);
}

bool MainWindow::loadFile(const QString& path, bool showErrors)
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_statusLabel->setText(QStringLiteral("Loading %1 ...").arg(QFileInfo(path).fileName()));
    QApplication::processEvents();

    LoadedImage loaded;
    try {
        loaded = loadImage(path);
    } catch (const std::exception& error) {
        QApplication::restoreOverrideCursor();
        showError(QStringLiteral("Cannot open image"), QString::fromUtf8(error.what()), showErrors);
        return false;
    } catch (...) {
        QApplication::restoreOverrideCursor();
        showError(QStringLiteral("Cannot open image"), QStringLiteral("未知错误"), showErrors);
        return false;
    }
    QApplication::restoreOverrideCursor();

    m_loaded = std::move(loaded);
    m_path = QFileInfo(path).absoluteFilePath();
    m_pattern = m_loaded.pattern;
    m_rgb = ImageData();
    m_hasRgbData = false;
    m_isDebayered = m_loaded.isRgb;
    m_debayerActive = false;
    m_showFull = false;
    m_imageView->clearHover();
    m_mtfActive = false;
    m_mtfError.clear();
    m_mtfInfo = MtfInfo{};

    {
        const QSignalBlocker blocker(m_fullFrameCheck);
        m_fullFrameCheck->setChecked(false);
    }
    {
        const QSignalBlocker blocker(m_mtfAction);
        m_mtfAction->setChecked(false);
    }
    {
        const QSignalBlocker blocker(m_debayerAction);
        m_debayerAction->setChecked(false);
    }
    updateMtfAction();
    updateDebayerAction();
    m_fullFrameCheck->setEnabled(hasMaskedBorder());
    m_metadataModel->setRows(m_loaded.metadata);

    invalidateDataCaches();
    rebuildDisplay(true);
    m_imageView->resetZoom();
    updateStatus();

    setWindowTitle(QStringLiteral("FITS / DNG Image Viewer (Qt6) — %1")
                       .arg(QFileInfo(m_path).fileName()));
    return true;
}

void MainWindow::debayerCurrentImage()
{
    if (!m_loaded.isBayer || m_debayerActive)
        return;
    {
        const QSignalBlocker blocker(m_debayerAction);
        m_debayerAction->setChecked(true);
    }
    setDebayerActive(true);
}

void MainWindow::showFullFrame(bool enabled)
{
    if (!m_fullFrameCheck->isEnabled())
        return;
    m_fullFrameCheck->setChecked(enabled);
}

FrameView MainWindow::currentView() const
{
    FrameView view;
    if (!m_loaded.image.isEmpty()) {
        if (m_isDebayered) {
            if (m_hasRgbData && !m_rgb.isEmpty()) {
                view.image = &m_rgb;
                view.width = m_rgb.width;
                view.height = m_rgb.height;
                view.channels = 3;
                return view;
            }
            if (m_loaded.isRgb) {
                view.image = &m_loaded.image;
                view.width = m_loaded.image.width;
                view.height = m_loaded.image.height;
                view.channels = 3;
                return view;
            }
            return FrameView();
        }

        view.image = &m_loaded.image;
        view.channels = 1;
        view.width = m_loaded.image.width;
        view.height = m_loaded.image.height;
        if (m_loaded.hasActiveArea && !m_showFull) {
            const ActiveArea& area = m_loaded.activeArea;
            view.x = area.left;
            view.y = area.top;
            view.width = area.width();
            view.height = area.height();
        }
    }
    return view;
}

QString MainWindow::currentPattern() const
{
    if (m_isDebayered || !m_loaded.hasActiveArea || m_showFull)
        return m_pattern;
    const ActiveArea& area = m_loaded.activeArea;
    return shiftBayerPattern(m_pattern, area.top, area.left);
}

bool MainWindow::hasMaskedBorder() const
{
    if (m_loaded.isRgb || !m_loaded.hasActiveArea || m_loaded.image.channels != 1)
        return false;
    const ActiveArea full{0, 0, m_loaded.image.height, m_loaded.image.width};
    return m_loaded.activeArea != full;
}

double MainWindow::resolvedFullScale()
{
    const QVariant value = m_rangeCombo->currentData();
    if (value.isValid())
        return value.toDouble();
    if (!m_autoScaleValid) {
        m_autoScale = detectFullScale(currentView());
        m_autoScaleValid = true;
    }
    return m_autoScale;
}

void MainWindow::invalidateDataCaches()
{
    m_autoScaleValid = false;
    invalidateDisplayCaches();
}

void MainWindow::invalidateDisplayCaches()
{
    m_displayImage = QImage();
    m_displayKey = -1.0;
    invalidateStretchCaches();
}

void MainWindow::invalidateStretchCaches()
{
    m_mtfImage = QImage();
    m_mtfKey = -1.0;
}

void MainWindow::rebuildDisplay(bool updateHistogram)
{
    const FrameView view = currentView();
    if (!view.isValid())
        return;

    const double fullScale = resolvedFullScale();
    if (m_displayImage.isNull() || m_displayKey != fullScale) {
        m_displayImage = normalizeForDisplay(view, fullScale);
        m_displayKey = fullScale;
    }

    if (m_mtfActive && (m_mtfImage.isNull() || m_mtfKey != fullScale)) {
        const MtfOutcome outcome = mtfStretch(view, fullScale);
        if (outcome.ok) {
            m_mtfImage = outcome.image;
            m_mtfKey = fullScale;
            m_mtfInfo = outcome.info;
            m_mtfError.clear();
        } else {
            m_mtfActive = false;
            m_mtfImage = QImage();
            m_mtfKey = -1.0;
            m_mtfInfo = MtfInfo{};
            m_mtfError = outcome.error;
            const QSignalBlocker blocker(m_mtfAction);
            m_mtfAction->setChecked(false);
            m_mtfAction->setText(QStringLiteral("MTF Stretch"));
            m_mtfAction->setToolTip(outcome.error);
        }
    }

    const bool stretched = m_mtfActive && !m_mtfImage.isNull();
    m_imageView->setSourceImage(stretched ? m_mtfImage : m_displayImage);
    m_imageView->setActiveAreaOverlay(
        m_showFull && hasMaskedBorder(), m_loaded.activeArea,
        QSize(m_loaded.image.width, m_loaded.image.height));

    if (updateHistogram) {
        const double histogramScale = stretched ? 255.0 : fullScale;
        if (stretched) {
            if (m_loaded.isBayer && view.channels == 1) {
                // The MTF output of a Bayer frame is replicated grayscale, but
                // the histogram still belongs to the CFA channels.
                m_histogram = computeBayerHistogramMap(m_mtfImage, currentPattern(), 255.0);
            } else {
                m_histogram = computeHistogramMap(m_mtfImage, 255.0, view.channels == 1);
            }
        } else if (view.channels == 3) {
            m_histogram = computeHistogramMap(view, fullScale);
        } else if (m_loaded.isBayer) {
            m_histogram = computeBayerHistogramMap(view, currentPattern(), fullScale);
        } else {
            m_histogram = computeHistogramMap(view, fullScale);
        }
        m_histogramWidget->setHistogram(m_histogram, histogramScale);
        m_histogramModel->setHistogram(m_histogram, histogramScale);
    }
    updateStatus();
}

void MainWindow::setMtfActive(bool active)
{
    if (m_mtfActive == active)
        return;

    if (active && (!mtfStretchAvailable() || !currentView().isValid())) {
        const QSignalBlocker blocker(m_mtfAction);
        m_mtfAction->setChecked(false);
        return;
    }

    m_mtfActive = active;
    m_mtfError.clear();
    if (!active)
        m_mtfInfo = MtfInfo{};
    invalidateStretchCaches();

    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_statusLabel->setText(active ? QStringLiteral("Applying MTF stretch ...")
                                  : QStringLiteral("Restoring original view ..."));
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    rebuildDisplay(true);
    QApplication::restoreOverrideCursor();
    updateMtfAction();
    updateStatus();
}

void MainWindow::updateMtfAction()
{
    if (!m_mtfAction)
        return;
    const bool available = mtfStretchAvailable();
    m_mtfAction->setEnabled(available && !m_path.isEmpty() && currentView().isValid());
    m_mtfAction->setText(m_mtfActive ? QStringLiteral("MTF Stretch ✓")
                                     : QStringLiteral("MTF Stretch"));
    if (!available)
        m_mtfAction->setToolTip(QStringLiteral("此构建未启用 edssdk MTF 拉伸"));
    else if (!m_mtfError.isEmpty())
        m_mtfAction->setToolTip(m_mtfError);
    else
        m_mtfAction->setToolTip(
            QStringLiteral("点击应用 edssdk MTF 拉伸；再次点击恢复原显示"));
}

void MainWindow::deactivateDebayer()
{
    if (!m_debayerActive)
        return;
    m_debayerActive = false;
    m_isDebayered = false;
    m_hasRgbData = false;
    m_rgb = ImageData();
    invalidateDataCaches();
    rebuildDisplay(true);
    updateStatus();
}

void MainWindow::setDebayerActive(bool active)
{
    if (active == m_debayerActive) {
        updateDebayerAction();
        return;
    }

    if (active && (!m_loaded.isBayer || !currentView().isValid())) {
        const QSignalBlocker blocker(m_debayerAction);
        m_debayerAction->setChecked(false);
        updateDebayerAction();
        return;
    }

    if (active)
        debayer();
    else
        deactivateDebayer();
    updateDebayerAction();
}

void MainWindow::updateDebayerAction()
{
    if (!m_debayerAction)
        return;
    m_debayerAction->setEnabled(m_loaded.isBayer);
    m_debayerAction->setText(m_debayerActive ? QStringLiteral("Debayer ✓")
                                             : QStringLiteral("Debayer"));
    m_debayerAction->setToolTip(
        m_loaded.isBayer
            ? QStringLiteral("切换 Bayer 原始帧与 Debayer 后的 RGB")
            : QStringLiteral("当前图像不是 Bayer 原始帧，无法 Debayer"));
}

void MainWindow::debayer()
{
    const FrameView view = currentView();
    if (!view.isValid() || !m_loaded.isBayer || view.channels != 1)
        return;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_statusLabel->setText(QStringLiteral("Debayering ..."));
    QApplication::processEvents();

    m_rgb = debayerBayer(view, currentPattern());
    m_hasRgbData = true;
    m_debayerActive = true;
    m_isDebayered = true;
    invalidateDataCaches();
    rebuildDisplay(true);
    QApplication::restoreOverrideCursor();
    updateStatus();
}

void MainWindow::toggleFullFrame(bool checked)
{
    if (m_showFull == checked)
        return;
    m_showFull = checked;

    if (m_loaded.isRgb) {
        m_showFull = false;
        return;
    }
    if (m_debayerActive) {
        debayer(); // re-decode from the newly chosen frame
        return;
    }
    invalidateDataCaches();
    rebuildDisplay(true);
}

void MainWindow::updateStatus()
{
    const FrameView view = currentView();
    if (!view.isValid() || m_path.isEmpty())
        return;

    QString detail;
    if (m_isDebayered)
        detail = m_loaded.isRgb ? QStringLiteral("RGB") : QStringLiteral("Debayered RGB");
    else if (m_loaded.isBayer)
        detail = QStringLiteral("Bayer %1").arg(currentPattern());
    else
        detail = QStringLiteral("Grayscale");

    QString scope;
    if (hasMaskedBorder())
        scope = m_showFull ? QStringLiteral("  |  Full raw frame")
                           : QStringLiteral("  |  Active area");

    QString stretch;
    if (m_mtfActive)
        stretch = QStringLiteral("  |  MTF");
    else if (!m_mtfError.isEmpty())
        stretch = QStringLiteral("  |  MTF failed");

    QString zoom;
    const int shown = m_imageView->displaySize().width();
    if (shown > 0) {
        const double percent = shown * 100.0 / view.width;
        zoom = QStringLiteral("  |  %1%").arg(QString::number(percent, 'f', 0));
    }
    QString text = QStringLiteral("%1  |  %2×%3  |  %4")
                       .arg(QFileInfo(m_path).fileName())
                       .arg(view.width)
                       .arg(view.height)
                       .arg(detail);
    text += scope;
    text += stretch;
    text += zoom;
    m_statusLabel->setText(text);

    if (m_mtfActive && m_mtfInfo.dataBits > 0) {
        QString tip = QStringLiteral("MTF %1-bit").arg(m_mtfInfo.dataBits);
        tip += QStringLiteral("  |  R: %1-%2 m=%3")
                   .arg(m_mtfInfo.shadows[0])
                   .arg(m_mtfInfo.highlights[0])
                   .arg(QString::number(m_mtfInfo.midtones[0], 'f', 3));
        tip += QStringLiteral("  |  G: %1-%2 m=%3")
                   .arg(m_mtfInfo.shadows[1])
                   .arg(m_mtfInfo.highlights[1])
                   .arg(QString::number(m_mtfInfo.midtones[1], 'f', 3));
        tip += QStringLiteral("  |  B: %1-%2 m=%3")
                   .arg(m_mtfInfo.shadows[2])
                   .arg(m_mtfInfo.highlights[2])
                   .arg(QString::number(m_mtfInfo.midtones[2], 'f', 3));
        m_statusLabel->setToolTip(tip);
    } else if (!m_mtfError.isEmpty()) {
        m_statusLabel->setToolTip(m_mtfError);
    } else {
        m_statusLabel->setToolTip(QString());
    }
}

void MainWindow::updatePixelReadout(const QPoint& imagePosition, bool inside)
{
    if (!m_pixelLabel)
        return;

    if (!inside) {
        m_pixelLabel->setText(QStringLiteral("x=--, y=--"));
        m_pixelLabel->setToolTip(QStringLiteral("将鼠标移到图像上查看像素坐标和值"));
        return;
    }

    const FrameView view = currentView();
    if (!view.isValid() || imagePosition.x() < 0 || imagePosition.y() < 0
        || imagePosition.x() >= view.width || imagePosition.y() >= view.height) {
        m_pixelLabel->setText(QStringLiteral("x=--, y=--"));
        m_pixelLabel->setToolTip(QString());
        return;
    }

    const float* pixel = view.at(imagePosition.y(), imagePosition.x());
    QString text = QStringLiteral("x=%1, y=%2  |  ").arg(imagePosition.x()).arg(imagePosition.y());
    if (view.channels == 1) {
        text += QStringLiteral("gray=%1").arg(formatPixelValue(pixel[0]));
    } else {
        text += QStringLiteral("R=%1 G=%2 B=%3")
                    .arg(formatPixelValue(pixel[0]))
                    .arg(formatPixelValue(pixel[1]))
                    .arg(formatPixelValue(pixel[2]));
    }

    if (m_mtfActive && !m_mtfImage.isNull()
        && m_mtfImage.rect().contains(imagePosition)) {
        const QColor stretched = m_mtfImage.pixelColor(imagePosition.x(), imagePosition.y());
        if (view.channels == 1) {
            text += QStringLiteral("  |  MTF=%1").arg(stretched.red());
        } else {
            text += QStringLiteral("  |  MTF=(%1,%2,%3)")
                        .arg(stretched.red())
                        .arg(stretched.green())
                        .arg(stretched.blue());
        }
    }
    m_pixelLabel->setText(text);

    QString tip = QStringLiteral("坐标从 0 开始；值为当前帧的原始样本");
    if (m_mtfActive)
        tip += QStringLiteral("；MTF 为拉伸后的 8-bit 显示值");
    tip += QStringLiteral("。");
    if (m_loaded.hasActiveArea && !m_showFull && hasMaskedBorder()) {
        const ActiveArea& area = m_loaded.activeArea;
        const int fullX = (m_isDebayered ? imagePosition.x() * 2 : imagePosition.x()) + area.left;
        const int fullY = (m_isDebayered ? imagePosition.y() * 2 : imagePosition.y()) + area.top;
        tip += QStringLiteral("\n全帧坐标: x=%1, y=%2").arg(fullX).arg(fullY);
    }
    m_pixelLabel->setToolTip(tip);
}

void MainWindow::showError(const QString& title, const QString& message, bool showDialog)
{
    m_statusLabel->setText(QStringLiteral("打开失败: %1").arg(message));
    if (showDialog)
        QMessageBox::critical(this, title, message);
    else
        qWarning().noquote() << title << ":" << message;
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!firstLocalPath(event->mimeData()).isEmpty()) {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void MainWindow::dragMoveEvent(QDragMoveEvent* event)
{
    if (!firstLocalPath(event->mimeData()).isEmpty()) {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QString path = firstLocalPath(event->mimeData());
    if (path.isEmpty()) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    loadFile(path);
}

} // namespace fv

#pragma once

#include "ImageAlgorithms.h"
#include "ImageTypes.h"
#include "MtfStretch.h"

#include <QMainWindow>
#include <QPoint>
#include <QString>

class QAction;
class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class QLabel;
class QRadioButton;
class QTableView;

namespace fv {

class HistogramTableModel;
class HistogramWidget;
class ImageView;
class MetadataTableModel;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

    /// Load and display a file.  Returns false (and optionally shows a dialog)
    /// when the file cannot be decoded.
    bool loadFile(const QString& path, bool showErrors = true);

    /// Public hooks used by the GUI tests and the --screenshot command line.
    void debayerCurrentImage();
    void showFullFrame(bool enabled);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void buildUi();
    void openFileDialog();
    void pasteFile();

    FrameView currentView() const;
    QString currentPattern() const;
    bool hasMaskedBorder() const;
    double resolvedFullScale();
    void invalidateDataCaches();
    void invalidateDisplayCaches();
    void rebuildDisplay(bool updateHistogram);
    void updateStatus();
    void updatePixelReadout(const QPoint& imagePosition, bool inside);
    void debayer();
    void deactivateDebayer();
    void setDebayerActive(bool active);
    void updateDebayerAction();
    void toggleFullFrame(bool checked);
    void setMtfActive(bool active);
    void invalidateStretchCaches();
    void updateMtfAction();
    void showError(const QString& title, const QString& message, bool showDialog);

    LoadedImage m_loaded;
    QString m_path;
    QString m_pattern = QStringLiteral("RGGB");
    ImageData m_rgb;
    bool m_hasRgbData = false;
    bool m_isDebayered = false;
    bool m_debayerActive = false;
    bool m_showFull = false;
    bool m_mtfActive = false;

    QImage m_displayImage;
    double m_displayKey = -1.0;
    double m_autoScale = kDisplayMax;
    bool m_autoScaleValid = false;
    QImage m_mtfImage;
    double m_mtfKey = -1.0;
    MtfInfo m_mtfInfo;
    QString m_mtfError;

    HistogramCounts m_histogram;

    ImageView* m_imageView = nullptr;
    HistogramWidget* m_histogramWidget = nullptr;
    HistogramTableModel* m_histogramModel = nullptr;
    MetadataTableModel* m_metadataModel = nullptr;
    QTableView* m_histogramTable = nullptr;
    QTableView* m_metadataTable = nullptr;
    QAction* m_debayerAction = nullptr;
    QAction* m_mtfAction = nullptr;
    QComboBox* m_rangeCombo = nullptr;
    QCheckBox* m_fullFrameCheck = nullptr;
    QCheckBox* m_autoEnlargeCheck = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_pixelLabel = nullptr;
};

} // namespace fv

#pragma once

#include "ImageTypes.h"

#include <QAbstractScrollArea>
#include <QImage>
#include <QPoint>
#include <QSize>

class QEvent;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;

namespace fv {

/// Scrollable image viewport.  It paints only the visible tile, using a
/// power-of-two pre-reduced copy for zoomed-out views, just like the Python
/// viewer's Tk canvas.
class ImageView : public QAbstractScrollArea
{
    Q_OBJECT
public:
    explicit ImageView(QWidget* parent = nullptr);

    void setSourceImage(const QImage& image);
    void clearImage();

    void setAutoEnlarge(bool enabled);
    bool autoEnlarge() const { return m_autoEnlarge; }

    void setActiveAreaOverlay(bool visible, const ActiveArea& area, QSize rawFrameSize);

    void resetZoom();
    void clearHover();

    double zoom() const { return m_zoom; }
    QSize displaySize() const { return m_displaySize; }
    QSize imageSize() const { return m_source.size(); }
    const QImage& currentImage() const { return m_source; }

signals:
    void viewChanged();
    void hoverPositionChanged(const QPoint& imagePosition, bool inside);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rescale();
    const QImage& reducedSource();
    void updateHover(const QPoint& viewportPosition);
    void refreshHover();

    QImage m_source;
    QImage m_reduced;
    int m_reducedFactor = 1;
    QSize m_displaySize;
    double m_zoom = 1.0;
    bool m_autoEnlarge = true;

    bool m_activeAreaVisible = false;
    ActiveArea m_activeArea;
    QSize m_rawFrameSize;

    bool m_dragging = false;
    QPoint m_dragPosition;

    bool m_hoverActive = false;
    QPoint m_lastHoverPosition;
};

} // namespace fv

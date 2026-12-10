#include "ImageView.h"

#include "ImageAlgorithms.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace fv {

ImageView::ImageView(QWidget* parent)
    : QAbstractScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setCursor(Qt::CrossCursor);
    viewport()->setMouseTracking(true);
    viewport()->installEventFilter(this);
    horizontalScrollBar()->setSingleStep(40);
    verticalScrollBar()->setSingleStep(40);

    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        viewport()->update();
        emit viewChanged();
        refreshHover();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        viewport()->update();
        emit viewChanged();
        refreshHover();
    });
}

void ImageView::setSourceImage(const QImage& image)
{
    m_source = image;
    m_reduced = QImage();
    m_reducedFactor = 1;
    rescale();
    viewport()->update();
    emit viewChanged();
    refreshHover();
}

void ImageView::clearImage()
{
    m_source = QImage();
    m_reduced = QImage();
    m_reducedFactor = 1;
    m_displaySize = QSize();
    horizontalScrollBar()->setRange(0, 0);
    verticalScrollBar()->setRange(0, 0);
    viewport()->update();
    emit viewChanged();
    clearHover();
}

void ImageView::setAutoEnlarge(bool enabled)
{
    if (m_autoEnlarge == enabled)
        return;
    m_autoEnlarge = enabled;
    rescale();
    viewport()->update();
    emit viewChanged();
    refreshHover();
}

void ImageView::setActiveAreaOverlay(bool visible, const ActiveArea& area, QSize rawFrameSize)
{
    m_activeAreaVisible = visible;
    m_activeArea = area;
    m_rawFrameSize = rawFrameSize;
    viewport()->update();
}

void ImageView::resetZoom()
{
    if (m_source.isNull())
        return;
    m_zoom = 1.0;
    horizontalScrollBar()->setValue(0);
    verticalScrollBar()->setValue(0);
    rescale();
    viewport()->update();
    emit viewChanged();
    refreshHover();
}

void ImageView::rescale()
{
    if (m_source.isNull()) {
        m_displaySize = QSize();
        horizontalScrollBar()->setRange(0, 0);
        verticalScrollBar()->setRange(0, 0);
        return;
    }

    const QSize viewportSize = viewport()->size();
    const int maxWidth = std::max(100, viewportSize.width() - 4);
    const int maxHeight = std::max(100, viewportSize.height() - 4);
    const double scale = displayScale(m_source.size(), QSize(maxWidth, maxHeight), m_zoom,
                                      m_autoEnlarge);
    m_displaySize = QSize(std::max(1, static_cast<int>(m_source.width() * scale)),
                          std::max(1, static_cast<int>(m_source.height() * scale)));

    const int maxX = std::max(0, m_displaySize.width() - viewportSize.width());
    const int maxY = std::max(0, m_displaySize.height() - viewportSize.height());
    horizontalScrollBar()->setRange(0, maxX);
    horizontalScrollBar()->setPageStep(viewportSize.width());
    verticalScrollBar()->setRange(0, maxY);
    verticalScrollBar()->setPageStep(viewportSize.height());
}

const QImage& ImageView::reducedSource()
{
    if (m_source.isNull())
        return m_source;
    const double scale = static_cast<double>(m_displaySize.width()) / m_source.width();
    const int factor = reductionFactor(scale);
    if (factor <= 1)
        return m_source;
    if (m_reduced.isNull() || m_reducedFactor != factor) {
        m_reduced = m_source.scaled(std::max(1, m_source.width() / factor),
                                    std::max(1, m_source.height() / factor),
                                    Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        m_reducedFactor = factor;
    }
    return m_reduced;
}

void ImageView::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), QColor(0x40, 0x40, 0x40));
    if (m_source.isNull() || m_displaySize.isEmpty())
        return;

    const QSize viewportSize = viewport()->size();
    const int viewWidth = std::min(viewportSize.width(), m_displaySize.width());
    const int viewHeight = std::min(viewportSize.height(), m_displaySize.height());
    const int offsetX = viewportOffset(horizontalScrollBar()->value(), viewWidth,
                                       m_displaySize.width());
    const int offsetY = viewportOffset(verticalScrollBar()->value(), viewHeight,
                                       m_displaySize.height());

    const QImage& source = reducedSource();
    const QRectF sourceBox = viewportBox(QPointF(offsetX, offsetY), QSize(viewWidth, viewHeight),
                                         m_displaySize, source.size());
    const QRectF targetBox(0.0, 0.0, viewWidth, viewHeight);

    // Enlarged pixels are shown as they are; shrinking uses smooth filtering.
    painter.setRenderHint(QPainter::SmoothPixmapTransform, source.width() > m_displaySize.width());
    painter.drawImage(targetBox, source, sourceBox);

    if (m_activeAreaVisible && m_rawFrameSize.isValid()) {
        const double sx = static_cast<double>(m_displaySize.width()) / m_rawFrameSize.width();
        const double sy = static_cast<double>(m_displaySize.height()) / m_rawFrameSize.height();
        QRectF rectangle(m_activeArea.left * sx, m_activeArea.top * sy,
                         m_activeArea.width() * sx, m_activeArea.height() * sy);
        rectangle.translate(-offsetX, -offsetY);
        QPen pen(QColor(0xff, 0x3b, 0x30));
        pen.setWidth(2);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(rectangle);
    }
}

void ImageView::resizeEvent(QResizeEvent* event)
{
    const QSize oldDisplay = m_displaySize;
    const int oldH = horizontalScrollBar()->value();
    const int oldV = verticalScrollBar()->value();
    const double anchorX = oldDisplay.width() > 0
        ? (oldH + viewport()->width() / 2.0) / oldDisplay.width()
        : 0.5;
    const double anchorY = oldDisplay.height() > 0
        ? (oldV + viewport()->height() / 2.0) / oldDisplay.height()
        : 0.5;

    QAbstractScrollArea::resizeEvent(event);
    rescale();

    if (oldDisplay.isValid()) {
        horizontalScrollBar()->setValue(static_cast<int>(
            anchorX * m_displaySize.width() - viewport()->width() / 2.0));
        verticalScrollBar()->setValue(static_cast<int>(
            anchorY * m_displaySize.height() - viewport()->height() / 2.0));
    }
    viewport()->update();
    emit viewChanged();
    refreshHover();
}

void ImageView::wheelEvent(QWheelEvent* event)
{
    if (m_source.isNull()) {
        event->ignore();
        return;
    }
    int delta = event->angleDelta().y();
    if (delta == 0)
        delta = event->pixelDelta().y();
    if (delta == 0) {
        event->ignore();
        return;
    }

    const double zoom = nextZoom(m_zoom, delta > 0 ? 1 : -1);
    if (qFuzzyCompare(zoom, m_zoom)) {
        event->accept();
        return;
    }

    const QPoint pointer = event->position().toPoint();
    const double anchorX = imageAnchor(horizontalScrollBar()->value() + pointer.x(),
                                       m_displaySize.width());
    const double anchorY = imageAnchor(verticalScrollBar()->value() + pointer.y(),
                                       m_displaySize.height());

    m_zoom = zoom;
    rescale();

    horizontalScrollBar()->setValue(viewportOffset(
        anchorX * m_displaySize.width() - pointer.x(), viewport()->width(),
        m_displaySize.width()));
    verticalScrollBar()->setValue(viewportOffset(
        anchorY * m_displaySize.height() - pointer.y(), viewport()->height(),
        m_displaySize.height()));

    viewport()->update();
    emit viewChanged();
    refreshHover();
    event->accept();
}

void ImageView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && !m_source.isNull()) {
        m_dragging = true;
        m_dragPosition = event->position().toPoint();
        m_lastHoverPosition = m_dragPosition;
        m_hoverActive = true;
        updateHover(m_dragPosition);
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QAbstractScrollArea::mousePressEvent(event);
}

void ImageView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging) {
        const QPoint position = event->position().toPoint();
        const QPoint delta = position - m_dragPosition;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        m_dragPosition = position;
        m_lastHoverPosition = position;
        m_hoverActive = true;
        updateHover(position);
        event->accept();
        return;
    }
    m_lastHoverPosition = event->position().toPoint();
    m_hoverActive = true;
    updateHover(m_lastHoverPosition);
    QAbstractScrollArea::mouseMoveEvent(event);
}

void ImageView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        viewport()->setCursor(Qt::CrossCursor);
        event->accept();
        return;
    }
    QAbstractScrollArea::mouseReleaseEvent(event);
}

void ImageView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        resetZoom();
        event->accept();
        return;
    }
    QAbstractScrollArea::mouseDoubleClickEvent(event);
}

bool ImageView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == viewport() && event->type() == QEvent::Leave)
        clearHover();
    return QAbstractScrollArea::eventFilter(watched, event);
}

void ImageView::clearHover()
{
    m_hoverActive = false;
    emit hoverPositionChanged(QPoint(), false);
}

void ImageView::updateHover(const QPoint& viewportPosition)
{
    m_lastHoverPosition = viewportPosition;
    m_hoverActive = true;

    if (m_source.isNull() || m_displaySize.isEmpty()
        || !viewport()->rect().contains(viewportPosition)) {
        emit hoverPositionChanged(QPoint(), false);
        return;
    }

    const QPoint displayPosition(horizontalScrollBar()->value() + viewportPosition.x(),
                                 verticalScrollBar()->value() + viewportPosition.y());
    const QPoint imagePosition = viewportPixel(displayPosition, m_displaySize, m_source.size());
    if (imagePosition.x() < 0) {
        emit hoverPositionChanged(QPoint(), false);
        return;
    }
    emit hoverPositionChanged(imagePosition, true);
}

void ImageView::refreshHover()
{
    if (m_hoverActive)
        updateHover(m_lastHoverPosition);
}

} // namespace fv

#include "HistogramWidget.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <vector>

namespace fv {
namespace {

QString formatCount(double value)
{
    if (!std::isfinite(value))
        return QStringLiteral("-");
    if (value >= 1.0e9)
        return QString::number(value / 1.0e9, 'g', 3) + QStringLiteral("G");
    if (value >= 1.0e6)
        return QString::number(value / 1.0e6, 'g', 3) + QStringLiteral("M");
    if (value >= 1.0e3)
        return QString::number(value / 1.0e3, 'g', 3) + QStringLiteral("k");
    if (value >= 100.0)
        return QString::number(qRound64(value));
    if (value >= 1.0)
        return QString::number(value, 'g', 3);
    return QString::number(value, 'g', 2);
}

QString formatTickLevel(double value, double fullScale)
{
    if (fullScale >= 255.0)
        value = std::round(value);
    return formatLevel(value, fullScale);
}

} // namespace

HistogramWidget::HistogramWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumHeight(180);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void HistogramWidget::setHistogram(const HistogramCounts& counts, double fullScale)
{
    m_counts = counts;
    m_fullScale = fullScale;
    m_hasImage = true;
    update();
}

void HistogramWidget::clearHistogram()
{
    m_hasImage = false;
    update();
}

void HistogramWidget::setLogScale(bool logScale)
{
    if (m_logScale == logScale)
        return;
    m_logScale = logScale;
    update();
}

void HistogramWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.fillRect(rect(), QColor(0x20, 0x24, 0x2b));

    QFont font = painter.font();
    font.setPointSizeF(8.0);
    painter.setFont(font);
    const QColor labelColor(0x9a, 0xa4, 0xb2);
    const QColor gridColor(0x2c, 0x33, 0x3d);

    if (!m_hasImage) {
        painter.setPen(labelColor);
        painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("No image"));
        return;
    }

    const double left = 64.0;
    const double top = 16.0;
    const double right = std::max(left + 40.0, width() - 16.0);
    const double bottom = std::max(top + 30.0, height() - 60.0);
    const double plotWidth = right - left;
    const double plotHeight = bottom - top;

    qint64 maximum = 1;
    for (int index = 0; index < kHistogramBins; ++index) {
        maximum = std::max(maximum, m_counts.r[index]);
        if (!m_counts.grayscale) {
            maximum = std::max(maximum, m_counts.g[index]);
            maximum = std::max(maximum, m_counts.b[index]);
        }
    }
    const double maximumCount = static_cast<double>(maximum);
    const double logMaximum = std::log10(std::max(1.0, maximumCount));
    const bool effectiveLog = m_logScale && logMaximum >= 1.0;
    const double divisor = std::max(1.0, effectiveLog ? logMaximum : maximumCount);

    // Horizontal grid lines and Y-axis ticks.  Log plots use powers of ten so
    // the labels read 1, 10, 100, 1k, ... instead of arbitrary values.
    std::vector<std::pair<double, double>> yTicks; // fraction of plot, value
    if (effectiveLog) {
        const int topPower = static_cast<int>(std::floor(logMaximum));
        for (int power = 0; power <= topPower; ++power)
            yTicks.emplace_back(static_cast<double>(power) / logMaximum,
                                std::pow(10.0, power));
        if (logMaximum - topPower > 0.08)
            yTicks.emplace_back(1.0, maximumCount);
    } else {
        for (int tick = 0; tick < 5; ++tick) {
            const double fraction = static_cast<double>(tick) / 4.0;
            yTicks.emplace_back(fraction, fraction * maximumCount);
        }
    }

    for (const auto& tick : yTicks) {
        const double fraction = tick.first;
        const double y = bottom - fraction * plotHeight;
        painter.setPen(gridColor);
        painter.drawLine(QPointF(left, y), QPointF(right, y));
        painter.setPen(QColor(0x59, 0x61, 0x6d));
        painter.drawLine(QPointF(left - 4.0, y), QPointF(left, y));
        painter.setPen(labelColor);
        painter.drawText(QRectF(18.0, y - 8.0, left - 26.0, 16.0),
                         Qt::AlignRight | Qt::AlignVCenter, formatCount(tick.second));
    }

    // Vertical grid lines and X-axis ticks.
    constexpr int tickCount = 5;
    for (int tick = 0; tick < tickCount; ++tick) {
        const double fraction = static_cast<double>(tick) / (tickCount - 1);
        const double x = left + fraction * plotWidth;
        painter.setPen(gridColor);
        painter.drawLine(QPointF(x, top), QPointF(x, bottom));
        painter.setPen(QColor(0x59, 0x61, 0x6d));
        painter.drawLine(QPointF(x, bottom), QPointF(x, bottom + 4.0));

        const double level = m_fullScale * fraction;
        painter.setPen(labelColor);
        if (tick == 0) {
            painter.drawText(QRectF(left, bottom + 5.0, 70.0, 16.0),
                             Qt::AlignLeft | Qt::AlignTop,
                             formatTickLevel(level, m_fullScale));
        } else if (tick == tickCount - 1) {
            painter.drawText(QRectF(right - 70.0, bottom + 5.0, 70.0, 16.0),
                             Qt::AlignRight | Qt::AlignTop,
                             formatTickLevel(level, m_fullScale));
        } else {
            painter.drawText(QRectF(x - 35.0, bottom + 5.0, 70.0, 16.0),
                             Qt::AlignHCenter | Qt::AlignTop,
                             formatTickLevel(level, m_fullScale));
        }
    }

    // Plot border.
    painter.setPen(QColor(0x59, 0x61, 0x6d));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(QRectF(left, top, plotWidth, plotHeight));

    const std::array<const std::array<qint64, kHistogramBins>*, 3> channels = {
        &m_counts.r, &m_counts.g, &m_counts.b};
    const std::array<QColor, 3> colors = {QColor(0xef, 0x62, 0x62), QColor(0x65, 0xc4, 0x66),
                                          QColor(0x5e, 0x9b, 0xea)};
    const std::array<QColor, 3> grayColors = {QColor(0xc8, 0xcc, 0xd4), QColor(0xc8, 0xcc, 0xd4),
                                              QColor(0xc8, 0xcc, 0xd4)};
    const std::size_t channelCount = m_counts.grayscale ? 1 : 3;

    for (std::size_t channel = 0; channel < channelCount; ++channel) {
        QPolygonF polyline;
        polyline.reserve(kHistogramBins);
        for (int index = 0; index < kHistogramBins; ++index) {
            const qint64 count = (*channels[channel])[index];
            const double value = effectiveLog
                ? std::log10(static_cast<double>(std::max<qint64>(1, count)))
                : static_cast<double>(count);
            const double x = left + (index + 0.5) * plotWidth / kHistogramBins;
            const double y = bottom - value / divisor * plotHeight;
            polyline.append(QPointF(x, y));
        }
        QPen pen(m_counts.grayscale ? grayColors[channel] : colors[channel]);
        pen.setWidth(1);
        painter.setPen(pen);
        painter.drawPolyline(polyline);
    }

    painter.setPen(labelColor);
    painter.drawText(QRectF(left, bottom + 24.0, plotWidth, 16.0),
                     Qt::AlignHCenter | Qt::AlignTop, QStringLiteral("level"));
    painter.save();
    painter.translate(9.0, (top + bottom) / 2.0);
    painter.rotate(-90.0);
    const QString countLabel = QStringLiteral("count");
    const QFontMetrics metrics(painter.font());
    painter.drawText(QPointF(-metrics.horizontalAdvance(countLabel) / 2.0, 0.0), countLabel);
    painter.restore();
}

} // namespace fv

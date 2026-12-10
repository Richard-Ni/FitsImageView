#pragma once

#include "ImageAlgorithms.h"

#include <QWidget>

namespace fv {

/// RGB histogram plot with a log/linear Y scale.
class HistogramWidget : public QWidget
{
    Q_OBJECT
public:
    explicit HistogramWidget(QWidget* parent = nullptr);

    void setHistogram(const HistogramCounts& counts, double fullScale);
    void clearHistogram();
    void setLogScale(bool logScale);
    bool logScale() const { return m_logScale; }

    QSize sizeHint() const override { return QSize(380, 300); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    HistogramCounts m_counts;
    double m_fullScale = kDisplayMax;
    bool m_hasImage = false;
    bool m_logScale = true;
};

} // namespace fv

#pragma once

#include "ImageAlgorithms.h"
#include "ImageTypes.h"

#include <QAbstractTableModel>
#include <QVector>

namespace fv {

class HistogramTableModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit HistogramTableModel(QObject* parent = nullptr);

    void setHistogram(const HistogramCounts& counts, double fullScale);
    void clearHistogram();

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

private:
    HistogramCounts m_counts;
    QVector<QPair<double, double>> m_ranges;
    double m_fullScale = kDisplayMax;
    bool m_hasData = false;
    bool m_grayscale = false;
};

class MetadataTableModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit MetadataTableModel(QObject* parent = nullptr);

    void setRows(const QVector<MetadataRow>& rows);
    void clearRows();

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

private:
    QVector<MetadataRow> m_rows;
};

} // namespace fv

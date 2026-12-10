#include "TableModels.h"

#include <QStringList>

namespace fv {

HistogramTableModel::HistogramTableModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void HistogramTableModel::setHistogram(const HistogramCounts& counts, double fullScale)
{
    beginResetModel();
    m_counts = counts;
    m_fullScale = fullScale;
    m_ranges = histogramBinRanges(fullScale);
    m_hasData = true;
    m_grayscale = counts.grayscale;
    endResetModel();
}

void HistogramTableModel::clearHistogram()
{
    beginResetModel();
    m_hasData = false;
    m_grayscale = false;
    m_counts = HistogramCounts();
    m_ranges.clear();
    endResetModel();
}

int HistogramTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_hasData ? kHistogramBins : 0;
}

int HistogramTableModel::columnCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return m_grayscale ? 3 : 5;
}

QVariant HistogramTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !m_hasData || index.row() < 0 || index.row() >= kHistogramBins)
        return QVariant();

    const int row = index.row();
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case 0:
            return row;
        case 1: {
            const auto range = m_ranges.value(row);
            return QStringLiteral("%1-%2").arg(formatLevel(range.first, m_fullScale),
                                               formatLevel(range.second, m_fullScale));
        }
        case 2:
            return QString::number(m_counts.r[row]);
        case 3:
            return QString::number(m_counts.g[row]);
        case 4:
            return QString::number(m_counts.b[row]);
        default:
            return QVariant();
        }
    }
    if (role == Qt::TextAlignmentRole) {
        if (index.column() <= 1)
            return static_cast<int>(Qt::AlignCenter);
        return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    }
    return QVariant();
}

QVariant HistogramTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QVariant();
    switch (section) {
    case 0:
        return QStringLiteral("Bin");
    case 1:
        return QStringLiteral("Range");
    case 2:
        return m_grayscale ? QStringLiteral("Gray") : QStringLiteral("R");
    case 3:
        return QStringLiteral("G");
    case 4:
        return QStringLiteral("B");
    default:
        return QVariant();
    }
}

MetadataTableModel::MetadataTableModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void MetadataTableModel::setRows(const QVector<MetadataRow>& rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void MetadataTableModel::clearRows()
{
    beginResetModel();
    m_rows.clear();
    endResetModel();
}

int MetadataTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_rows.size();
}

int MetadataTableModel::columnCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return 4;
}

QVariant MetadataTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return QVariant();
    if (role != Qt::DisplayRole && role != Qt::ToolTipRole)
        return QVariant();

    const MetadataRow& row = m_rows.at(index.row());
    switch (index.column()) {
    case 0:
        return row.group;
    case 1:
        return row.keyword;
    case 2:
        return row.value;
    case 3:
        return row.comment;
    default:
        return QVariant();
    }
}

QVariant MetadataTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QVariant();
    switch (section) {
    case 0:
        return QStringLiteral("Group");
    case 1:
        return QStringLiteral("Keyword");
    case 2:
        return QStringLiteral("Value");
    case 3:
        return QStringLiteral("Comment");
    default:
        return QVariant();
    }
}

} // namespace fv

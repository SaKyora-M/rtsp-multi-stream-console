#include "logmodel.h"

LogModel::LogModel(int capacity, QObject *parent)
    : QAbstractListModel(parent)
    , m_capacity(qMax(1, capacity))
{
}

int LogModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant LogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return {};
    const Entry &e = m_entries.at(index.row());
    switch (role) {
    case MessageRole: return e.message;
    case IsErrorRole:  return e.isError;
    }
    return {};
}

QHash<int, QByteArray> LogModel::roleNames() const
{
    return {
        {MessageRole, "message"},
        {IsErrorRole, "isError"},
    };
}

void LogModel::append(const QString &message, bool isError)
{
    const int row = m_entries.size();
    beginInsertRows(QModelIndex(), row, row);
    m_entries.append({message, isError});
    endInsertRows();

    // 超容量淘汰最旧行,保证内存有界
    while (m_entries.size() > m_capacity) {
        beginRemoveRows(QModelIndex(), 0, 0);
        m_entries.removeFirst();
        endRemoveRows();
    }
}

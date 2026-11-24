#ifndef LOGMODEL_H
#define LOGMODEL_H

#include <QAbstractListModel>

/*
 * 有界日志缓冲:固定容量,超限自动淘汰最旧行。
 * 长时间运行内存恒定——这是旧版本"跑一段时间崩溃"问题的根治方案。
 */
class LogModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        MessageRole = Qt::UserRole + 1,
        IsErrorRole,
    };

    explicit LogModel(int capacity = 300, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // 追加一行;isError=true 的行前端显示为红色
    Q_INVOKABLE void append(const QString &message, bool isError = false);

private:
    struct Entry {
        QString message;
        bool isError;
    };

    int m_capacity;
    QList<Entry> m_entries;
};

#endif // LOGMODEL_H

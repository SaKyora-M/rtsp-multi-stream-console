#ifndef STREAMMODEL_H
#define STREAMMODEL_H

#include <QAbstractListModel>
#include <QProcess>
#include <QStringList>
#include <QTimer>

/*
 * 一路推流 = 一个视频 + 一个 ffmpeg 进程,推到 rtsp://127.0.0.1:8554/<streamKey>
 * 状态机全部由 QProcess 信号异步驱动,没有同步等待,不阻塞 UI。
 */
class StreamItem : public QObject
{
    Q_OBJECT
public:
    enum State {
        Idle = 0,      // 未在推流
        Queued = 1,    // 已请求推流,等待 MediaMTX 服务就绪
        Starting = 2,  // ffmpeg 已拉起,等待推流确认(收到第一帧进度)
        Streaming = 3, // 已确认推出画面
        Stopping = 4,  // 正在停止
        Error = 5      // 上次推流出错
    };
    Q_ENUM(State)

    explicit StreamItem(const QString &videoPath, const QString &streamKey, QObject *parent = nullptr);

    QString videoPath() const;
    QString name() const;      // 文件名(含扩展名),仅用于显示
    QString streamKey() const; // RTSP 路径名
    State state() const;
    QString stateText() const;
    QString statsText() const; // "已推 hh:mm:ss" 之类的单行进度
    QString errorText() const;
    bool isActive() const;     // Queued/Starting/Streaming/Stopping
    bool canStart() const;     // Idle/Error

    void queue();                          // 请求推流(等待服务)
    void launch(const QString &ffmpegPath); // 服务就绪后拉起 ffmpeg
    void stop();                           // 停止(异步)
    void reset();                          // 服务启动失败时,把排队条目收回空闲
    void killNow();                        // 退出时强杀,不等待(快)
    void waitStopped(int msecs);           // 退出时统一回收,避免串行等待

signals:
    void stateChanged();
    void statsChanged();
    void errorChanged();
    void logLine(const QString &msg, bool isError);
    void processEnded(); // 进程以任何方式结束(含启动失败)

private:
    QString m_videoPath;
    QString m_name;
    QString m_key;
    QString m_stats;
    QString m_error;
    State m_state;
    QProcess *m_proc;
    QTimer *m_killTimer;      // terminate() 对无窗口的 console 进程无效,靠这个兜底强杀
    QStringList m_stderrTail; // ffmpeg 输出最后几行,出错时展示
    bool m_everStreamed;      // 收到过进度行 = 确认推流成功

    void setState(State s);
};

/*
 * 多路流的列表模型(QML ListView 的 model)。
 * 单行状态/进度变化走 dataChanged 精确刷新,不做全量刷新。
 */
class StreamModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        FilePathRole,
        StreamKeyRole,
        StateCodeRole,
        StateTextRole,
        StatsRole,
        ErrorRole,
        CanStartRole,
        IsActiveRole,
    };

    explicit StreamModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    StreamItem *itemAt(int row) const;
    int rowOf(StreamItem *item) const;
    StreamItem *appendItem(StreamItem *item); // item 归属 model,自动接管信号连接
    void removeRow(int row);
    const QList<StreamItem *> &items() const;

private:
    QList<StreamItem *> m_items;

    void emitRowChanged(StreamItem *item, const QList<int> &roles);
};

#endif // STREAMMODEL_H

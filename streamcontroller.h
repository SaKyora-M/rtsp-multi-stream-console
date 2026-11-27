#ifndef STREAMCONTROLLER_H
#define STREAMCONTROLLER_H

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QSet>
#include "streammodel.h"
#include "logmodel.h"

class QTcpSocket;

/*
 * 多路推流管理器:一个共享 MediaMTX 服务 + N 路 FFmpeg 子流。
 * 全部异步(信号驱动),没有同步等待;所有子进程在退出时被确保终结,不留孤儿。
 */
class StreamController : public QObject
{
    Q_OBJECT
    // 路径配置(持久化在 QSettings)
    Q_PROPERTY(QString mediamtxPath READ mediamtxPath WRITE setMediamtxPath NOTIFY mediamtxPathChanged)
    Q_PROPERTY(QString ffmpegPath READ ffmpegPath WRITE setFfmpegPath NOTIFY ffmpegPathChanged)
    // 聚合状态(有任何一路活跃 / 有任何一路可启动 / 汇总文字)
    Q_PROPERTY(bool isAnyRunning READ isAnyRunning NOTIFY stateSummaryChanged)
    Q_PROPERTY(bool canStartAny READ canStartAny NOTIFY stateSummaryChanged)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY stateSummaryChanged)
    // 局域网 IP 与当前选中的推流 IP
    Q_PROPERTY(QStringList localIps READ localIps NOTIFY localIpsChanged)
    Q_PROPERTY(QString selectedIp READ selectedIp WRITE setSelectedIp NOTIFY selectedIpChanged)
    // 暴露给 QML 的两个模型
    Q_PROPERTY(StreamModel *streamModel READ streamModel CONSTANT)
    Q_PROPERTY(LogModel *logModel READ logModel CONSTANT)

public:
    explicit StreamController(QObject *parent = nullptr);
    ~StreamController();

    QString mediamtxPath() const;
    void setMediamtxPath(const QString &path);
    QString ffmpegPath() const;
    void setFfmpegPath(const QString &path);

    bool isAnyRunning() const;
    bool canStartAny() const;
    QString summaryText() const;
    QStringList localIps() const;
    QString selectedIp() const;
    void setSelectedIp(const QString &ip);
    StreamModel *streamModel() const;
    LogModel *logModel() const;

    // QML 可调用接口
    Q_INVOKABLE void addVideos(const QVariantList &files); // 多选导入
    Q_INVOKABLE void removeStream(int row);
    Q_INVOKABLE void startStream(int row);
    Q_INVOKABLE void stopStream(int row);
    Q_INVOKABLE void startAll();
    Q_INVOKABLE void stopAll();
    Q_INVOKABLE QString rtspUrl(int row) const; // 基于当前 selectedIp
    Q_INVOKABLE int copyAllUrls();              // 复制所有推流中的地址,返回条数
    Q_INVOKABLE void copyToClipboard(const QString &text);
    Q_INVOKABLE void refreshLocalIps();
    // 把 FileDialog 给出的 file:// URL 转成本地路径(正确处理空格、中文、网络共享)
    Q_INVOKABLE QString toLocalPath(const QUrl &url) const;

signals:
    void mediamtxPathChanged();
    void ffmpegPathChanged();
    void stateSummaryChanged();
    void localIpsChanged();
    void selectedIpChanged();

private:
    QString m_mediamtxPath;
    QString m_ffmpegPath;
    QStringList m_localIps;
    QString m_selectedIp;
    StreamModel *m_model;
    LogModel *m_log;
    QProcess *m_serverProc;      // 共享的 MediaMTX
    QTimer *m_serverKillTimer;   // terminate 对 console 进程无效,兜底强杀
    QTcpSocket *m_probe;         // 8554 端口探测
    QStringList m_mediamtxTail;  // mediamtx 输出尾部,异常时展示
    bool m_serverReady = false;
    bool m_probing = false;
    bool m_stoppingServer = false;
    QSet<StreamItem *> m_pendingRemove; // 停止中等待移除的条目

    bool m_anyRunning = false;
    bool m_canStartAny = false;
    QString m_summaryText;

    void log(const QString &msg, bool isError = false);
    void ensureServerRunning();     // 需要服务时调用(启动/探测/复用已有端口)
    void startProbe(int timeoutMs);
    void launchPending();           // 服务就绪后,把所有排队条目拉起来
    void serverStartFailed(const QString &reason);
    bool stopServer();              // 返回是否真的终结了一个进程(复用外部服务时返回 false)
    void maybeStopServer();         // 没有任何活跃流时自动关服务
    void recomputeSummary();
    void connectItem(StreamItem *item);
    void removeItemRow(StreamItem *item);
    QString uniqueKey(const QString &fileName) const;
    void saveVideoList() const;
    void loadVideoList();
};

#endif // STREAMCONTROLLER_H

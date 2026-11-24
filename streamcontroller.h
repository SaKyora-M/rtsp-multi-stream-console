#ifndef STREAMCONTROLLER_H
#define STREAMCONTROLLER_H

#include <QObject>
#include <QProcess>
#include <QUrl>

class QTcpSocket;

class StreamController : public QObject
{
    Q_OBJECT
    // 将配置路径暴露给 QML，方便双向绑定
    Q_PROPERTY(QString mediamtxPath READ mediamtxPath WRITE setMediamtxPath NOTIFY mediamtxPathChanged)
    Q_PROPERTY(QString ffmpegPath READ ffmpegPath WRITE setFfmpegPath NOTIFY ffmpegPathChanged)
    Q_PROPERTY(QString videoPath READ videoPath WRITE setVideoPath NOTIFY videoPathChanged)
    Q_PROPERTY(bool isRunning READ isRunning NOTIFY isRunningChanged)

public:
    explicit StreamController(QObject *parent = nullptr);
    ~StreamController();

    QString mediamtxPath() const;
    void setMediamtxPath(const QString &path);

    QString ffmpegPath() const;
    void setFfmpegPath(const QString &path);

    QString videoPath() const;
    void setVideoPath(const QString &path);

    bool isRunning() const;

    // QML 可以直接调用的方法
    Q_INVOKABLE void startStream(const QString &videoPath);
    Q_INVOKABLE void stopAll();
    Q_INVOKABLE QStringList getLocalIps() const;
    // 把 FileDialog 给出的 file:// URL 转成本地路径（正确处理空格、中文、网络共享）
    Q_INVOKABLE QString toLocalPath(const QUrl &url) const;

signals:
    void mediamtxPathChanged();
    void ffmpegPathChanged();
    void videoPathChanged();
    void isRunningChanged();

    // 给 QML 发送状态和错误信息
    void statusMessage(const QString &msg);
    void errorOccurred(const QString &errMsg);
    // ffmpeg 进度行单独走这个信号：界面单行覆盖显示，不进日志，防止日志无限增长
    void progressMessage(const QString &msg);

private:
    QProcess *m_mediamtxProc;
    QProcess *m_ffmpegProc;
    QString m_mediamtxPath;
    QString m_ffmpegPath;
    QString m_videoPath;
    bool m_isRunning;
    bool m_stopping;            // stopAll() 执行期间为 true，用于抑制 finished 处理器里的误报
    bool m_waitingForPort;      // 正在探测 8554 端口
    QString m_pendingVideoPath; // 端口就绪后要推流的视频
    QStringList m_mediamtxTail; // mediamtx 输出的最后几行，退出异常时展示
    QTcpSocket *m_portProbe;    // 探测 RTSP 端口用，只连不断不收发数据

    void setRunning(bool running);
    void launchFfmpeg();
};

#endif // STREAMCONTROLLER_H

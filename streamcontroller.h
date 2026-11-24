#ifndef STREAMCONTROLLER_H
#define STREAMCONTROLLER_H

#include <QObject>
#include <QProcess>
#include <QUrl>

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

private:
    QProcess *m_mediamtxProc;
    QProcess *m_ffmpegProc;
    QString m_mediamtxPath;
    QString m_ffmpegPath;
    QString m_videoPath;
    bool m_isRunning;

    void setRunning(bool running);
};

#endif // STREAMCONTROLLER_H
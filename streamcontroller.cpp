#include "streamcontroller.h"
#include <QNetworkInterface>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include <QDebug>
#include <QCoreApplication>

StreamController::StreamController(QObject *parent)
    : QObject{parent}
    , m_mediamtxProc(new QProcess(this))
    , m_ffmpegProc(new QProcess(this))
    , m_isRunning(false)
{
    // 恢复上次使用过的路径（main.cpp 里已设置组织名/应用名）
    QSettings settings;
    m_mediamtxPath = settings.value("paths/mediamtx").toString();
    m_ffmpegPath = settings.value("paths/ffmpeg").toString();
    m_videoPath = settings.value("paths/video").toString();
    // 捕获 mediamtx 的报错
    connect(m_mediamtxProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error){
        if (error == QProcess::FailedToStart) {
            emit errorOccurred("MediaMTX 启动失败！请检查路径是否正确，或者是否有权限运行。");
            setRunning(false);
        }
    });

    // 捕获 ffmpeg 的报错
    connect(m_ffmpegProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error){
        if (error == QProcess::FailedToStart) {
            emit errorOccurred("FFmpeg 启动失败！请检查路径是否正确。");
            stopAll(); // 如果 ffmpeg 起不来，就把 mediamtx 也关了
        }
    });

    // 捕获 ffmpeg 的推流输出日志
    connect(m_ffmpegProc, &QProcess::readyReadStandardError, this, [this](){
        QString errOutput = QString::fromLocal8Bit(m_ffmpegProc->readAllStandardError());
        // 过滤输出，防止刷屏。只截取关键帧信息或错误信息
        if (errOutput.contains("frame=") || errOutput.contains("Error") || errOutput.contains("error")) {
            // 这里为了防止日志过长，只截取最后一行
            QStringList lines = errOutput.trimmed().split("\n");
            if (!lines.isEmpty()) {
                emit statusMessage(lines.last().trimmed());
            }
        }
    });
}

StreamController::~StreamController()
{
    // 确保程序退出时清理子进程
    stopAll();
}

QString StreamController::mediamtxPath() const { return m_mediamtxPath; }

void StreamController::setMediamtxPath(const QString &path)
{
    if (m_mediamtxPath != path) {
        m_mediamtxPath = path;
        QSettings().setValue("paths/mediamtx", m_mediamtxPath);
        emit mediamtxPathChanged();
    }
}

QString StreamController::ffmpegPath() const { return m_ffmpegPath; }

void StreamController::setFfmpegPath(const QString &path)
{
    if (m_ffmpegPath != path) {
        m_ffmpegPath = path;
        QSettings().setValue("paths/ffmpeg", m_ffmpegPath);
        emit ffmpegPathChanged();
    }
}

QString StreamController::videoPath() const { return m_videoPath; }

void StreamController::setVideoPath(const QString &path)
{
    if (m_videoPath != path) {
        m_videoPath = path;
        QSettings().setValue("paths/video", m_videoPath);
        emit videoPathChanged();
    }
}

bool StreamController::isRunning() const { return m_isRunning; }

void StreamController::setRunning(bool running)
{
    if (m_isRunning != running) {
        m_isRunning = running;
        emit isRunningChanged();
    }
}

void StreamController::startStream(const QString &videoPath)
{
    if (m_isRunning) return;

    setRunning(true);
    emit statusMessage("==================================");
    emit statusMessage("正在启动 MediaMTX...");

    // 1. 启动 MediaMTX
    QFileInfo mediamtxInfo(m_mediamtxPath);
    m_mediamtxProc->setWorkingDirectory(mediamtxInfo.absolutePath()); // 极其重要：设置工作目录，确保能读取同目录下的配置文件和依赖
    m_mediamtxProc->start(m_mediamtxPath);

    if (!m_mediamtxProc->waitForStarted(3000)) {
        emit errorOccurred("MediaMTX 启动超时，请检查路径。");
        setRunning(false);
        return;
    }

    emit statusMessage("MediaMTX 已启动。等待 1.5 秒以初始化 RTSP 服务...");

    // 2. 延迟 1.5 秒启动 FFmpeg（等待 mediamtx 监听端口就绪）
    QTimer::singleShot(1500, this, [this, videoPath]() {
        if (!m_isRunning) return; // 如果在这一秒内用户点了关闭，就不启动了

        emit statusMessage("正在启动 FFmpeg 推流...");

        QFileInfo ffmpegInfo(m_ffmpegPath);
        m_ffmpegProc->setWorkingDirectory(ffmpegInfo.absolutePath()); // 极其重要：让 ffmpeg 能找到同目录的 dll

        // 构建命令参数 (通过 QStringList 自动处理路径中的空格)
        QStringList args;
        args << "-re"
             << "-stream_loop" << "-1"
             << "-i" << videoPath
             << "-c" << "copy"
             << "-f" << "rtsp"
             << "rtsp://127.0.0.1:8554/mystream";

        m_ffmpegProc->start(m_ffmpegPath, args);

        if (m_ffmpegProc->waitForStarted(3000)) {

            emit statusMessage(QString("推流已启动！"));
            emit statusMessage(QString("推流已启动！准备获取本地地址..."));
            emit statusMessage("==================================");
        } else {
            emit errorOccurred("FFmpeg 启动失败。");
            stopAll();
        }
    });
}

void StreamController::stopAll()
{
    if (!m_isRunning) return;

    emit statusMessage("正在关闭进程...");

    // 先关 FFmpeg
    if (m_ffmpegProc->state() != QProcess::NotRunning) {
        m_ffmpegProc->terminate(); // 发送 WM_CLOSE 请求正常退出
        if (!m_ffmpegProc->waitForFinished(1000)) {
            m_ffmpegProc->kill(); // 1 秒内没退就强制杀进程
        }
    }

    // 再关 MediaMTX
    if (m_mediamtxProc->state() != QProcess::NotRunning) {
        m_mediamtxProc->terminate();
        if (!m_mediamtxProc->waitForFinished(1000)) {
            m_mediamtxProc->kill();
        }
    }

    setRunning(false);
    emit statusMessage("所有进程已关闭。");
}

QStringList StreamController::getLocalIps() const
{
    QStringList ipList;
    const QHostAddress localAddress = QHostAddress::LocalHost;
    for (const QHostAddress &address : QNetworkInterface::allAddresses()) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol && address != localAddress) {
            ipList.append(address.toString());
        }
    }
    // 如果没找到，保底给个本机地址
    if (ipList.isEmpty()) ipList.append("127.0.0.1");
    return ipList;
}

QString StreamController::toLocalPath(const QUrl &url) const
{
    // FileDialog 给的是 file:// URL；直接字符串替换会把空格变成 %20 导致路径失效
    const QString local = url.toLocalFile();
    return local.isEmpty() ? url.toString() : local;
}
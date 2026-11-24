#include "streamcontroller.h"
#include <QNetworkInterface>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include <QDebug>
#include <QCoreApplication>
#include <QTcpSocket>
#include <QRegularExpression>

StreamController::StreamController(QObject *parent)
    : QObject{parent}
    , m_mediamtxProc(new QProcess(this))
    , m_ffmpegProc(new QProcess(this))
    , m_isRunning(false)
    , m_stopping(false)
    , m_waitingForPort(false)
    , m_portProbe(new QTcpSocket(this))
{
    // 恢复上次使用过的路径（main.cpp 里已设置组织名/应用名）
    QSettings settings;
    m_mediamtxPath = settings.value("paths/mediamtx").toString();
    m_ffmpegPath = settings.value("paths/ffmpeg").toString();
    m_videoPath = settings.value("paths/video").toString();

    // MediaMTX 的输出必须持续读取并丢弃：
    // 否则 Windows 管道缓冲（几 KB）写满后，mediamtx 会阻塞在写日志上，表现为推流中途卡死
    connect(m_mediamtxProc, &QProcess::readyReadStandardOutput, this, [this](){
        m_mediamtxProc->readAllStandardOutput();
    });
    connect(m_mediamtxProc, &QProcess::readyReadStandardError, this, [this](){
        const QStringList lines = QString::fromLocal8Bit(m_mediamtxProc->readAllStandardError())
                                       .split(QRegularExpression("[\\r\\n]+"), Qt::SkipEmptyParts);
        m_mediamtxTail = lines.mid(qMax(0, lines.size() - 8)); // 留最后几行用于报错
    });

    // 捕获 mediamtx 的报错
    connect(m_mediamtxProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error){
        if (error == QProcess::FailedToStart) {
            emit errorOccurred("MediaMTX 启动失败！请检查路径是否正确，或者是否有权限运行。");
            setRunning(false);
        }
    });

    // MediaMTX 运行中退出（崩溃/被外部杀掉）：复位状态，展示它最后的输出以便定位
    connect(m_mediamtxProc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus){
        if (m_isRunning && !m_stopping) {
            QString tail = m_mediamtxTail.isEmpty() ? QString() : (" 最后输出: " + m_mediamtxTail.join(" | "));
            emit errorOccurred(QString("MediaMTX 意外退出(exit=%1)，推流已中断。%2").arg(exitCode).arg(tail));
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

    // FFmpeg 真正跑起来后才通知 QML（QML 依据这条消息弹出地址对话框）
    connect(m_ffmpegProc, &QProcess::started, this, [this](){
        emit statusMessage("推流已启动！");
        emit statusMessage("==================================");
    });

    // FFmpeg 运行中退出：复位状态，避免界面卡在“运行中”
    connect(m_ffmpegProc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus){
        if (m_isRunning && !m_stopping) {
            emit errorOccurred(QString("FFmpeg 意外退出(exit=%1)，推流已中断。").arg(exitCode));
            setRunning(false);
        }
    });

    // 捕获 ffmpeg 的推流输出。进度行(frame=...)走 progressMessage 单行覆盖，
    // 只有错误进日志——否则日志区无限增长，长时间运行后内存耗尽崩溃
    connect(m_ffmpegProc, &QProcess::readyReadStandardError, this, [this](){
        const QString chunk = QString::fromLocal8Bit(m_ffmpegProc->readAllStandardError());
        const QStringList lines = chunk.split(QRegularExpression("[\\r\\n]+"), Qt::SkipEmptyParts);
        static const QRegularExpression reTime("time=(\\d+:\\d+:\\d+)");
        for (const QString &raw : lines) {
            const QString line = raw.trimmed();
            if (line.contains("frame=")) {
                const QRegularExpressionMatch m = reTime.match(line);
                emit progressMessage(m.hasMatch() ? ("推流进行中，已推 " + m.captured(1))
                                                  : QStringLiteral("推流进行中..."));
            } else if (line.contains("Error", Qt::CaseInsensitive)) {
                emit statusMessage(line);
            }
        }
    });

    // 端口探测：连上 8554 说明 RTSP 服务就绪，立刻启动 ffmpeg
    connect(m_portProbe, &QTcpSocket::connected, this, [this](){
        if (!m_waitingForPort) return;
        m_waitingForPort = false;
        m_portProbe->abort(); // 只探测连通性，立即断开
        launchFfmpeg();
    });
    // 没连上(服务还没监听)：250ms 后重试，直到连通或超时
    connect(m_portProbe, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError){
        if (!m_waitingForPort) return;
        QTimer::singleShot(250, this, [this](){
            if (m_waitingForPort)
                m_portProbe->connectToHost(QHostAddress::LocalHost, 8554);
        });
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
    m_stopping = false;
    emit statusMessage("==================================");
    emit statusMessage("正在启动 MediaMTX...");

    // 1. 启动 MediaMTX
    QFileInfo mediamtxInfo(m_mediamtxPath);
    m_mediamtxProc->setWorkingDirectory(mediamtxInfo.absolutePath()); // 极其重要：设置工作目录，确保能读取同目录下的配置文件和依赖
    m_mediamtxTail.clear();
    m_mediamtxProc->start(m_mediamtxPath);

    if (!m_mediamtxProc->waitForStarted(3000)) {
        emit errorOccurred("MediaMTX 启动超时，请检查路径。");
        setRunning(false);
        return;
    }

    emit statusMessage("MediaMTX 已启动，正在探测 RTSP 端口(8554)...");

    // 2. 探测 8554 端口就绪后启动 FFmpeg（取代原来的固定 1.5 秒延时）
    m_pendingVideoPath = videoPath;
    m_waitingForPort = true;
    m_portProbe->abort();
    m_portProbe->connectToHost(QHostAddress::LocalHost, 8554);

    QTimer::singleShot(5000, this, [this](){
        if (m_waitingForPort && m_portProbe->state() != QAbstractSocket::ConnectedState) {
            emit errorOccurred("RTSP 端口 8554 在 5 秒内未就绪，推流取消。");
            m_waitingForPort = false;
            stopAll();
        }
    });
}

void StreamController::launchFfmpeg()
{
    emit statusMessage("端口就绪，正在启动 FFmpeg 推流...");

    QFileInfo ffmpegInfo(m_ffmpegPath);
    m_ffmpegProc->setWorkingDirectory(ffmpegInfo.absolutePath()); // 极其重要：让 ffmpeg 能找到同目录的 dll

    // 构建命令参数 (通过 QStringList 自动处理路径中的空格)
    QStringList args;
    args << "-re"
         << "-stream_loop" << "-1"
         << "-i" << m_pendingVideoPath
         << "-c" << "copy"
         << "-f" << "rtsp"
         << "rtsp://127.0.0.1:8554/mystream";

    m_ffmpegProc->start(m_ffmpegPath, args);
    // 启动结果由 started/errorOccurred/finished 信号异步上报，不再同步等待
}

void StreamController::stopAll()
{
    if (!m_isRunning) return;

    m_stopping = true;
    m_waitingForPort = false;
    m_portProbe->abort();
    emit statusMessage("正在关闭进程...");

    // 先关 FFmpeg
    if (m_ffmpegProc->state() != QProcess::NotRunning) {
        m_ffmpegProc->terminate(); // 发送 WM_CLOSE 请求正常退出
        if (!m_ffmpegProc->waitForFinished(1000)) {
            m_ffmpegProc->kill(); // 1 秒内没退就强制杀进程
            m_ffmpegProc->waitForFinished(500);
        }
    }

    // 再关 MediaMTX
    if (m_mediamtxProc->state() != QProcess::NotRunning) {
        m_mediamtxProc->terminate();
        if (!m_mediamtxProc->waitForFinished(1000)) {
            m_mediamtxProc->kill();
            m_mediamtxProc->waitForFinished(500);
        }
    }

    m_stopping = false;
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

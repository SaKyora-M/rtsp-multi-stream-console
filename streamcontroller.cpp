#include "streamcontroller.h"
#include <QNetworkInterface>
#include <QFileInfo>
#include <QSettings>
#include <QRegularExpression>
#include <QClipboard>
#include <QGuiApplication>
#include <QTcpSocket>
#include <QUdpSocket>

namespace {

// 系统"出网"会用哪张网卡上的地址。UDP connect 不会真发包,只是让内核选路;
// 这是判断"同事能不能连到"最可靠的判据——VirtualBox / Hyper-V 的主机网段没有默认路由。
QString outboundIp()
{
    QUdpSocket probe;
    probe.connectToHost(QHostAddress(QStringLiteral("8.8.8.8")), 53);
    const QHostAddress local = probe.localAddress();
    if (local.isNull() || local.isLoopback())
        return {};
    return local.toString();
}

} // namespace

StreamController::StreamController(QObject *parent)
    : QObject(parent)
    , m_model(new StreamModel(this))
    , m_log(new LogModel(300, this))
    , m_serverProc(new QProcess(this))
    , m_serverKillTimer(new QTimer(this))
    , m_probe(new QTcpSocket(this))
{
    // 恢复上次使用过的路径(main.cpp 里已设置组织名/应用名)
    QSettings settings;
    m_mediamtxPath = settings.value("paths/mediamtx").toString();
    m_ffmpegPath = settings.value("paths/ffmpeg").toString();

    refreshLocalIps();
    if (m_localIps.isEmpty())
        m_localIps << QStringLiteral("127.0.0.1");
    // 记住上次选的推流 IP(仍然存在的才用,否则退回第一个)
    const QString savedIp = settings.value("net/selectedIp").toString();
    m_selectedIp = m_localIps.contains(savedIp) ? savedIp : m_localIps.first();

    m_serverKillTimer->setSingleShot(true);
    connect(m_serverKillTimer, &QTimer::timeout, this, [this](){
        if (m_serverProc->state() != QProcess::NotRunning)
            m_serverProc->kill();
    });

    // MediaMTX 的输出必须持续读取,否则 Windows 管道缓冲写满后它会卡死在写日志上
    connect(m_serverProc, &QProcess::readyReadStandardOutput, this, [this](){
        m_serverProc->readAllStandardOutput();
    });
    connect(m_serverProc, &QProcess::readyReadStandardError, this, [this](){
        const QStringList lines = QString::fromLocal8Bit(m_serverProc->readAllStandardError())
                                      .split(QRegularExpression("[\\r\\n]+"), Qt::SkipEmptyParts);
        if (!lines.isEmpty()) {
            m_mediamtxTail.append(lines);
            if (m_mediamtxTail.size() > 8)
                m_mediamtxTail = m_mediamtxTail.mid(m_mediamtxTail.size() - 8);
        }
    });

    connect(m_serverProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error){
        if (error == QProcess::FailedToStart)
            serverStartFailed(QStringLiteral("MediaMTX 启动失败!请检查路径是否正确,或是否有权限运行。"));
    });

    connect(m_serverProc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus){
        m_serverKillTimer->stop();
        if (m_stoppingServer)
            return; // 主动停止,静默
        const QString tail = m_mediamtxTail.isEmpty() ? QString() : m_mediamtxTail.join(" | ");
        if (m_serverReady) {
            // 端口可能仍被占着(残留进程),各路流会随 ffmpeg 报错自行暴露
            m_serverReady = false;
            log(QString("MediaMTX 进程已退出(exit=%1)%2").arg(exitCode)
                    .arg(tail.isEmpty() ? QString() : (" 最后输出: " + tail)), true);
        } else if (m_probing) {
            // 启动即退出:多半是 8554 被残留进程占用或配置问题;探测仍在跑,由超时逻辑收尾
            log(QString("MediaMTX 启动即退出(exit=%1)%2").arg(exitCode)
                    .arg(tail.isEmpty() ? QString() : (" 最后输出: " + tail)), true);
        }
    });

    // 端口探测:连上 8554 = 服务就绪
    connect(m_probe, &QTcpSocket::connected, this, [this](){
        if (!m_probing)
            return;
        m_probing = false;
        m_probe->abort(); // 只探测连通性,立即断开
        if (!m_serverReady) {
            m_serverReady = true;
            if (m_serverProc->state() == QProcess::NotRunning)
                log(QStringLiteral("端口 8554 已有服务在监听(可能是残留的 mediamtx 进程),直接复用。"
                                   "如需彻底重置,请先结束该进程。"));
            else
                log(QStringLiteral("RTSP 服务已就绪(127.0.0.1:8554)。"));
        }
        launchPending();
    });
    // 没连上:250ms 后重试,直到连通或超时
    connect(m_probe, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError){
        if (!m_probing)
            return;
        QTimer::singleShot(250, this, [this](){
            if (m_probing)
                m_probe->connectToHost(QHostAddress::LocalHost, 8554);
        });
    });

    loadVideoList();
    recomputeSummary();
}

StreamController::~StreamController()
{
    // 退出时先全部强杀(不做串行等待),再统一回收一次:
    // 否则 N 路流就要卡 N 秒,表现和"关不掉/卡死"一样。
    for (StreamItem *it : m_model->items())
        it->killNow();
    for (StreamItem *it : m_model->items())
        it->waitStopped(300);

    if (m_serverProc->state() != QProcess::NotRunning) {
        m_stoppingServer = true;
        m_serverKillTimer->stop();
        m_serverProc->kill();
        m_serverProc->waitForFinished(600);
    }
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

bool StreamController::isAnyRunning() const { return m_anyRunning; }
bool StreamController::canStartAny() const { return m_canStartAny; }
QString StreamController::summaryText() const { return m_summaryText; }
QStringList StreamController::localIps() const { return m_localIps; }
QString StreamController::selectedIp() const { return m_selectedIp; }

void StreamController::setSelectedIp(const QString &ip)
{
    if (m_selectedIp != ip && !ip.isEmpty()) {
        m_selectedIp = ip;
        QSettings().setValue("net/selectedIp", m_selectedIp);
        emit selectedIpChanged();
    }
}

StreamModel *StreamController::streamModel() const { return m_model; }
LogModel *StreamController::logModel() const { return m_log; }

void StreamController::log(const QString &msg, bool isError)
{
    m_log->append(msg, isError);
}

// ---------------------------------------------------------------- 视频列表

void StreamController::addVideos(const QVariantList &files)
{
    int added = 0;
    for (const QVariant &v : files) {
        QUrl url = v.toUrl();
        QString path = url.isLocalFile() ? url.toLocalFile() : v.toString();
        if (path.isEmpty())
            continue;
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile()) {
            log("文件不存在,已跳过: " + path, true);
            continue;
        }
        StreamItem *it = new StreamItem(path, uniqueKey(info.fileName()));
        connectItem(it);
        m_model->appendItem(it);
        ++added;
    }
    if (added > 0) {
        log(QString("已导入 %1 个视频。").arg(added));
        saveVideoList();
        recomputeSummary();
    }
}

void StreamController::removeStream(int row)
{
    StreamItem *it = m_model->itemAt(row);
    if (!it || m_pendingRemove.contains(it))
        return;
    if (it->isActive()) {
        // 先停进程,结束后再真正移除
        connect(it, &StreamItem::processEnded, this, [this, it](){
            if (m_pendingRemove.remove(it))
                removeItemRow(it);
        }, Qt::SingleShotConnection);
        m_pendingRemove.insert(it);
        log(QString("[%1] 正在停止,进程结束后将移除。").arg(it->streamKey()));
        it->stop();
    } else {
        removeItemRow(it);
    }
}

void StreamController::removeItemRow(StreamItem *item)
{
    const int row = m_model->rowOf(item);
    if (row < 0)
        return;
    log(QString("已移除 [%1]。").arg(item->streamKey()));
    m_model->removeRow(row);
    saveVideoList();
    recomputeSummary();
}

void StreamController::connectItem(StreamItem *item)
{
    connect(item, &StreamItem::stateChanged, this, [this](){
        recomputeSummary();
        maybeStopServer();
    });
    connect(item, &StreamItem::logLine, this, [this](const QString &msg, bool isError){
        log(msg, isError);
    });
}

// 流名:文件名清理为 [A-Za-z0-9_-](URL 复制粘贴安全);全中文/全符号回退 stream<N>,重名加序号
QString StreamController::uniqueKey(const QString &fileName) const
{
    const QString base = QFileInfo(fileName).completeBaseName();
    QString key;
    bool hasAlnum = false;
    for (const QChar &c : base) {
        const ushort u = c.unicode();
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')) {
            key += c;
            hasAlnum = true;
        } else if (u == '-' || u == '_') {
            key += c;
        } else {
            key += '_';
        }
    }
    // 去掉首尾下划线:"我的视频abc" 变成 "abc" 而不是 "___abc"
    while (key.startsWith('_'))
        key.remove(0, 1);
    while (key.endsWith('_'))
        key.chop(1);

    // 全中文文件名会得到 "____" 这种路径,既难用也没法排查,统一退回 stream<N>
    if (key.size() < 2 || !hasAlnum)
        key = QStringLiteral("stream");

    QSet<QString> existing;
    for (StreamItem *it : m_model->items())
        existing.insert(it->streamKey());
    if (!existing.contains(key))
        return key;
    for (int i = 2;; ++i) {
        const QString candidate = key + QString("-%1").arg(i);
        if (!existing.contains(candidate))
            return candidate;
    }
}

void StreamController::saveVideoList() const
{
    QStringList paths;
    for (StreamItem *it : m_model->items())
        paths << it->videoPath();
    QSettings().setValue("videos/list", paths);
}

void StreamController::loadVideoList()
{
    const QStringList videos = QSettings().value("videos/list").toStringList();
    int loaded = 0;
    for (const QString &path : videos) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile()) {
            log("跳过不存在的视频: " + path, true);
            continue;
        }
        StreamItem *it = new StreamItem(path, uniqueKey(info.fileName()));
        connectItem(it);
        m_model->appendItem(it);
        ++loaded;
    }
    if (loaded > 0)
        log(QString("已恢复上次的 %1 个视频。").arg(loaded));
}

// ---------------------------------------------------------------- 启停控制

void StreamController::startStream(int row)
{
    StreamItem *it = m_model->itemAt(row);
    if (!it)
        return;
    if (m_mediamtxPath.isEmpty() || m_ffmpegPath.isEmpty()) {
        log(QStringLiteral("请先配置 mediamtx 与 ffmpeg 路径。"), true);
        return;
    }
    if (!it->canStart())
        return;
    it->queue();
    ensureServerRunning();
}

void StreamController::stopStream(int row)
{
    StreamItem *it = m_model->itemAt(row);
    if (it)
        it->stop();
}

void StreamController::startAll()
{
    if (m_mediamtxPath.isEmpty() || m_ffmpegPath.isEmpty()) {
        log(QStringLiteral("请先配置 mediamtx 与 ffmpeg 路径。"), true);
        return;
    }
    bool queued = false;
    for (StreamItem *it : m_model->items()) {
        if (it->canStart()) {
            it->queue();
            queued = true;
        }
    }
    if (queued)
        ensureServerRunning();
}

void StreamController::stopAll()
{
    for (StreamItem *it : m_model->items())
        it->stop();
    stopServer();
    log(QStringLiteral("已请求全部停止。"));
}

// ---------------------------------------------------------------- MediaMTX 服务

void StreamController::ensureServerRunning()
{
    if (m_serverReady) {
        launchPending();
        return;
    }
    if (m_probing)
        return; // 已在启动/探测中,就绪后自动补发

    if (m_mediamtxPath.isEmpty()) {
        serverStartFailed(QStringLiteral("未配置 mediamtx 路径。"));
        return;
    }

    // 旧进程可能还在退出过程中(terminate 对控制台程序无效,要等 1.5 秒才被强杀)。
    // 此时直接 start() 会被 Qt 静默拒绝,而探测又连得上即将死掉的服务,
    // 结果就是"点完全部停止马上点全部开始 -> 所有流报错"。这里先强杀干净再启动。
    if (m_serverProc->state() != QProcess::NotRunning) {
        m_stoppingServer = true; // 这是主动替换,finished 不需要报错
        m_serverKillTimer->stop();
        m_serverProc->kill();
        m_serverProc->waitForFinished(1500);
    }

    log("==================================");
    log("正在启动 MediaMTX...");
    m_stoppingServer = false;
    m_mediamtxTail.clear();
    QFileInfo info(m_mediamtxPath);
    m_serverProc->setWorkingDirectory(info.absolutePath()); // 确保能读同目录配置和依赖
    m_serverProc->start(m_mediamtxPath);

    // 同步启动失败(exe 不存在/无权限)已由 errorOccurred 处理并收尾,不必再探测;
    // 而"启动后立刻退出"(端口被占)不会走到这里,探测继续跑,由超时逻辑收尾。
    if (m_serverProc->state() == QProcess::NotRunning)
        return;

    startProbe(5000);
}

void StreamController::startProbe(int timeoutMs)
{
    m_probing = true;
    m_probe->abort();
    m_probe->connectToHost(QHostAddress::LocalHost, 8554);
    QTimer::singleShot(timeoutMs, this, [this](){
        if (m_probing && m_probe->state() != QAbstractSocket::ConnectedState) {
            m_probing = false;
            m_probe->abort();
            serverStartFailed(QStringLiteral("RTSP 端口 8554 在 5 秒内未就绪,推流取消。"));
        }
    });
}

void StreamController::launchPending()
{
    if (m_ffmpegPath.isEmpty()) {
        serverStartFailed(QStringLiteral("未配置 ffmpeg 路径。"));
        return;
    }
    for (StreamItem *it : m_model->items()) {
        if (it->state() == StreamItem::Queued)
            it->launch(m_ffmpegPath);
    }
}

void StreamController::serverStartFailed(const QString &reason)
{
    m_probing = false;
    m_probe->abort();
    log(reason, true);
    for (StreamItem *it : m_model->items())
        it->reset(); // 排队中的条目收回空闲(已拉起的 ffmpeg 会因服务不通自行报错)
    stopServer();
    recomputeSummary();
}

bool StreamController::stopServer()
{
    m_serverReady = false;
    m_probing = false;
    m_probe->abort();
    if (m_serverProc->state() == QProcess::NotRunning)
        return false;
    m_stoppingServer = true;
    log(QStringLiteral("正在停止 MediaMTX..."));
    m_serverProc->terminate();
    m_serverKillTimer->start(1500);
    return true;
}

void StreamController::maybeStopServer()
{
    if (m_stoppingServer)
        return; // 已在停止流程中
    if (!m_serverReady && m_serverProc->state() == QProcess::NotRunning)
        return;
    for (StreamItem *it : m_model->items()) {
        if (it->isActive())
            return;
    }
    // 复用的是外部(残留)服务时我们并没有关它,别打这句误导人的日志
    if (stopServer())
        log(QStringLiteral("所有流已停止,MediaMTX 服务已自动关闭。"));
}

void StreamController::recomputeSummary()
{
    int active = 0;
    int startable = 0;
    const QList<StreamItem *> items = m_model->items();
    for (StreamItem *it : items) {
        if (it->isActive())
            ++active;
        if (it->canStart())
            ++startable;
    }
    m_anyRunning = active > 0;
    m_canStartAny = startable > 0;
    m_summaryText = items.isEmpty()
                        ? QStringLiteral("尚未导入视频")
                        : QString("共 %1 个视频 · %2 路推流中").arg(items.size()).arg(active);
    emit stateSummaryChanged();
}

// ---------------------------------------------------------------- 地址与剪贴板

QString StreamController::rtspUrl(int row) const
{
    StreamItem *it = m_model->itemAt(row);
    if (!it)
        return {};
    const QString ip = m_selectedIp.isEmpty() ? QStringLiteral("127.0.0.1") : m_selectedIp;
    return QString("rtsp://%1:8554/%2").arg(ip, it->streamKey());
}

int StreamController::copyAllUrls()
{
    QStringList urls;
    const QList<StreamItem *> items = m_model->items();
    for (int i = 0; i < items.size(); ++i) {
        if (items.at(i)->state() == StreamItem::Streaming)
            urls << rtspUrl(i);
    }
    if (!urls.isEmpty())
        copyToClipboard(urls.join('\n'));
    return urls.size();
}

void StreamController::copyToClipboard(const QString &text)
{
    QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard);
}

void StreamController::refreshLocalIps()
{
    // 只保留 up && running 的网卡,排除回环和 169.254 链路本地地址。
    // 虚拟网卡(VMware/Hyper-V/WSL 等)不隐藏——万一同事就在 VPN/ZeroTier 网段,
    // 隐藏了反而用不了;只把它们排到后面,保证默认选中真实网卡。
    static const QStringList virtualHints {
        QStringLiteral("vmware"),   QStringLiteral("virtualbox"), QStringLiteral("vbox"),
        QStringLiteral("hyper-v"),  QStringLiteral("vethernet"),  QStringLiteral("virtual"),
        QStringLiteral("tap-"),     QStringLiteral("wintun"),     QStringLiteral("wsl"),
        QStringLiteral("docker"),   QStringLiteral("zerotier"),   QStringLiteral("tailscale"),
        QStringLiteral("bluetooth"),
    };

    QStringList realIps;
    QStringList virtualIps;
    const QList<QNetworkInterface> ifaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &iface : ifaces) {
        const QNetworkInterface::InterfaceFlags flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning))
            continue;
        if (flags & QNetworkInterface::IsLoopBack)
            continue;

        const QString desc = (iface.name() + QLatin1Char(' ') + iface.humanReadableName()).toLower();
        bool isVirtual = false;
        for (const QString &hint : virtualHints) {
            if (desc.contains(hint)) {
                isVirtual = true;
                break;
            }
        }

        const QList<QNetworkAddressEntry> entries = iface.addressEntries();
        for (const QNetworkAddressEntry &entry : entries) {
            const QHostAddress addr = entry.ip();
            if (addr.protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            if (addr.isLoopback() || addr.isLinkLocal())
                continue;
            const QString ip = addr.toString();
            if (realIps.contains(ip) || virtualIps.contains(ip))
                continue;
            if (isVirtual)
                virtualIps << ip;
            else
                realIps << ip;
        }
    }

    QStringList ips = realIps + virtualIps;

    // 把出网地址提到第一个:默认选中的就是同事能连上的那个,
    // 免得机器上装了 VirtualBox/Hyper-V 时默认落在一个不通的网段。
    const int preferredIndex = ips.indexOf(outboundIp());
    if (preferredIndex > 0)
        ips.move(preferredIndex, 0);

    if (ips.isEmpty())
        ips << QStringLiteral("127.0.0.1");

    if (m_localIps != ips) {
        m_localIps = ips;
        emit localIpsChanged();
    }
}

QString StreamController::toLocalPath(const QUrl &url) const
{
    // FileDialog 给的是 file:// URL;直接字符串替换会把空格变成 %20 导致路径失效
    const QString local = url.toLocalFile();
    return local.isEmpty() ? url.toString() : local;
}

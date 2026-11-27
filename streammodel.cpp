#include "streammodel.h"
#include <QFileInfo>
#include <QRegularExpression>

StreamItem::StreamItem(const QString &videoPath, const QString &streamKey, QObject *parent)
    : QObject(parent)
    , m_videoPath(videoPath)
    , m_name(QFileInfo(videoPath).fileName())
    , m_key(streamKey)
    , m_state(Idle)
    , m_proc(new QProcess(this))
    , m_killTimer(new QTimer(this))
    , m_everStreamed(false)
{
    m_killTimer->setSingleShot(true);
    connect(m_killTimer, &QTimer::timeout, this, [this](){
        if (m_proc->state() != QProcess::NotRunning)
            m_proc->kill();
    });

    // 注意:FailedToStart 时 QProcess 不会发 finished,所以要在这里补 processEnded
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error){
        if (error != QProcess::FailedToStart)
            return;
        m_error = QStringLiteral("FFmpeg 启动失败,请检查 ffmpeg 路径是否正确。");
        emit errorChanged();
        setState(Error);
        emit logLine(QStringLiteral("[%1] %2").arg(m_key, m_error), true);
        emit processEnded();
    });

    // ffmpeg 的进度都在 stderr;stdout 正常是空的,但仍然要读掉,
    // 否则哪天它写入较多内容,管道写满会让这一路假死(进程活着但不推流)。
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this](){
        m_proc->readAllStandardOutput();
    });

    // 解析 ffmpeg 输出:进度行(frame=)更新 statsText,不进日志;
    // 错误行进日志。全部行保留尾部几行用于出错时展示。
    connect(m_proc, &QProcess::readyReadStandardError, this, [this](){
        const QString chunk = QString::fromLocal8Bit(m_proc->readAllStandardError());
        const QStringList lines = chunk.split(QRegularExpression("[\\r\\n]+"), Qt::SkipEmptyParts);
        static const QRegularExpression reTime("time=(\\d+:\\d+:\\d+)");
        for (const QString &raw : lines) {
            const QString line = raw.trimmed();
            if (line.isEmpty())
                continue;
            m_stderrTail.append(line);
            if (m_stderrTail.size() > 6)
                m_stderrTail.removeFirst();

            if (line.contains("frame=")) {
                const QRegularExpressionMatch m = reTime.match(line);
                m_stats = m.hasMatch() ? ("已推 " + m.captured(1)) : QStringLiteral("推流中...");
                emit statsChanged();
                if (!m_everStreamed) {
                    m_everStreamed = true;
                    setState(Streaming);
                    emit logLine(QStringLiteral("[%1] 推流已确认,地址: rtsp://<IP>:8554/%1").arg(m_key), false);
                }
            } else if (line.contains("Error", Qt::CaseInsensitive)
                       || line.contains("failed", Qt::CaseInsensitive)) {
                emit logLine(QStringLiteral("[%1] %2").arg(m_key, line), true);
            }
        }
    });

    connect(m_proc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus){
        m_killTimer->stop();
        if (m_state == Stopping) {
            m_stats.clear();
            emit statsChanged();
            setState(Idle);
            emit logLine(QStringLiteral("[%1] 已停止。").arg(m_key), false);
        } else if (exitCode == 0) {
            m_stats.clear();
            emit statsChanged();
            setState(Idle);
            emit logLine(QStringLiteral("[%1] 已正常结束。").arg(m_key), false);
        } else {
            const QString tail = m_stderrTail.isEmpty() ? QString() : m_stderrTail.join(" | ");
            m_error = QString("FFmpeg 异常退出(exit=%1)%2").arg(exitCode)
                          .arg(tail.isEmpty() ? QString() : (" " + tail));
            emit errorChanged();
            setState(Error);
            emit logLine(QStringLiteral("[%1] %2").arg(m_key, m_error), true);
        }
        emit processEnded();
    });
}

QString StreamItem::videoPath() const { return m_videoPath; }
QString StreamItem::name() const { return m_name; }
QString StreamItem::streamKey() const { return m_key; }
StreamItem::State StreamItem::state() const { return m_state; }

QString StreamItem::stateText() const
{
    switch (m_state) {
    case Idle:      return QStringLiteral("空闲");
    case Queued:    return QStringLiteral("等待服务");
    case Starting:  return QStringLiteral("启动中");
    case Streaming: return QStringLiteral("推流中");
    case Stopping:  return QStringLiteral("停止中");
    case Error:     return QStringLiteral("错误");
    }
    return QStringLiteral("未知");
}

QString StreamItem::statsText() const { return m_stats; }
QString StreamItem::errorText() const { return m_error; }
bool StreamItem::isActive() const
{
    return m_state == Queued || m_state == Starting || m_state == Streaming || m_state == Stopping;
}
bool StreamItem::canStart() const { return m_state == Idle || m_state == Error; }

void StreamItem::setState(StreamItem::State s)
{
    if (m_state == s)
        return;
    m_state = s;
    emit stateChanged();
}

void StreamItem::queue()
{
    if (!canStart())
        return;
    m_stats.clear();
    m_error.clear();
    m_stderrTail.clear();
    m_everStreamed = false;
    emit statsChanged();
    emit errorChanged();
    setState(Queued);
}

void StreamItem::launch(const QString &ffmpegPath)
{
    if (m_state != Queued)
        return;

    QFileInfo info(ffmpegPath);
    m_proc->setWorkingDirectory(info.absolutePath()); // 让 ffmpeg 能找到同目录的 dll

    // -re 按原速读, -stream_loop -1 无限循环, -c copy 不转码
    const QStringList args {
        QStringLiteral("-re"),
        QStringLiteral("-stream_loop"), QStringLiteral("-1"),
        QStringLiteral("-i"), m_videoPath,
        QStringLiteral("-c"), QStringLiteral("copy"),
        QStringLiteral("-f"), QStringLiteral("rtsp"),
        QStringLiteral("rtsp://127.0.0.1:8554/") + m_key,
    };

    emit logLine(QStringLiteral("[%1] 正在启动 FFmpeg 推流...").arg(m_key), false);
    setState(Starting);
    m_proc->start(ffmpegPath, args); // 结果异步上报,不等待
}

void StreamItem::stop()
{
    if (m_state == Queued) {
        // 还没拉起进程,直接收回
        setState(Idle);
        emit processEnded();
        return;
    }
    if (m_state != Starting && m_state != Streaming)
        return;
    setState(Stopping);
    m_proc->terminate(); // console 进程收不到 WM_CLOSE,1.5 秒后由 m_killTimer 强杀
    m_killTimer->start(1500);
}

void StreamItem::reset()
{
    if (m_state == Queued)
        setState(Idle);
}

void StreamItem::killNow()
{
    if (m_proc->state() == QProcess::NotRunning)
        return;
    // 控制台程序(ffmpeg)收不到 WM_CLOSE,terminate() 等着也是白等,直接强杀
    m_killTimer->stop();
    m_proc->kill();
}

void StreamItem::waitStopped(int msecs)
{
    if (m_proc->state() != QProcess::NotRunning)
        m_proc->waitForFinished(msecs);
}

// ---------------------------------------------------------------- StreamModel

StreamModel::StreamModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int StreamModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_items.size();
}

QVariant StreamModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return {};
    StreamItem *it = m_items.at(index.row());
    switch (role) {
    case NameRole:      return it->name();
    case FilePathRole:  return it->videoPath();
    case StreamKeyRole: return it->streamKey();
    case StateCodeRole: return it->state();
    case StateTextRole: return it->stateText();
    case StatsRole:     return it->statsText();
    case ErrorRole:     return it->errorText();
    case CanStartRole:  return it->canStart();
    case IsActiveRole:  return it->isActive();
    }
    return {};
}

QHash<int, QByteArray> StreamModel::roleNames() const
{
    return {
        {NameRole,      "name"},
        {FilePathRole,  "filePath"},
        {StreamKeyRole, "streamKey"},
        {StateCodeRole, "stateCode"},
        {StateTextRole, "stateText"},
        {StatsRole,     "stats"},
        {ErrorRole,     "error"},
        {CanStartRole,  "canStart"},
        {IsActiveRole,  "isActive"},
    };
}

StreamItem *StreamModel::itemAt(int row) const
{
    return (row >= 0 && row < m_items.size()) ? m_items.at(row) : nullptr;
}

int StreamModel::rowOf(StreamItem *item) const
{
    return m_items.indexOf(item);
}

const QList<StreamItem *> &StreamModel::items() const
{
    return m_items;
}

StreamItem *StreamModel::appendItem(StreamItem *item)
{
    item->setParent(this);
    const int row = m_items.size();
    beginInsertRows(QModelIndex(), row, row);
    m_items.append(item);
    endInsertRows();

    connect(item, &StreamItem::stateChanged, this, [this, item](){
        emitRowChanged(item, { StateCodeRole, StateTextRole, CanStartRole, IsActiveRole, StatsRole, ErrorRole });
    });
    connect(item, &StreamItem::statsChanged, this, [this, item](){
        emitRowChanged(item, { StatsRole });
    });
    connect(item, &StreamItem::errorChanged, this, [this, item](){
        emitRowChanged(item, { ErrorRole });
    });
    return item;
}

void StreamModel::removeRow(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    StreamItem *it = m_items.at(row);
    beginRemoveRows(QModelIndex(), row, row);
    m_items.removeAt(row);
    endRemoveRows();
    it->deleteLater();
}

void StreamModel::emitRowChanged(StreamItem *item, const QList<int> &roles)
{
    const int row = m_items.indexOf(item);
    if (row < 0)
        return;
    const QModelIndex idx = createIndex(row, 0);
    emit dataChanged(idx, idx, roles);
}

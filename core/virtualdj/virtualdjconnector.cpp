#include <QtNetwork>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include "virtualdjconnector.h"

namespace photon {

namespace {
    // Must match the ConnectionPlugin (VirtualDJ side).
    constexpr quint16 kServerPort    = 6789;                     // TCP: plugin -> Photon data
    constexpr quint16 kDiscoveryPort = 6790;                     // UDP: discovery beacon
    const QByteArray  kDiscoveryPrefix = "VDJCONNECTOR_DISCOVER:";
    constexpr int     kDiscoveryIntervalMs = 2000;

    // live() carries the beat on from the last line for at most this long -
    // enough to ride out a late line, not so long it runs on after VirtualDJ
    // goes away.
    constexpr qint64  kMaxBeatExtrapolationMs = 1000;
    // The beat counts as stopped once it hasn't changed for this long.
    constexpr qint64  kBeatStoppedAfterMs = 150;
    // A gap this long between lines while playing gets logged - it shows as
    // the lights stalling.
    constexpr qint64  kTelemetryGapWarnMs = 250;
}

VirtualDJConnector::VirtualDJConnector() : QObject() {
    m_clock.start();
    initServer();

    connect(tcpServer, &QTcpServer::newConnection, this, &VirtualDJConnector::newConnection);

    // The plugin defaults to "auto": it listens on UDP kDiscoveryPort for our beacon
    // and connects back to us. Broadcast it periodically so the plugin (possibly on
    // another machine) can find this server without hard-coding an IP.
    discoverySocket = new QUdpSocket(this);
    discoveryTimer = new QTimer(this);
    connect(discoveryTimer, &QTimer::timeout, this, &VirtualDJConnector::broadcastDiscovery);
    discoveryTimer->start(kDiscoveryIntervalMs);
    broadcastDiscovery();   // send one immediately
}


void VirtualDJConnector::initServer()
{
    tcpServer = new QTcpServer(this);

    if (!tcpServer->listen(QHostAddress::Any, kServerPort)) {
        qWarning() << "VirtualDJConnector: unable to start server:" << tcpServer->errorString();
        return;
    }

    QString ipAddress;
    const QList<QHostAddress> ipAddressesList = QNetworkInterface::allAddresses();
    for (const QHostAddress &addr : ipAddressesList) {
        if (addr != QHostAddress::LocalHost && addr.toIPv4Address()) {
            ipAddress = addr.toString();
            break;
        }
    }
    if (ipAddress.isEmpty())
        ipAddress = QHostAddress(QHostAddress::LocalHost).toString();
    qWarning().noquote() << QString("VirtualDJConnector: listening on %1:%2")
                                .arg(ipAddress).arg(tcpServer->serverPort());
}

void VirtualDJConnector::broadcastDiscovery()
{
    if (!discoverySocket || !tcpServer || !tcpServer->isListening())
        return;

    const QByteArray msg = kDiscoveryPrefix + QByteArray::number(tcpServer->serverPort());

    // Global broadcast plus each interface's subnet broadcast. The per-interface sends
    // make the plugin see the correct source IP for the network it's reachable on.
    discoverySocket->writeDatagram(msg, QHostAddress::Broadcast, kDiscoveryPort);
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        if (!iface.flags().testFlag(QNetworkInterface::IsUp)) continue;
        if (iface.flags().testFlag(QNetworkInterface::IsLoopBack)) continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;
            const QHostAddress bc = entry.broadcast();
            if (!bc.isNull())
                discoverySocket->writeDatagram(msg, bc, kDiscoveryPort);
        }
    }
}

void VirtualDJConnector::newConnection()
{
    QTcpSocket *incoming = tcpServer->nextPendingConnection();
    if (!incoming)
        return;

    // The plugin reconnects on error, so drop any previous connection cleanly.
    if (socket) {
        socket->disconnect(this);
        socket->deleteLater();
    }
    socket = incoming;
    m_buffer.clear();

    connect(socket, &QTcpSocket::readyRead, this, &VirtualDJConnector::readReady);
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    connect(socket, &QTcpSocket::disconnected, this, [this]() { socket = nullptr; });
}

void VirtualDJConnector::readReady()
{
    if (!socket)
        return;

    // The plugin streams one JSON object per line at ~60ms; a single read can hold
    // zero, one, or several lines (and a trailing partial). Frame on newlines.
    m_buffer.append(socket->readAll());

    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        if (!line.isEmpty())
            processLine(line);
    }
}

void VirtualDJConnector::processLine(const QByteArray &line)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return;

    const QJsonObject obj = doc.object();

    if (obj.contains("time"))
        time = obj.value("time").toDouble();
    if (obj.contains("progress"))
        progress = obj.value("progress").toDouble();
    if (obj.contains("bpm"))
        bpm = obj.value("bpm").toDouble();
    if (obj.contains("beatIntensity"))
        beatIntensity = obj.value("beatIntensity").toDouble();
    if (obj.contains("nextbeat"))
        timeOfNextBeat = obj.value("nextbeat").toDouble();
    if (obj.contains("firstbeat"))
        firstBeat = obj.value("firstbeat").toDouble();
    if (obj.contains("songlength"))
        songLength = obj.value("songlength").toDouble();
    if (obj.contains("sample1Pos"))
        sample1Pos = obj.value("sample1Pos").toDouble();
    if (obj.contains("level"))
        level = obj.value("level").toDouble();
    if (obj.contains("stemVocal"))
        stemVocal = obj.value("stemVocal").toDouble();
    if (obj.contains("stemInstru"))
        stemInstru = obj.value("stemInstru").toDouble();
    if (obj.contains("stemBass"))
        stemBass = obj.value("stemBass").toDouble();
    if (obj.contains("stemKick"))
        stemKick = obj.value("stemKick").toDouble();
    if (obj.contains("stemHiHat"))
        stemHiHat = obj.value("stemHiHat").toDouble();

    if (obj.contains("path")) {
        const QString p = obj.value("path").toString();
        if (p != path) {
            path = p;
            qWarning() << "VirtualDJConnector: track changed:" << p;
        }
    }
    if (obj.contains("title"))
        title = obj.value("title").toString();
    if (obj.contains("artist"))
        artist = obj.value("artist").toString();
    if (obj.contains("sample1"))
        sample1 = obj.value("sample1").toString();
    if (obj.contains("activedeck"))
        activeDeck = obj.value("activedeck").toString();

    if (obj.contains("beatPos")) {
        const double beatProgressOrig = obj.value("beatPos").toDouble();
        beatProgress = beatProgressOrig;
        beatNumber = int(std::floor(beatProgress));
        beatProgress -= beatNumber;

        beatAmount = std::abs((beatProgress - 0.5) * 2.0);
    }

    {
        QMutexLocker lock(&m_liveMutex);
        const qint64 now = m_clock.elapsed();
        if (m_beatMoving && m_lineMs >= 0 && now - m_lineMs > kTelemetryGapWarnMs
            && (m_lastGapWarnMs < 0 || now - m_lastGapWarnMs > 5000)) {
            m_lastGapWarnMs = now;
            qWarning() << "VirtualDJConnector: no telemetry for" << (now - m_lineMs)
                       << "ms - the network, VirtualDJ, or Photon's main thread stalled";
        }
        m_lineMs = now;

        if (obj.contains("beatPos")) {
            const double position = obj.value("beatPos").toDouble();
            if (position != m_live.beatPosition)
                m_beatMovedMs = now;
            m_live.beatPosition = position;
        }
        m_beatMoving = m_beatMovedMs >= 0 && now - m_beatMovedMs <= kBeatStoppedAfterMs;
        m_live.bpm = bpm;
        m_live.beatIntensity = beatIntensity;
        m_live.path = path;
        m_live.title = title;
        m_live.artist = artist;
    }

    if (obj.contains("queue")) {
        queue.clear();
        const QJsonArray arr = obj.value("queue").toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject e = v.toObject();
            QueueEntry entry;
            entry.title = e.value("title").toString();
            entry.artist = e.value("artist").toString();
            entry.bpm = e.value("bpm").toDouble();
            queue.append(entry);
        }
    }

    emit dataUpdated();
}

VirtualDJConnector::Live VirtualDJConnector::live() const
{
    QMutexLocker lock(&m_liveMutex);
    Live result = m_live;
    if (m_beatMoving && m_live.bpm > 0.0 && m_lineMs >= 0) {
        const qint64 since = std::min(m_clock.elapsed() - m_lineMs, kMaxBeatExtrapolationMs);
        result.beatPosition += since * m_live.bpm / 60000.0;
    }

    // Hold rather than step back a little: the estimate can run slightly
    // ahead of the next line, and stepping back over a beat boundary would
    // switch a look back and forth. Big jumps (a seek, a new track) go through.
    const double back = m_lastBeatOut - result.beatPosition;
    if (back > 0.0 && back < 0.5)
        result.beatPosition = m_lastBeatOut;
    m_lastBeatOut = result.beatPosition;
    return result;
}

void VirtualDJConnector::sendCommand(const QJsonObject &t_command)
{
    if (!socket)
        return;
    socket->write(QJsonDocument(t_command).toJson(QJsonDocument::Compact) + "\n");
}

void VirtualDJConnector::sendPlay()
{
    sendCommand(QJsonObject{{"cmd", "play"}});
}

void VirtualDJConnector::sendPause()
{
    sendCommand(QJsonObject{{"cmd", "pause"}});
}

void VirtualDJConnector::sendRestart()
{
    sendCommand(QJsonObject{{"cmd", "restart"}});
}

void VirtualDJConnector::sendSeek(double t_seconds)
{
    sendCommand(QJsonObject{{"cmd", "seek"}, {"time", t_seconds}});
}

void VirtualDJConnector::sendCaptureStart()
{
    sendCommand(QJsonObject{{"cmd", "capture_start"}});
}

void VirtualDJConnector::sendCaptureStop()
{
    sendCommand(QJsonObject{{"cmd", "capture_stop"}});
}

} // namespace photon

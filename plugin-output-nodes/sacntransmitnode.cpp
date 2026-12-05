#include <QNetworkInterface>
#include <QNetworkAddressEntry>
#include <QAbstractSocket>
#include <QHostAddress>
#include <QMap>
#include <algorithm>
#include "sacntransmitnode.h"
#include "graph/parameter/dmxmatrixparameter.h"
#include "model/parameter/stringoptionparameter.h"
#include "model/parameter/stringparameter.h"
#include "streamingacn.h"
#include "sacnsender.h"

namespace {

// Up, non-loopback, IPv4-capable NICs - the same criteria the network-select
// dropdown filters to, so a fallback pick is always something the user could
// have chosen manually.
QVector<QNetworkInterface> usableNetworkInterfaces()
{
    QVector<QNetworkInterface> result;
    for(const auto &ni : QNetworkInterface::allInterfaces())
    {
        if(!ni.flags().testFlag(QNetworkInterface::IsUp)) continue;
        if(ni.flags().testFlag(QNetworkInterface::IsLoopBack)) continue;
        bool hasV4 = false;
        for(const auto &entry : ni.addressEntries())
            if(entry.ip().protocol() == QAbstractSocket::IPv4Protocol) { hasV4 = true; break; }
        if(!hasV4) continue;
        result.append(ni);
    }
    return result;
}

// How many evaluate() ticks to keep retrying the saved interface name before
// concluding it's really gone and falling back - a project opened right at
// launch can tick a few times before the OS has finished enumerating NICs.
constexpr int kMaxInitAttempts = 5;

} // namespace

namespace photon {


const QByteArray SACNTransmitNode::InputDMX = "dmx";
const QByteArray SACNTransmitNode::Network = "network";
const QByteArray SACNTransmitNode::Destination = "destination";
const QByteArray SACNTransmitNode::Universes = "universes";

class SACNTransmitNode::Impl
{
public:
    void initialize();
    void teardown();
    // Starts and stops senders to match the universes to send.
    void syncSenders(const QVector<int> &universes);
    // The universes to send this frame: those selected (all when nothing
    // is) that the frame carries.
    QVector<int> universesToSend(int frameUniverses);
    void startSender(const sACNManager::tSender &sender, int universe);

    DMXMatrixParameter *dmxParam;
    keira::StringOptionParameter *networkParam;
    keira::StringParameter *destinationParam;
    keira::StringParameter *universesParam;
    // By universe number, all sending as the one source.
    QMap<int, sACNManager::tSender> senders;
    // The universes selection last parsed, and what it parsed to.
    QString parsedUniversesText;
    QVector<int> selectedUniverses;
    bool selectionOk = true;
    CID cid = CID::CreateCid();
    QNetworkInterface iface;
    QHostAddress destination;   // null: multicast
    bool isInitialized = false;
    QString initializedInterfaceName;
    QString initializedDestination;
    int failedAttempts = 0;
};

void SACNTransmitNode::Impl::initialize()
{
    // Resolve the interface by NAME against the CURRENT system state. Selecting by
    // index into allInterfaces() was unstable: plugging in the USB-NIC or WiFi
    // connecting reorders/resizes the list, so the stored index pointed at a different
    // adapter (e.g. WiFi) than the label showed, and sACN went out the wrong link.
    const QString ifaceName = networkParam->value().toString();
    iface = QNetworkInterface::interfaceFromName(ifaceName);

    if(!iface.isValid())
    {
        ++failedAttempts;

        if(failedAttempts <= kMaxInitAttempts)
        {
            qWarning() << "sACN Transmit: network interface not found:" << ifaceName
                       << "- leaving uninitialized (will retry).";
            return;   // stay uninitialized so a later evaluate retries once the NIC exists
        }

        // The saved interface (e.g. from a project made on another machine, or
        // a USB adapter that's since been unplugged) isn't coming back - fall
        // back to whatever's actually available instead of retrying forever.
        const QVector<QNetworkInterface> fallbacks = usableNetworkInterfaces();
        if(fallbacks.isEmpty())
        {
            if(failedAttempts == kMaxInitAttempts + 1)
                qWarning() << "sACN Transmit: network interface not found:" << ifaceName
                           << "and no other network interface is available - will keep retrying.";
            return;
        }

        iface = fallbacks.first();
        qWarning() << "sACN Transmit: network interface" << ifaceName << "not found after"
                   << kMaxInitAttempts << "attempts - defaulting to" << iface.humanReadableName();
        networkParam->setValue(iface.name());
    }

    failedAttempts = 0;

    // Unicast to the controller's address when one's given (it skips the
    // switch's multicast handling, and Wi-Fi's), else multicast.
    initializedDestination = destinationParam->value().toString().trimmed();
    destination = QHostAddress(initializedDestination);
    if(!initializedDestination.isEmpty() && destination.isNull())
        qWarning() << "sACN Transmit: destination" << initializedDestination
                   << "isn't an IP address - multicasting instead.";

    initializedInterfaceName = networkParam->value().toString();
    isInitialized = true;
}

void SACNTransmitNode::Impl::startSender(const sACNManager::tSender &sender, int universe)
{
    qDebug() << "Create universe" << universe << "on interface" << iface.humanReadableName()
             << (destination.isNull() ? QString("(multicast)") : destination.toString());
    sender->setSlotCount(512);
    sender->setName("Photon" + QString::number(universe));
    sender->setUniverse(universe);
    sender->setNetworkInterface(iface);
    sender->setUnicastAddress(destination);
    sender->startSending();
}

QVector<int> SACNTransmitNode::Impl::universesToSend(int frameUniverses)
{
    const QString text = universesParam->value().toString().trimmed();
    if(text != parsedUniversesText)
    {
        parsedUniversesText = text;
        selectedUniverses = DMXMatrix::parseUniverses(text, &selectionOk);
        // A half-typed selection sends nothing rather than every universe.
        if(!selectionOk)
            qWarning() << "sACN Transmit: can't read universes" << text
                       << "- expected e.g. \"1-4, 11-22\". Sending nothing.";
    }
    if(!selectionOk)
        return {};

    QVector<int> universes;
    if(text.isEmpty())
    {
        for(int u = 1; u <= frameUniverses; ++u)
            universes.append(u);
    }
    else
    {
        for(int u : selectedUniverses)
            if(u <= frameUniverses)
                universes.append(u);
    }
    return universes;
}

void SACNTransmitNode::Impl::syncSenders(const QVector<int> &universes)
{
    for(auto it = senders.begin(); it != senders.end();)
    {
        if(universes.contains(it.key()))
        {
            ++it;
            continue;
        }
        it.value()->stopSending();
        it = senders.erase(it);
    }
    for(int universe : universes)
    {
        if(senders.contains(universe))
            continue;
        auto sender = sACNManager::getInstance()->getSender(quint16(universe), cid);
        startSender(sender, universe);
        senders.insert(universe, sender);
    }
}

void SACNTransmitNode::Impl::teardown()
{
    isInitialized = false;
    failedAttempts = 0;
    for(auto it = senders.begin(); it!= senders.end(); ++it)
        (*it)->stopSending();
    senders.clear();
}

keira::NodeInformation SACNTransmitNode::info()
{
    keira::NodeInformation toReturn([](){return new SACNTransmitNode;});
    toReturn.name = "sACN Transmit";
    toReturn.nodeId = "photon.bus.sacn-transmit-node";
    toReturn.graphs = QByteArrayList{"bus"};

    return toReturn;
}


SACNTransmitNode::SACNTransmitNode() : keira::Node("photon.bus.sacn-transmit-node"),m_impl(new Impl)
{
    setName("sACN Transmit");
}

SACNTransmitNode::~SACNTransmitNode()
{
    m_impl->teardown();
    delete m_impl;
}

void SACNTransmitNode::createParameters()
{
    m_impl->dmxParam = new DMXMatrixParameter(InputDMX,"DMX Data", DMXMatrix());
    addParameter(m_impl->dmxParam);

    // Network adapter selection. Stored value is the interface's stable name() (not an
    // index); the dropdown is rebuilt live from the current adapters, showing the
    // friendly humanReadableName. Only up, non-loopback, IPv4-capable NICs are listed.
    m_impl->networkParam = new keira::StringOptionParameter(Network,"Network", {}, 0);
    m_impl->networkParam->setOptionLambda([](){
        QVector<std::pair<QString,QString>> opts;
        for(const auto &ni : usableNetworkInterfaces())
            opts.append(std::pair<QString,QString>(ni.humanReadableName(), ni.name()));
        return opts;
    });
    addParameter(m_impl->networkParam);

    // A controller's IP address to unicast every universe to; empty multicasts.
    m_impl->destinationParam = new keira::StringParameter(Destination, "Destination IP", QString());
    addParameter(m_impl->destinationParam);

    // Which universes this node sends, e.g. "1-4, 11-22"; empty sends every
    // universe the project uses. Lets two nodes split the universes between
    // two controllers.
    m_impl->universesParam = new keira::StringParameter(Universes, "Universes", QString());
    addParameter(m_impl->universesParam);
}

void SACNTransmitNode::evaluate(keira::EvaluationContext *) const
{
    // Self-managing: initializes automatically (retrying each tick until the
    // NIC is up) and re-initializes if the user picks a different interface
    // or destination, rather than requiring a manual "Initialize" toggle.
    if(m_impl->isInitialized
            && (m_impl->networkParam->value().toString() != m_impl->initializedInterfaceName
                || m_impl->destinationParam->value().toString().trimmed() != m_impl->initializedDestination))
        m_impl->teardown();

    if(!m_impl->isInitialized)
        m_impl->initialize();

    if(!m_impl->isInitialized)
        return;

    const DMXMatrix &matrix = m_impl->dmxParam->value().value<DMXMatrix>();

    // One sender per universe sent. The bus sizes the frame to the highest
    // universe the project uses.
    const int frameUniverses = std::min(int(matrix.channels.size()), int(DMXMatrix::MaxUniverses));
    m_impl->syncSenders(m_impl->universesToSend(frameUniverses));

    for(auto it = m_impl->senders.cbegin(); it != m_impl->senders.cend(); ++it)
    {
        it.value()->setLevel(matrix.channels[it.key() - 1].data(), 512, 0);
        // Send every frame, changed or not: otherwise a universe that holds
        // still is only re-sent every 850ms, so one lost packet leaves part
        // of a strip on the old look until the next change.
        it.value()->resend();
    }
}

} // namespace photon

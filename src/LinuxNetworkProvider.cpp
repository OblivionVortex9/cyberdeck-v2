#include "LinuxNetworkProvider.h"
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <ifaddrs.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <QMap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTimer>
#include <QSet>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <limits>
#include <memory>
#include <cerrno>

LinuxNetworkProvider::LinuxNetworkProvider(NetworkConfig config, QObject *parent, InventoryReader inventory, ProbeReader probe)
    : QObject(parent), m_config(std::move(config)), m_inventoryReader(std::move(inventory)),
      m_probeReader(std::move(probe)), m_tracker(m_config.recoveryMs) {}
LinuxNetworkProvider::~LinuxNetworkProvider() { stop(); }

NetworkInventory LinuxNetworkProvider::discover(const QString &routePath)
{
    NetworkInventory inventory;
    QFile routes(routePath);
    LinuxNetwork::Route route;
    if (routes.open(QIODevice::ReadOnly)) {
        const auto data = routes.read(65537);
        if (data.size() <= 65536) route = LinuxNetwork::defaultRoute(data);
        else inventory.error = QStringLiteral("Route inventory exceeds supported size");
    } else inventory.error = QStringLiteral("IPv4 route inventory unavailable");
    if (route.interfaceName.isEmpty()) {
        QFile ipv6(QFileInfo(routePath).dir().filePath(QStringLiteral("ipv6_route")));
        if (ipv6.open(QIODevice::ReadOnly)) { const auto data = ipv6.read(65537); if (data.size() <= 65536) route = LinuxNetwork::defaultIpv6Route(data); }
    }
    inventory.gateway = route.gateway;
    if (!route.interfaceName.isEmpty()) inventory.error.clear();
    ifaddrs *entries = nullptr;
    if (::getifaddrs(&entries) != 0) {
        inventory.error = QStringLiteral("Interface inventory unavailable (system permission or capability)");
        return inventory;
    }
    QMap<QString, NetworkInterfaceReading> found;
    for (auto *entry = entries; entry; entry = entry->ifa_next) {
        if (!entry->ifa_name || (entry->ifa_flags & IFF_LOOPBACK)) continue;
        const QString name = QString::fromLocal8Bit(entry->ifa_name);
        if (name == route.interfaceName) {
            inventory.defaultIndex = static_cast<int>(::if_nametoindex(entry->ifa_name));
            inventory.defaultLinkUp = (entry->ifa_flags & IFF_UP) && (entry->ifa_flags & IFF_RUNNING);
        }
        if (!found.contains(name) && found.size() >= 64) continue;
        auto &reading = found[name];
        reading.index = static_cast<int>(::if_nametoindex(entry->ifa_name));
        reading.itemKey = QString::number(reading.index) + ":" + name;
        reading.displayName = name;
        reading.up = (entry->ifa_flags & IFF_UP) && (entry->ifa_flags & IFF_RUNNING);
        reading.detail = name + QStringLiteral(" · Network interface");
        if (name == route.interfaceName) {
            inventory.defaultIndex = reading.index; inventory.defaultLinkUp = reading.up;
            reading.detail += QStringLiteral(" · Default route");
        }
        if (!entry->ifa_addr) continue;
        const int family = entry->ifa_addr->sa_family;
        char buffer[INET6_ADDRSTRLEN]{};
        const void *address = family == AF_INET ? static_cast<const void *>(&reinterpret_cast<sockaddr_in *>(entry->ifa_addr)->sin_addr)
            : family == AF_INET6 ? static_cast<const void *>(&reinterpret_cast<sockaddr_in6 *>(entry->ifa_addr)->sin6_addr) : nullptr;
        if (address && ::inet_ntop(family, address, buffer, sizeof buffer)) {
            const QString value = QString::fromLatin1(buffer);
            auto addresses = reading.addresses.isEmpty() ? QStringList() : reading.addresses.split(QStringLiteral(" · "));
            if (addresses.size() < 16 && !addresses.contains(value)) addresses.append(value);
            reading.addresses = addresses.join(QStringLiteral(" · "));
        }
    }
    ::freeifaddrs(entries);
    for (auto &reading : found) {
        if (reading.addresses.isEmpty()) reading.addresses = QStringLiteral("No address");
        inventory.interfaces.append(reading);
    }
    std::sort(inventory.interfaces.begin(), inventory.interfaces.end(), [](const auto &a, const auto &b) { return a.itemKey < b.itemKey; });
    return inventory;
}

void LinuxNetworkProvider::start()
{
    if (m_running) return;
    m_running = true;
    if (m_config.loadUserSettings) {
        const QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("DesktopMonitor"), QStringLiteral("DesktopMonitorV2"));
        m_config.internetEnabled = settings.value(QStringLiteral("network/internetEnabled"), m_config.internetEnabled).toBool();
        m_config.internetTarget = settings.value(QStringLiteral("network/internetTarget"), m_config.internetTarget).toString();
    }
    if (m_config.internetTarget.size() > 128) m_config.internetTarget = QStringLiteral("Invalid target");
    m_tracker = NetworkTracker(m_config.recoveryMs);
    m_tracker.configure(m_config.internetTarget, m_config.internetEnabled);
    m_ping = m_config.pingExecutable.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("ping")) : m_config.pingExecutable;
    if (!m_inventoryTimer) {
        m_inventoryTimer = new QTimer(this); connect(m_inventoryTimer, &QTimer::timeout, this, &LinuxNetworkProvider::refresh);
        m_probeTimer = new QTimer(this); connect(m_probeTimer, &QTimer::timeout, this, &LinuxNetworkProvider::beginProbes);
    }
    m_inventoryTimer->setInterval(qMax(20, m_config.inventoryIntervalMs));
    m_probeTimer->setInterval(qMax(20, m_config.probeIntervalMs));
    if (m_config.enableNetlink) openNetlink();
    refresh(); beginProbes(); m_inventoryTimer->start(); m_probeTimer->start();
}
void LinuxNetworkProvider::stop()
{
    m_running = false;
    if (m_inventoryTimer) m_inventoryTimer->stop();
    if (m_probeTimer) m_probeTimer->stop();
    if (m_notifier) { delete m_notifier; m_notifier = nullptr; }
    if (m_netlink >= 0) { ::close(m_netlink); m_netlink = -1; }
    for (auto &process : m_processes) {
        if (!process) continue;
        process->disconnect(this); process->kill(); process->waitForFinished(1000); delete process; process = nullptr;
    }
}
void LinuxNetworkProvider::refresh()
{
    if (!m_running) return;
    m_inventory = m_inventoryReader ? m_inventoryReader() : discover(m_config.routePath);
    if (!m_inventory.error.isEmpty() || (m_tracker.linkUp() && !m_inventory.defaultLinkUp)) {
        for (auto &process : m_processes) if (process) { process->setProperty("cancelled", true); process->kill(); }
    }
    if (m_inventory.defaultIndex > 0) m_activeIndex = m_inventory.defaultIndex;
    m_tracker.inventory(m_inventory, QDateTime::currentDateTimeUtc()); publish();
}
void LinuxNetworkProvider::publish()
{
    if (!m_running || m_sequence == std::numeric_limits<quint64>::max()) return;
    NetworkSnapshot snapshot; snapshot.sequence = ++m_sequence; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    snapshot.interfaces = m_inventory.interfaces; snapshot.health = m_tracker.readings(snapshot.collectedAtUtc);
    snapshot.defaultIndex = m_inventory.defaultIndex;
    snapshot.summary = QStringLiteral("%1 local interfaces · Gateway %2").arg(snapshot.interfaces.size())
        .arg(m_inventory.gateway.isEmpty() ? QStringLiteral("unavailable") : m_inventory.gateway);
    snapshot.summary += m_netlink >= 0 ? QStringLiteral(" · Link events active") : QStringLiteral(" · Link events unavailable; polling active");
    if (!m_inventory.error.isEmpty()) snapshot.summary += QStringLiteral(" · ") + m_inventory.error;
    if (!m_linkWarning.isEmpty()) snapshot.summary += QStringLiteral(" · ") + m_linkWarning;
    emit snapshotReady(snapshot);
}
void LinuxNetworkProvider::beginProbes()
{
    if (!m_running) return;
    for (int row = 0; row < 2; ++row) if (m_tracker.enabled(row) && m_tracker.canProbe()) beginProbe(row);
}
void LinuxNetworkProvider::beginProbe(int row)
{
    if (m_processes[static_cast<std::size_t>(row)]) return;
    const QString target = m_tracker.target(row);
    if (target.isEmpty()) return;
    const auto finish = [this, row, target](const NetworkProbeResult &result) {
        if (m_running && target == m_tracker.target(row)) {
            m_tracker.probe(row, result, QDateTime::currentDateTimeUtc()); publish();
        }
    };
    if (!LinuxNetwork::validTarget(target)) { finish({false, 0, 0, -1, QStringLiteral("Configured target must be a unicast numeric IP address")}); return; }
    if (m_probeReader) { finish(m_probeReader(target)); return; }
    if (m_ping.isEmpty()) { finish({false, 0, 0, -1, QStringLiteral("ICMP ping tool unavailable; install iputils-ping to enable checks")}); return; }
    auto *process = new QProcess(this); m_processes[static_cast<std::size_t>(row)] = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    auto environment = QProcessEnvironment::systemEnvironment(); environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(environment);
    auto output = std::make_shared<QByteArray>();
    auto *deadline = new QTimer(process); deadline->setSingleShot(true); deadline->setInterval(2500);
    connect(deadline, &QTimer::timeout, process, [process] { process->setProperty("timedOut", true); process->kill(); });
    connect(process, &QProcess::readyRead, process, [process, output] {
        const auto bytes = process->read(16385 - output->size()); *output += bytes;
        if (output->size() > 16384 || process->bytesAvailable() > 0) { process->setProperty("oversized", true); process->kill(); }
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, row, finish](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        finish({false, 0, 0, -1, QStringLiteral("ICMP ping tool could not start")});
        m_processes[static_cast<std::size_t>(row)] = nullptr; process->deleteLater();
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, process, output, row, finish, deadline](int code, QProcess::ExitStatus exit) {
        deadline->stop();
        if (!process->property("cancelled").toBool()) {
            if (process->property("timedOut").toBool() || process->property("oversized").toBool() || exit != QProcess::NormalExit)
                finish({false, 0, 0, -1, QStringLiteral("ICMP check unavailable (process timeout or invalid output)")});
            else { *output += process->read(16385 - output->size()); finish(LinuxNetwork::parsePing(*output, code)); }
        }
        m_processes[static_cast<std::size_t>(row)] = nullptr; process->deleteLater();
    });
    process->start(m_ping, {QStringLiteral("-n"), QStringLiteral("-c"), QStringLiteral("1"), QStringLiteral("-W"), QStringLiteral("1"), QStringLiteral("-w"), QStringLiteral("2"), target}, QIODevice::ReadOnly);
    deadline->start();
}
void LinuxNetworkProvider::openNetlink()
{
    m_netlink = ::socket(AF_NETLINK, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (m_netlink < 0) return;
    sockaddr_nl address{}; address.nl_family = AF_NETLINK;
    address.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_ROUTE | RTMGRP_IPV4_IFADDR;
    if (::bind(m_netlink, reinterpret_cast<sockaddr *>(&address), sizeof address) < 0) { ::close(m_netlink); m_netlink = -1; return; }
    m_notifier = new QSocketNotifier(m_netlink, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, [this] { consumeNetlink(); });
}
void LinuxNetworkProvider::consumeNetlink()
{
    char buffer[65536];
    for (int received = 0; received < 128; ++received) {
        sockaddr_nl sender{}; socklen_t senderSize = sizeof sender;
        const auto count = ::recvfrom(m_netlink, buffer, sizeof buffer, MSG_DONTWAIT | MSG_TRUNC,
                                      reinterpret_cast<sockaddr *>(&sender), &senderSize);
        if (count <= 0) {
            if (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
                m_linkWarning = QStringLiteral("Link events lost; short changes may be missed");
            break;
        }
        if (senderSize < sizeof(sockaddr_nl) || sender.nl_family != AF_NETLINK || sender.nl_pid != 0) continue;
        if (count > qsizetype(sizeof buffer)) { m_linkWarning = QStringLiteral("Oversized link event ignored; inventory resynchronized"); continue; }
        for (const auto &event : LinuxNetwork::linkEvents(QByteArray(buffer, count))) {
            if (event.first != m_activeIndex) continue;
            m_tracker.link(event.second, QDateTime::currentDateTimeUtc());
            if (!event.second) for (auto &process : m_processes) if (process) {
                process->setProperty("cancelled", true); process->kill();
            }
            publish();
        }
    }
    refresh(); // Routes/addresses may also have changed; never infer peers.
}

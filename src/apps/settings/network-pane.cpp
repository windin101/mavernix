#include "network-pane.hpp"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "choices.hpp"
#include "network-details-dialog.hpp"
#include "network-ip-utils.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

static QString strip_colon(QString s)
{
    if (s.endsWith(QLatin1Char(':')))
    {
        s.chop(1);
    }
    return s;
}

// A connection's settings: setting name -> its properties.
using ConnectionSettings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(ConnectionSettings)

static const QString service_name = QStringLiteral("org.freedesktop.NetworkManager");
static const QString manager_path = QStringLiteral("/org/freedesktop/NetworkManager");
static const QString settings_path = QStringLiteral("/org/freedesktop/NetworkManager/Settings");
static const QString manager_interface = QStringLiteral("org.freedesktop.NetworkManager");
static const QString device_interface = QStringLiteral("org.freedesktop.NetworkManager.Device");
static const QString wireless_interface = QStringLiteral("org.freedesktop.NetworkManager.Device.Wireless");
static const QString point_interface = QStringLiteral("org.freedesktop.NetworkManager.AccessPoint");
static const QString ip4_interface = QStringLiteral("org.freedesktop.NetworkManager.IP4Config");
static const QString ip6_interface = QStringLiteral("org.freedesktop.NetworkManager.IP6Config");
static const QString active_connection_interface = QStringLiteral("org.freedesktop.NetworkManager.Connection.Active");
static const QString settings_interface = QStringLiteral("org.freedesktop.NetworkManager.Settings");
static const QString connection_interface = QStringLiteral("org.freedesktop.NetworkManager.Settings.Connection");
static const QString properties_interface = QStringLiteral("org.freedesktop.DBus.Properties");

// NetworkManager's numbers (NMDeviceType, NMDeviceState, NM80211ApFlags,
// NM80211ApSecurityFlags).
static const uint ethernet_type = 1;
static const uint wifi_type = 2;
static const uint unavailable_state = 20;
static const uint disconnected_state = 30;
static const uint activated_state = 100;
static const uint failed_state = 120;
static const uint privacy_flag = 0x1;
static const uint key_mgmt_802_1x = 0x200;

// Changes come in bursts; everything is read once after this long.
static const int reading_delay_ms = 300;
// NetworkManager answers at once; a stuck one must not hang the window.
static const int call_timeout_ms = 1000;
// While the pane is on screen, Wi-Fi networks are looked for this often.
static const int scan_interval_ms = 15000;
static const int dot_size = 12;
// Maximum width for right-hand summary values so long IPv6/DNS strings never
// push the Settings window wider than its canvas.
static const int summary_value_max_px = 380;

static QString read_sysfs_line(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return QString();
    }
    return QString::fromUtf8(file.readAll()).trimmed();
}

static QString read_ethernet_speed(const QString& interface_name)
{
    if (interface_name.isEmpty() || interface_name.contains(QLatin1Char('/')) ||
        interface_name.contains(QStringLiteral("..")))
    {
        return QString();
    }
    const QString base = QStringLiteral("/sys/class/net/") + interface_name;
    const QString speed_str = read_sysfs_line(base + QStringLiteral("/speed"));
    bool ok = false;
    const int speed_mbps = speed_str.toInt(&ok);
    if (!ok || speed_mbps <= 0)
    {
        return QString();
    }
    return QStringLiteral("%1 Mb/s").arg(speed_mbps);
}

// The network list keeps a network's name here, the services list nothing.
static const int name_role = Qt::UserRole;

static QVariantMap all_properties(const QString& path, const QString& interface)
{
    QDBusMessage asking =
        QDBusMessage::createMethodCall(service_name, path, properties_interface, QStringLiteral("GetAll"));
    asking << interface;
    const QDBusReply<QVariantMap> answer = QDBusConnection::systemBus().call(asking, QDBus::Block, call_timeout_ms);
    return answer.isValid() ? answer.value() : QVariantMap();
}

static QStringList object_paths(const QVariant& value)
{
    QStringList paths;
    for (const QDBusObjectPath& path : qdbus_cast<QList<QDBusObjectPath>>(value))
    {
        paths << path.path();
    }
    return paths;
}

static QString path_of(const QVariant& value)
{
    const QString path = qdbus_cast<QDBusObjectPath>(value).path();
    return path == QLatin1String("/") ? QString() : path;
}

static void call_async(
    const QString& path, const QString& interface, const char* method, const QVariantList& arguments = {})
{
    QDBusMessage message = QDBusMessage::createMethodCall(service_name, path, interface, QLatin1String(method));
    message.setArguments(arguments);
    QDBusConnection::systemBus().asyncCall(message);
}

// A filled circle in the colour of a state, as before each connection.
static QIcon state_dot(const QColor& colour)
{
    QPixmap picture(dot_size * 2, dot_size * 2);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(colour.darker(130));
    painter.setBrush(colour);
    painter.drawEllipse(QRectF(1, 1, dot_size * 2 - 2, dot_size * 2 - 2));
    return QIcon(picture);
}

static QIcon signal_icon(int strength)
{
    const char* name = "network-wireless-signal-excellent";
    if (strength < 25)
    {
        name = "network-wireless-signal-weak";
    }
    else if (strength < 50)
    {
        name = "network-wireless-signal-ok";
    }
    else if (strength < 75)
    {
        name = "network-wireless-signal-good";
    }
    return QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QStringLiteral("network-wireless")));
}

NetworkPane::NetworkPane(Choices& choices, QWidget* parent) : QWidget(parent)
{
    qDBusRegisterMetaType<ConnectionSettings>();
    qDBusRegisterMetaType<QList<QVariantMap>>();
    words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    setFixedWidth(intro_width_px);

    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(14);

    rows->addWidget(SettingsUI::makeHeroBanner(QColor(0x00, 0x7a, 0xff), QStringLiteral("preferences-system-network"),
        word("network_title", "Network"),
        word("network_intro",
            "Manage Wi-Fi and wired Ethernet connections, IP configuration, and saved networks.")));

    rows->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Network Services")));
    auto* services_card = new SettingsUI::SettingsCard;
    services = new QListWidget;
    services->setFrameShape(QFrame::NoFrame);
    services->setStyleSheet(QStringLiteral("QListWidget { background: transparent; border: none; outline: none; }"));
    services->setIconSize(QSize(dot_size, dot_size));
    services->setFixedHeight(96);
    connect(services, &QListWidget::currentRowChanged, this, &NetworkPane::showChosen);
    services_card->addCustomWidget(services, 8, 6);
    rows->addWidget(services_card);

    status_card = new SettingsUI::SettingsCard;

    auto* status_header = new QWidget;
    auto* header_layout = new QHBoxLayout(status_header);
    header_layout->setContentsMargins(0, 0, 0, 0);
    header_layout->setSpacing(12);

    auto* status_texts = new QVBoxLayout;
    status_texts->setContentsMargins(0, 0, 0, 0);
    status_texts->setSpacing(4);
    status = new QLabel;
    QFont bold = SettingsUI::adjustedFont(status->font(), 1);
    bold.setBold(true);
    status->setFont(bold);
    explanation = new QLabel;
    explanation->setWordWrap(true);
    explanation->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    explanation->setFont(SettingsUI::adjustedFont(explanation->font(), -1));
    explanation->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    status_texts->addWidget(status);
    status_texts->addWidget(explanation);
    header_layout->addLayout(status_texts, 1);

    details_button = new QPushButton(word("network_details", "Details…"));
    connect(details_button, &QPushButton::clicked, this, &NetworkPane::openDetails);
    header_layout->addWidget(details_button, 0, Qt::AlignVCenter);

    wifi_switch = new SettingsUI::ToggleSwitch;
    connect(wifi_switch, &SettingsUI::ToggleSwitch::toggled, this, [this](bool on) {
        if (on == wifi_on)
        {
            return;
        }
        call_async(manager_path, properties_interface, "Set",
            {manager_interface, QStringLiteral("WirelessEnabled"), QVariant::fromValue(QDBusVariant(on))});
    });
    header_layout->addWidget(wifi_switch, 0, Qt::AlignVCenter);
    status_card->addCustomWidget(status_header, 16, 12);

    toggle_active_button = new QPushButton(word("network_make_inactive", "Make Inactive"));
    connect(toggle_active_button, &QPushButton::clicked, this, &NetworkPane::toggleEthernetActive);
    renew_lease_button = new QPushButton(word("network_renew_dhcp", "Renew DHCP Lease"));
    connect(renew_lease_button, &QPushButton::clicked, this, &NetworkPane::renewDhcpLease);

    service_actions = new QWidget;
    auto* action_row = new QHBoxLayout(service_actions);
    action_row->setContentsMargins(0, 0, 0, 0);
    action_row->setSpacing(8);
    action_row->addWidget(toggle_active_button);
    action_row->addWidget(renew_lease_button);
    action_row->addStretch();
    service_actions_row = status_card->addCustomWidget(service_actions, 16, 10);
    rows->addWidget(status_card);

    // Every network in reach and every saved one, each saying what it is.
    wifi_part = new QWidget;
    auto* wifi_rows = new QVBoxLayout(wifi_part);
    wifi_rows->setContentsMargins(0, 0, 0, 0);
    wifi_rows->setSpacing(8);
    wifi_rows->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Wi-Fi Networks")));

    auto* wifi_card = new SettingsUI::SettingsCard;
    network_list = new QListWidget;
    network_list->setFrameShape(QFrame::NoFrame);
    network_list->setStyleSheet(
        QStringLiteral("QListWidget { background: transparent; border: none; outline: none; }"));
    network_list->setMinimumHeight(170);
    network_list->setMaximumHeight(220);
    network_list->setIconSize(QSize(16, 16));
    connect(network_list, &QListWidget::currentRowChanged, this, &NetworkPane::showButtons);
    connect(network_list, &QListWidget::itemDoubleClicked, this, &NetworkPane::connectChosen);
    wifi_card->addCustomWidget(network_list, 8, 8);

    // One button connects to the chosen network, or disconnects from it if
    // it is the one in use: three buttons fit the box where four did not.
    connect_button = new QPushButton(word("network_connect", "Connect"));
    forget_button = new QPushButton(word("network_forget", "Forget"));
    hidden_button = new QPushButton(word("network_join_hidden", "Hidden Network…"));
    connect(connect_button, &QPushButton::clicked, this, [this]() {
        const Network* chosen = chosenNetwork();
        if (chosen != nullptr && chosen->connected)
        {
            disconnectDevice();
        }
        else
        {
            connectChosen();
        }
    });
    connect(forget_button, &QPushButton::clicked, this, &NetworkPane::forgetChosen);
    connect(hidden_button, &QPushButton::clicked, this, &NetworkPane::joinHidden);
    auto* buttons_widget = new QWidget;
    auto* buttons = new QHBoxLayout(buttons_widget);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(8);
    buttons->addWidget(hidden_button);
    buttons->addStretch();
    buttons->addWidget(forget_button);
    buttons->addWidget(connect_button);
    wifi_card->addCustomWidget(buttons_widget, 14, 10);
    wifi_rows->addWidget(wifi_card);

    progress = new QLabel;
    progress->setWordWrap(true);
    progress->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    progress->setFont(SettingsUI::adjustedFont(progress->font(), -1));
    progress->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    progress->hide();
    wifi_rows->addWidget(progress);
    rows->addWidget(wifi_part);

    auto make_value_label = []() {
        auto* label = new QLabel;
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        label->setWordWrap(false);
        label->setMaximumWidth(summary_value_max_px);
        return label;
    };
    ipv4_method_line = make_value_label();
    address_line = make_value_label();
    subnet_line = make_value_label();
    router_line = make_value_label();
    dns_line = make_value_label();
    domains_line = make_value_label();
    ipv6_line = make_value_label();

    summary_part = new QWidget;
    auto* summary_layout = new QVBoxLayout(summary_part);
    summary_layout->setContentsMargins(0, 0, 0, 0);
    summary_layout->setSpacing(8);
    summary_layout->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Connection Details")));
    auto* summary_card = new SettingsUI::SettingsCard;
    summary_card->addRow(strip_colon(word("network_ipv4_configured", "IPv4 Configured:")), ipv4_method_line);
    summary_card->addRow(strip_colon(word("network_address", "IP Address:")), address_line);
    summary_card->addRow(strip_colon(word("network_subnet_mask", "Subnet Mask:")), subnet_line);
    summary_card->addRow(strip_colon(word("network_router", "Router:")), router_line);
    summary_card->addRow(strip_colon(word("network_dns_servers", "DNS Servers:")), dns_line);
    summary_card->addRow(strip_colon(word("network_search_domains", "Search Domains:")), domains_line);
    summary_card->addRow(strip_colon(word("network_ipv6_address", "IPv6 Address:")), ipv6_line);
    summary_layout->addWidget(summary_card);
    rows->addWidget(summary_part);

    rows->addStretch(1);

    reading_soon = new QTimer(this);
    reading_soon->setSingleShot(true);
    reading_soon->setInterval(reading_delay_ms);
    connect(reading_soon, &QTimer::timeout, this, &NetworkPane::readAll);

    scanning = new QTimer(this);
    scanning->setInterval(scan_interval_ms);
    connect(scanning, &QTimer::timeout, this, &NetworkPane::scan);

    // Any property change, device or network coming or going (an empty path means any).
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(service_name, QString(), properties_interface, QStringLiteral("PropertiesChanged"), this,
        SLOT(somethingChanged()));
    for (const char* name : {"DeviceAdded", "DeviceRemoved", "StateChanged"})
    {
        bus.connect(service_name, manager_path, manager_interface, QLatin1String(name), this, SLOT(somethingChanged()));
    }
    for (const char* name : {"AccessPointAdded", "AccessPointRemoved"})
    {
        bus.connect(service_name, QString(), wireless_interface, QLatin1String(name), this, SLOT(somethingChanged()));
    }
    for (const char* name : {"NewConnection", "ConnectionRemoved"})
    {
        bus.connect(
            service_name, settings_path, settings_interface, QLatin1String(name), this, SLOT(somethingChanged()));
    }

    readAll();
}

QString NetworkPane::word(const char* key, const char* fallback) const
{
    return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
}

void NetworkPane::somethingChanged()
{
    // Reading takes a call per network and per saved connection, so a hidden
    // pane waits until it is shown.
    if (!isVisible())
    {
        read_when_shown = true;
        return;
    }
    // Not restarted: signal strengths change all the time, and the list would never be read.
    if (!reading_soon->isActive())
    {
        reading_soon->start();
    }
}

void NetworkPane::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (read_when_shown)
    {
        read_when_shown = false;
        readAll();
    }
    scanning->start();
    // Look at once rather than after the first interval.
    scan();
}

void NetworkPane::scan()
{
    for (const Device& device : devices)
    {
        if (device.wifi && wifi_on)
        {
            call_async(device.path, wireless_interface, "RequestScan", {QVariantMap()});
        }
    }
}

void NetworkPane::hideEvent(QHideEvent* event)
{
    scanning->stop();
    QWidget::hideEvent(event);
}

void NetworkPane::tell(const QString& text)
{
    progress->setText(text);
    progress->setVisible(!text.isEmpty());
    progress->updateGeometry();
    updateGeometry();
}

void NetworkPane::explain(const QString& text)
{
    explanation->setText(text);
    explanation->setVisible(!text.isEmpty());
    explanation->updateGeometry();
    if (status_card != nullptr)
    {
        status_card->updateGeometry();
    }
    updateGeometry();
}

void NetworkPane::readAll()
{
    const QVariantMap manager = all_properties(manager_path, manager_interface);
    have_network_manager = !manager.isEmpty();
    wifi_on = manager.value(QStringLiteral("WirelessEnabled")).toBool();

    // Saved Wi-Fi and Ethernet connections.
    saved.clear();
    saved_profiles.clear();
    ethernet_profiles.clear();
    QDBusInterface settings(service_name, settings_path, settings_interface, QDBusConnection::systemBus());
    settings.setTimeout(call_timeout_ms);
    const QDBusReply<QList<QDBusObjectPath>> listed = settings.call(QStringLiteral("ListConnections"));
    for (const QDBusObjectPath& connection : listed.value())
    {
        QDBusInterface one(service_name, connection.path(), connection_interface, QDBusConnection::systemBus());
        one.setTimeout(call_timeout_ms);
        const QDBusReply<ConnectionSettings> reply = one.call(QStringLiteral("GetSettings"));
        const ConnectionSettings map = reply.value();
        const QVariantMap conn_info = map.value(QStringLiteral("connection"));
        const QVariantMap wireless = map.value(QStringLiteral("802-11-wireless"));
        const QVariantMap ethernet = map.value(QStringLiteral("802-3-ethernet"));
        const QVariantMap ip4_cfg = map.value(QStringLiteral("ipv4"));

        SavedProfile profile;
        profile.path = connection.path();
        profile.uuid = conn_info.value(QStringLiteral("uuid")).toString();
        profile.id = conn_info.value(QStringLiteral("id")).toString();
        profile.interface_name = conn_info.value(QStringLiteral("interface-name")).toString();
        profile.mac_address = ethernet.value(QStringLiteral("mac-address")).toByteArray().toHex(':').toLower();
        profile.ipv4_method = ip4_cfg.value(QStringLiteral("method")).toString();
        const auto addr_data = qdbus_cast<QList<QVariantMap>>(ip4_cfg.value(QStringLiteral("address-data")));
        profile.has_manual_ipv4 = !addr_data.isEmpty();
        saved_profiles.insert(connection.path(), profile);

        const QString name = QString::fromUtf8(wireless.value(QStringLiteral("ssid")).toByteArray());
        if (!name.isEmpty())
        {
            saved.insert(name, connection.path());
        }
        if (conn_info.value(QStringLiteral("type")).toString() == QLatin1String("802-3-ethernet"))
        {
            ethernet_profiles.append(profile);
        }
    }

    QDBusInterface asking(service_name, manager_path, manager_interface, QDBusConnection::systemBus());
    asking.setTimeout(call_timeout_ms);
    const QDBusReply<QList<QDBusObjectPath>> device_paths = asking.call(QStringLiteral("GetDevices"));

    devices.clear();
    for (const QDBusObjectPath& path : device_paths.value())
    {
        const QVariantMap facts = all_properties(path.path(), device_interface);
        const uint type = facts.value(QStringLiteral("DeviceType")).toUInt();
        if ((type != ethernet_type && type != wifi_type) || !facts.value(QStringLiteral("Managed")).toBool())
        {
            continue;
        }
        Device device;
        device.path = path.path();
        device.wifi = type == wifi_type;
        device.name = device.wifi ? word("network_wifi", "Wi-Fi") : word("network_ethernet", "Ethernet");
        device.interface_name = facts.value(QStringLiteral("Interface")).toString();
        device.mac_address = facts.value(QStringLiteral("HwAddress")).toString().toLower();
        device.state = facts.value(QStringLiteral("State")).toUInt();

        const QString active_conn = path_of(facts.value(QStringLiteral("ActiveConnection")));
        if (!active_conn.isEmpty())
        {
            const QVariantMap active_props = all_properties(active_conn, active_connection_interface);
            device.connection_uuid = active_props.value(QStringLiteral("Uuid")).toString();
            device.connection_name = active_props.value(QStringLiteral("Id")).toString();
            const QString conn_path = path_of(active_props.value(QStringLiteral("Connection")));
            if (saved_profiles.contains(conn_path))
            {
                const SavedProfile& p = saved_profiles[conn_path];
                if (device.connection_uuid.isEmpty())
                {
                    device.connection_uuid = p.uuid;
                }
                if (device.connection_name.isEmpty())
                {
                    device.connection_name = p.id;
                }
                device.ipv4_method_raw = p.ipv4_method;
                device.ipv4_method_label = NetworkIpUtils::formatIpv4MethodLabel(p.ipv4_method, p.has_manual_ipv4);
            }
        }
        else if (!device.wifi)
        {
            // Match a saved Ethernet profile so disconnected ports still support Make Active and Details….
            for (const SavedProfile& p : ethernet_profiles)
            {
                const bool iface_match = !p.interface_name.isEmpty() && p.interface_name == device.interface_name;
                const bool mac_match = !p.mac_address.isEmpty() && p.mac_address == device.mac_address;
                const bool generic_match = p.interface_name.isEmpty() && p.mac_address.isEmpty();
                if (iface_match || mac_match || (device.connection_uuid.isEmpty() && generic_match))
                {
                    device.connection_uuid = p.uuid;
                    device.connection_name = p.id;
                    device.ipv4_method_raw = p.ipv4_method;
                    device.ipv4_method_label = NetworkIpUtils::formatIpv4MethodLabel(p.ipv4_method, p.has_manual_ipv4);
                    if (iface_match || mac_match)
                    {
                        break;
                    }
                }
            }
        }

        if (!device.wifi && device.state == activated_state)
        {
            device.link_speed = read_ethernet_speed(device.interface_name);
        }

        const QString ip4 = path_of(facts.value(QStringLiteral("Ip4Config")));
        if (!ip4.isEmpty() && device.state == activated_state)
        {
            const QVariantMap config = all_properties(ip4, ip4_interface);
            const auto addresses = qdbus_cast<QList<QVariantMap>>(config.value(QStringLiteral("AddressData")));
            if (!addresses.isEmpty())
            {
                device.address = addresses.first().value(QStringLiteral("address")).toString();
                bool ok = false;
                const int prefix = addresses.first().value(QStringLiteral("prefix")).toInt(&ok);
                if (ok)
                {
                    device.subnet_mask = NetworkIpUtils::prefixToSubnetMask(prefix);
                }
            }
            device.router = config.value(QStringLiteral("Gateway")).toString();
            const auto ns4 = qdbus_cast<QList<QVariantMap>>(config.value(QStringLiteral("NameserverData")));
            for (const QVariantMap& entry : ns4)
            {
                const QString server = entry.value(QStringLiteral("address")).toString();
                if (!server.isEmpty() && !device.dns_servers.contains(server))
                {
                    device.dns_servers.append(server);
                }
            }
            for (const QString& d : config.value(QStringLiteral("Searches")).toStringList())
            {
                if (!d.isEmpty() && !device.search_domains.contains(d))
                {
                    device.search_domains.append(d);
                }
            }
            for (const QString& d : config.value(QStringLiteral("Domains")).toStringList())
            {
                if (!d.isEmpty() && !device.search_domains.contains(d))
                {
                    device.search_domains.append(d);
                }
            }
        }

        const QString ip6 = path_of(facts.value(QStringLiteral("Ip6Config")));
        if (!ip6.isEmpty() && device.state == activated_state)
        {
            const QVariantMap config6 = all_properties(ip6, ip6_interface);
            const auto addresses6 = qdbus_cast<QList<QVariantMap>>(config6.value(QStringLiteral("AddressData")));
            QString first_v6;
            for (const QVariantMap& entry : addresses6)
            {
                const QString addr = entry.value(QStringLiteral("address")).toString();
                if (addr.isEmpty())
                {
                    continue;
                }
                if (first_v6.isEmpty())
                {
                    first_v6 = addr;
                }
                if (!addr.startsWith(QLatin1String("fe80:"), Qt::CaseInsensitive))
                {
                    device.ipv6_address = addr;
                    break;
                }
            }
            if (device.ipv6_address.isEmpty())
            {
                device.ipv6_address = first_v6;
            }
            const auto ns6 = qdbus_cast<QList<QVariantMap>>(config6.value(QStringLiteral("NameserverData")));
            for (const QVariantMap& entry : ns6)
            {
                const QString server = entry.value(QStringLiteral("address")).toString();
                if (!server.isEmpty() && !device.dns_servers.contains(server))
                {
                    device.dns_servers.append(server);
                }
            }
        }

        if (device.wifi)
        {
            const QVariantMap radio = all_properties(device.path, wireless_interface);
            const QString active = path_of(radio.value(QStringLiteral("ActiveAccessPoint")));
            QMap<QString, Network> by_name;
            for (const QString& point : object_paths(radio.value(QStringLiteral("AccessPoints"))))
            {
                const QVariantMap seen = all_properties(point, point_interface);
                Network network;
                network.name = QString::fromUtf8(seen.value(QStringLiteral("Ssid")).toByteArray());
                if (network.name.isEmpty())
                {
                    continue;
                }
                network.access_point = point;
                network.strength = seen.value(QStringLiteral("Strength")).toInt();
                const uint wpa = seen.value(QStringLiteral("WpaFlags")).toUInt();
                const uint rsn = seen.value(QStringLiteral("RsnFlags")).toUInt();
                network.secured = (seen.value(QStringLiteral("Flags")).toUInt() & privacy_flag) || wpa || rsn;
                network.enterprise = (wpa | rsn) & key_mgmt_802_1x;
                network.connected = point == active && device.state == activated_state;
                if (point == active)
                {
                    device.network_name = network.name;
                }
                // The strongest access point stands for the network, which is in use if any of them is.
                const bool connected = network.connected || by_name.value(network.name).connected;
                if (!by_name.contains(network.name) || by_name[network.name].strength < network.strength)
                {
                    by_name.insert(network.name, network);
                }
                by_name[network.name].connected = connected;
            }
            // Saved networks stay listed when out of reach, so they can be forgotten.
            for (auto known = saved.begin(); known != saved.end(); ++known)
            {
                by_name[known.key()].name = known.key();
                by_name[known.key()].saved = known.value();
            }
            device.networks = by_name.values();
            // The one in use, then those in reach by strength, then saved ones out of reach.
            std::sort(device.networks.begin(), device.networks.end(), [](const Network& one, const Network& other) {
                if (one.connected != other.connected)
                {
                    return one.connected;
                }
                if (one.access_point.isEmpty() != other.access_point.isEmpty())
                {
                    return !one.access_point.isEmpty();
                }
                return one.strength != other.strength ? one.strength > other.strength
                                                      : one.name.localeAwareCompare(other.name) < 0;
            });
        }
        devices << device;
    }
    // Wi-Fi first, as on the original.
    std::stable_sort(
        devices.begin(), devices.end(), [](const Device& one, const Device& other) { return one.wifi && !other.wifi; });

    const int chosen_before = qMax(0, services->currentRow());
    {
        const QSignalBlocker quiet(services);
        services->clear();
        for (const Device& device : devices)
        {
            QString state = word("network_not_connected", "Not Connected");
            QColor colour(0xd9, 0x3b, 0x2f);
            if (device.wifi && !wifi_on)
            {
                state = word("network_off", "Off");
                colour = QColor(0xa0, 0xa0, 0xa0);
            }
            else if (device.state == activated_state)
            {
                state = word("network_connected", "Connected");
                colour = QColor(0x3f, 0xb3, 0x3f);
            }
            else if (device.state > disconnected_state)
            {
                state = word("network_connecting", "Connecting…");
                colour = QColor(0xe8, 0xb3, 0x2c);
            }
            new QListWidgetItem(state_dot(colour), device.name + QStringLiteral("\n") + state, services);
        }
        services->setCurrentRow(qMin(chosen_before, services->count() - 1));
    }
    services->setFixedHeight(qBound(52, services->count() * 44 + 8, 144));
    showChosen();
}

const NetworkPane::Device* NetworkPane::chosenDevice() const
{
    const int index = services->currentRow();
    return (index >= 0 && index < devices.size()) ? &devices[index] : nullptr;
}

const NetworkPane::Network* NetworkPane::chosenNetwork() const
{
    const Device* device = chosenDevice();
    const QListWidgetItem* row = network_list->currentItem();
    if (device == nullptr || row == nullptr)
    {
        return nullptr;
    }
    const QString name = row->data(name_role).toString();
    for (const Network& network : device->networks)
    {
        if (network.name == name)
        {
            return &network;
        }
    }
    return nullptr;
}

void NetworkPane::setSummaryRowValue(QLabel* label, const QString& value)
{
    const QString shown = value.isEmpty() ? QStringLiteral("—") : value;
    label->setToolTip(value);
    label->setText(label->fontMetrics().elidedText(shown, Qt::ElideRight, summary_value_max_px));
}

void NetworkPane::showChosen()
{
    const Device* device = chosenDevice();
    const bool wifi = device != nullptr && device->wifi;
    const bool connected = device != nullptr && device->state == activated_state;

    wifi_switch->setVisible(wifi);
    {
        const QSignalBlocker quiet(wifi_switch);
        wifi_switch->setChecked(wifi_on);
    }
    wifi_part->setVisible(wifi && wifi_on);
    summary_part->setVisible(have_network_manager && device != nullptr && connected);
    status_card->setRowVisible(service_actions_row, have_network_manager && device != nullptr && (!wifi || connected));
    toggle_active_button->setVisible(!wifi);
    toggle_active_button->setText(
        connected ? word("network_make_inactive", "Make Inactive") : word("network_make_active", "Make Active"));
    renew_lease_button->setEnabled(connected && device != nullptr && device->ipv4_method_raw == QLatin1String("auto") &&
                                   !device->connection_uuid.isEmpty());

    if (connected)
    {
        setSummaryRowValue(ipv4_method_line, device->ipv4_method_label);
        setSummaryRowValue(address_line, device->address);
        setSummaryRowValue(subnet_line, device->subnet_mask);
        setSummaryRowValue(router_line, device->router);
        setSummaryRowValue(dns_line, device->dns_servers.join(QStringLiteral(", ")));
        setSummaryRowValue(domains_line, device->search_domains.join(QStringLiteral(", ")));
        setSummaryRowValue(ipv6_line, device->ipv6_address);
    }
    else
    {
        ipv4_method_line->clear();
        address_line->clear();
        subnet_line->clear();
        router_line->clear();
        dns_line->clear();
        domains_line->clear();
        ipv6_line->clear();
    }

    const QString status_word = word("network_status", "Status:") + QLatin1Char(' ');
    if (!have_network_manager)
    {
        status->setText(QString());
        details_button->setEnabled(false);
        explain(
            word("network_no_manager", "NetworkManager is not running, so connections cannot be shown or changed."));
        return;
    }
    if (device == nullptr)
    {
        status->setText(QString());
        details_button->setEnabled(false);
        explain(word("network_none", "This computer has no network connection NetworkManager looks after."));
        return;
    }

    if (wifi && !wifi_on)
    {
        status->setText(status_word + word("network_off", "Off"));
        explain(word("network_wifi_off", "Turn Wi-Fi on to see the networks around you."));
    }
    else if (connected)
    {
        status->setText(status_word + word("network_connected", "Connected"));
        if (wifi)
        {
            explain(word("network_wifi_connected",
                        "Connected to “%1”. Choose another network below and click Connect to switch.")
                        .arg(device->network_name));
        }
        else
        {
            QString subtitle;
            if (!device->connection_name.isEmpty() && !device->interface_name.isEmpty())
            {
                subtitle = QStringLiteral("%1 (%2)").arg(device->connection_name, device->interface_name);
            }
            else if (!device->interface_name.isEmpty())
            {
                subtitle = device->interface_name;
            }
            else
            {
                subtitle = word("network_cable_connected", "Connected by cable.");
            }
            if (!device->link_speed.isEmpty())
            {
                subtitle += QStringLiteral(" · %1").arg(device->link_speed);
            }
            explain(subtitle);
        }
    }
    else if (device->state <= unavailable_state && !wifi)
    {
        status->setText(status_word + word("network_cable_unplugged", "Cable Unplugged"));
        explain(word("network_cable_unplugged_note", "Plug in a network cable, or check the device at its other end."));
    }
    else
    {
        status->setText(status_word + word("network_not_connected", "Not Connected"));
        explain(wifi ? word("network_wifi_choose", "Choose a network below and click Connect.")
                     : (!device->interface_name.isEmpty() ? device->interface_name : QString()));
    }

    if (wifi && wifi_on)
    {
        showNetworks(*device);
    }
    updateDetailsButton();
}

void NetworkPane::showNetworks(const Device& device)
{
    const QListWidgetItem* before = network_list->currentItem();
    const QString chosen_before = before ? before->data(name_role).toString() : QString();
    const QSignalBlocker quiet(network_list);
    network_list->clear();
    for (const Network& network : device.networks)
    {
        // What it is, in words, after its name.
        QStringList notes;
        if (network.connected)
        {
            notes << word("network_note_connected", "Connected");
        }
        else if (network.name == joining)
        {
            notes << word("network_note_connecting", "Connecting…");
        }
        else if (!network.saved.isEmpty())
        {
            notes << word("network_note_saved", "Saved");
        }
        if (network.access_point.isEmpty())
        {
            notes << word("network_note_away", "not in range");
        }
        const QString label = notes.isEmpty()
                                  ? network.name
                                  : QStringLiteral("%1 (%2)").arg(network.name, notes.join(QStringLiteral(", ")));
        auto* row = new QListWidgetItem(
            network.access_point.isEmpty() ? QIcon() : signal_icon(network.strength), label, network_list);
        row->setData(name_role, network.name);
        if (network.connected)
        {
            QFont font = row->font();
            font.setBold(true);
            row->setFont(font);
        }
        if (network.name == chosen_before)
        {
            network_list->setCurrentItem(row);
        }
    }
    showButtons();
}

void NetworkPane::showButtons()
{
    const Network* network = chosenNetwork();
    const Device* device = chosenDevice();
    const bool in_use =
        network != nullptr && network->connected && device != nullptr && device->state == activated_state;
    connect_button->setText(in_use ? word("network_disconnect", "Disconnect") : word("network_connect", "Connect"));
    connect_button->setEnabled(in_use || (network != nullptr && !network->access_point.isEmpty()));
    forget_button->setEnabled(network != nullptr && !network->saved.isEmpty());
    updateDetailsButton();
}

void NetworkPane::updateDetailsButton()
{
    const Device* device = chosenDevice();
    if (device == nullptr || !have_network_manager)
    {
        details_button->setEnabled(false);
        return;
    }
    if (!device->connection_uuid.isEmpty())
    {
        details_button->setEnabled(true);
        return;
    }
    if (device->wifi)
    {
        const Network* network = chosenNetwork();
        details_button->setEnabled(network != nullptr && !network->saved.isEmpty() &&
                                   saved_profiles.contains(network->saved) &&
                                   !saved_profiles[network->saved].uuid.isEmpty());
        return;
    }
    details_button->setEnabled(false);
}

void NetworkPane::openDetails()
{
    const Device* device = chosenDevice();
    if (device == nullptr)
    {
        return;
    }
    QString uuid = device->connection_uuid;
    QString name = device->connection_name;
    const bool connected = device->state == activated_state;
    if (uuid.isEmpty() && device->wifi)
    {
        const Network* network = chosenNetwork();
        if (network != nullptr && saved_profiles.contains(network->saved))
        {
            const SavedProfile& p = saved_profiles[network->saved];
            uuid = p.uuid;
            name = p.id;
        }
    }
    if (uuid.isEmpty())
    {
        return;
    }
    NetworkDetailsDialog dialog(uuid, name, device->interface_name, device->wifi, connected, this);
    if (dialog.exec() == QDialog::Accepted)
    {
        readAll();
        if (!reading_soon->isActive())
        {
            reading_soon->start();
        }
    }
}

void NetworkPane::toggleEthernetActive()
{
    const Device* device = chosenDevice();
    if (device == nullptr || device->wifi)
    {
        return;
    }
    if (device->state == activated_state)
    {
        disconnectDevice();
        return;
    }
    QStringList args;
    if (!device->connection_uuid.isEmpty())
    {
        args << QStringLiteral("connection") << QStringLiteral("up") << QStringLiteral("uuid")
             << device->connection_uuid;
    }
    else if (!device->interface_name.isEmpty())
    {
        args << QStringLiteral("device") << QStringLiteral("connect") << device->interface_name;
    }
    else
    {
        return;
    }

    toggle_active_button->setEnabled(false);
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, proc](int exitCode, QProcess::ExitStatus status) {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            proc->deleteLater();
            toggle_active_button->setEnabled(true);
            if (status != QProcess::NormalExit || exitCode != 0)
            {
                explain(err.isEmpty() ? QStringLiteral("Could not activate connection.") : err);
            }
            readAll();
        });
    proc->start(QStringLiteral("nmcli"), args);
}

void NetworkPane::renewDhcpLease()
{
    const Device* device = chosenDevice();
    if (device == nullptr || device->connection_uuid.isEmpty())
    {
        return;
    }
    renew_lease_button->setEnabled(false);
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, proc](int exitCode, QProcess::ExitStatus status) {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            proc->deleteLater();
            if (status != QProcess::NormalExit || exitCode != 0)
            {
                explain(err.isEmpty() ? QStringLiteral("Could not renew DHCP lease.") : err);
            }
            readAll();
        });
    proc->start(QStringLiteral("nmcli"),
                {QStringLiteral("connection"), QStringLiteral("up"), QStringLiteral("uuid"), device->connection_uuid});
}

void NetworkPane::addAndActivate(
    const QMap<QString, QVariantMap>& settings, const QString& device, const QString& point)
{
    activate("AddAndActivateConnection",
        {QVariant::fromValue(settings), QVariant::fromValue(QDBusObjectPath(device)),
            QVariant::fromValue(QDBusObjectPath(point.isEmpty() ? QStringLiteral("/") : point))});
}

void NetworkPane::startJoining(const QString& name, const QString& device_path)
{
    endJoining();
    ++join_number;
    join_failed = false;
    joining = name;
    joining_device = device_path;
    // Each state change is a signal of its own, so a join that fails at once
    // is heard too; reading the device's state could miss it.
    QDBusConnection::systemBus().connect(service_name, joining_device, device_interface, QStringLiteral("StateChanged"),
        this, SLOT(joiningDeviceChanged(uint, uint, uint)));
    tell(word("network_joining", "Connecting to “%1”…").arg(name));
}

void NetworkPane::activate(const char* method, const QVariantList& arguments)
{
    QDBusMessage message =
        QDBusMessage::createMethodCall(service_name, manager_path, manager_interface, QLatin1String(method));
    message.setArguments(arguments);
    auto* answer = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    const int number = join_number;
    connect(answer, &QDBusPendingCallWatcher::finished, this, [this, answer, number]() {
        answer->deleteLater();
        if (number != join_number)
        {
            return;
        }
        const QDBusMessage reply = answer->reply();
        // Refused (a password too short, say): no state change follows.
        if (reply.type() == QDBusMessage::ErrorMessage)
        {
            if (!joining.isEmpty())
            {
                joiningFailed();
            }
            return;
        }
        // AddAndActivateConnection answers with the connection it saved.
        if (reply.arguments().size() == 2)
        {
            const QString saved_now = qdbus_cast<QDBusObjectPath>(reply.arguments().first()).path();
            if (!joining.isEmpty())
            {
                joining_saved_now = saved_now;
            }
            else if (join_failed)
            {
                call_async(saved_now, connection_interface, "Delete");
            }
        }
    });
}

void NetworkPane::joiningDeviceChanged(uint now, uint before, uint reason)
{
    Q_UNUSED(before)
    Q_UNUSED(reason)
    if (joining.isEmpty())
    {
        return;
    }
    if (now == activated_state)
    {
        tell(word("network_joined", "Connected to “%1”.").arg(joining));
        endJoining();
    }
    else if (now == failed_state)
    {
        joiningFailed();
    }
}

void NetworkPane::joiningFailed()
{
    if (!joining_saved_now.isEmpty())
    {
        call_async(joining_saved_now, connection_interface, "Delete");
    }
    tell(word("network_join_failed", "Could not connect to “%1”. If it has a password, check it and try again.")
            .arg(joining));
    endJoining();
    join_failed = true;
}

void NetworkPane::endJoining()
{
    if (!joining_device.isEmpty())
    {
        QDBusConnection::systemBus().disconnect(service_name, joining_device, device_interface,
            QStringLiteral("StateChanged"), this, SLOT(joiningDeviceChanged(uint, uint, uint)));
    }
    joining.clear();
    joining_device.clear();
    joining_saved_now.clear();
}

void NetworkPane::connectChosen()
{
    const Network* chosen = chosenNetwork();
    const Device* device = chosenDevice();
    if (chosen == nullptr || device == nullptr || chosen->connected || chosen->access_point.isEmpty())
    {
        return;
    }
    const Network network = *chosen;
    // The list is read anew while the password is asked for, so the device is kept by its path.
    const QString device_path = device->path;
    if (network.enterprise && network.saved.isEmpty())
    {
        tell(word("network_enterprise", "“%1” signs in with a user name or a certificate. Set it up with "
                                        "NetworkManager's connection editor (nm-connection-editor).")
                .arg(network.name));
        return;
    }

    startJoining(network.name, device_path);
    if (!network.saved.isEmpty())
    {
        activate("ActivateConnection",
            {QVariant::fromValue(QDBusObjectPath(network.saved)), QVariant::fromValue(QDBusObjectPath(device_path)),
                QVariant::fromValue(QDBusObjectPath(network.access_point))});
        return;
    }

    // NetworkManager fills in the rest from the access point.
    ConnectionSettings settings;
    if (network.secured)
    {
        bool agreed = false;
        const QString password = QInputDialog::getText(this, word("network_title", "Network"),
            word("network_password_for", "The Wi-Fi network “%1” requires a password.").arg(network.name),
            QLineEdit::Password, QString(), &agreed);
        if (!agreed)
        {
            endJoining();
            tell(QString());
            return;
        }
        settings.insert(QStringLiteral("802-11-wireless-security"), QVariantMap{{QStringLiteral("psk"), password}});
    }
    addAndActivate(settings, device_path, network.access_point);
}

void NetworkPane::disconnectDevice()
{
    const Device* device = chosenDevice();
    if (device != nullptr)
    {
        call_async(device->path, device_interface, "Disconnect");
        tell(QString());
    }
}

void NetworkPane::forgetChosen()
{
    const Network* network = chosenNetwork();
    if (network == nullptr || network->saved.isEmpty())
    {
        return;
    }
    call_async(network->saved, connection_interface, "Delete");
    tell(word("network_forgotten",
        "“%1” is forgotten: its password is no longer kept, and the computer won't join it by itself.")
            .arg(network->name));
}

void NetworkPane::joinHidden()
{
    const Device* device = chosenDevice();
    if (device == nullptr)
    {
        return;
    }
    // The list is read anew while the dialog is open, so the device is kept by its path.
    const QString device_path = device->path;
    QDialog asking(this);
    asking.setWindowTitle(word("network_join_hidden", "Hidden Network…"));
    auto* name = new QLineEdit;
    auto* password = new QLineEdit;
    password->setEchoMode(QLineEdit::Password);
    password->setPlaceholderText(word("network_password_optional", "Leave empty for an open network"));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(word("network_join", "Join"));
    connect(buttons, &QDialogButtonBox::accepted, &asking, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &asking, &QDialog::reject);
    auto* form = new QFormLayout(&asking);
    form->addRow(new QLabel(word("network_join_hidden_intro",
        "A hidden network doesn't show up in the list. Enter its name, and its password if it has one.")));
    form->addRow(word("network_name", "Network Name:"), name);
    form->addRow(word("network_password", "Password:"), password);
    form->addRow(buttons);
    if (asking.exec() != QDialog::Accepted || name->text().isEmpty())
    {
        return;
    }

    // A hidden network does not announce itself, so everything is given.
    ConnectionSettings settings;
    settings.insert(QStringLiteral("connection"),
        QVariantMap{{QStringLiteral("type"), QStringLiteral("802-11-wireless")}, {QStringLiteral("id"), name->text()}});
    settings.insert(QStringLiteral("802-11-wireless"),
        QVariantMap{{QStringLiteral("ssid"), name->text().toUtf8()}, {QStringLiteral("hidden"), true}});
    if (!password->text().isEmpty())
    {
        settings.insert(QStringLiteral("802-11-wireless-security"),
            QVariantMap{
                {QStringLiteral("key-mgmt"), QStringLiteral("wpa-psk")}, {QStringLiteral("psk"), password->text()}});
    }
    // A failed try unsaves only the connection it saved, not one saved
    // before under the same name.
    startJoining(name->text(), device_path);
    addAndActivate(settings, device_path, QString());
}

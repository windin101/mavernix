#include "network-details-dialog.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "network-ip-utils.hpp"
#include "pane-parts.hpp"

namespace
{

constexpr int kTabTcpIp = 0;
constexpr int kTabDns = 1;
constexpr int kTabRoutes = 2;
constexpr int kTabProxies = 3;
constexpr int kTabHardware = 4;

constexpr int kDialogWidth = 656;
constexpr int kDialogHeight = 492;
constexpr int kSidebarWidth = 166;
constexpr int kDotSize = 10;

QString readSysfsLine(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return QString();
    }
    return QString::fromUtf8(file.readAll()).trimmed();
}

QIcon makeStatusDot(bool connected)
{
    QPixmap px(kDotSize * 2, kDotSize * 2);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor fill = connected ? QColor(0x3f, 0xb3, 0x3f) : QColor(0x9a, 0x9a, 0x9a);
    p.setPen(fill.darker(130));
    p.setBrush(fill);
    p.drawEllipse(QRectF(1, 1, kDotSize * 2 - 2, kDotSize * 2 - 2));
    return QIcon(px);
}

void splitAddressPrefix(const QString& value, QString& ipOut, int& prefixOut)
{
    const QString first = value.split(QLatin1Char(','), Qt::SkipEmptyParts).value(0).trimmed();
    const int slash = first.indexOf(QLatin1Char('/'));
    if (slash > 0)
    {
        ipOut = first.left(slash).trimmed();
        bool ok = false;
        const int parsed = first.mid(slash + 1).trimmed().toInt(&ok);
        prefixOut = ok ? parsed : -1;
    }
    else
    {
        ipOut = first;
        prefixOut = -1;
    }
}

bool isTruthyNm(const QString& value)
{
    const QString lower = value.trimmed().toLower();
    return lower == QLatin1String("yes") || lower == QLatin1String("true") || lower == QLatin1String("1");
}

QString firstValue(const QMap<QString, QStringList>& fields, const char* key)
{
    const auto it = fields.constFind(QLatin1String(key));
    if (it == fields.constEnd() || it.value().isEmpty())
    {
        return QString();
    }
    return it.value().first();
}

} // namespace

NetworkDetailsDialog::NetworkDetailsDialog(const QString& connectionUuid, const QString& connectionName,
    const QString& interfaceName, bool isWifi, bool isConnected, QWidget* parent)
    : QDialog(parent),
      connection_uuid(connectionUuid),
      connection_name(connectionName),
      interface_name(interfaceName),
      is_wifi(isWifi),
      is_connected(isConnected)
{
    setWindowTitle(connectionName.isEmpty() ? QStringLiteral("Network Details") : connectionName);
    setModal(true);
    setMinimumSize(kDialogWidth, kDialogHeight);
    resize(kDialogWidth, kDialogHeight);

    pages = new QStackedWidget;
    pages->addWidget(buildTcpIpTab());
    pages->addWidget(buildDnsTab());
    pages->addWidget(buildRoutesTab());
    pages->addWidget(buildProxiesTab());
    pages->addWidget(buildHardwareTab());

    auto* body = new QHBoxLayout;
    body->setSpacing(12);
    body->addWidget(buildSidebar());
    body->addWidget(pages, 1);

    delete_button = new QPushButton(
        is_wifi ? QStringLiteral("Forget This Network…") : QStringLiteral("Delete Profile…"));
    connect(delete_button, &QPushButton::clicked, this, &NetworkDetailsDialog::deleteProfile);

    error_label = new QLabel;
    error_label->setWordWrap(true);
    error_label->setFont(scaled_font(error_label->font(), small_words_scale));

    cancel_button = new QPushButton(QStringLiteral("Cancel"));
    ok_button = new QPushButton(QStringLiteral("OK"));
    ok_button->setDefault(true);
    connect(cancel_button, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok_button, &QPushButton::clicked, this, &NetworkDetailsDialog::applyChanges);

    auto* footer = new QHBoxLayout;
    footer->setSpacing(8);
    footer->addWidget(delete_button);
    footer->addWidget(error_label, 1);
    footer->addWidget(cancel_button);
    footer->addWidget(ok_button);

    auto* separator = new QFrame;
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 12);
    root->setSpacing(10);
    root->addLayout(body, 1);
    root->addWidget(separator);
    root->addLayout(footer);

    connect(sidebar_list, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
    sidebar_list->setCurrentRow(kTabTcpIp);

    loadHardwareSysfs();
    loadConnection();
}

QWidget* NetworkDetailsDialog::buildSidebar()
{
    auto* frame = new QFrame;
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setFixedWidth(kSidebarWidth);

    auto* icon_label = new QLabel;
    const QIcon icon = QIcon::fromTheme(
        is_wifi ? QStringLiteral("network-wireless") : QStringLiteral("network-wired"),
        QIcon::fromTheme(QStringLiteral("preferences-system-network")));
    icon_label->setPixmap(icon.pixmap(28, 28));

    auto* title_label = new QLabel;
    QFont bold = title_label->font();
    bold.setBold(true);
    title_label->setFont(bold);
    const QString display_name = connection_name.isEmpty() ? interface_name : connection_name;
    title_label->setText(title_label->fontMetrics().elidedText(display_name, Qt::ElideRight, kSidebarWidth - 62));
    title_label->setToolTip(display_name);

    auto* dot_label = new QLabel;
    dot_label->setPixmap(makeStatusDot(is_connected).pixmap(kDotSize, kDotSize));
    auto* state_label = new QLabel(is_connected ? QStringLiteral("Connected") : QStringLiteral("Not Connected"));
    state_label->setFont(scaled_font(state_label->font(), small_words_scale));

    auto* status_line = new QHBoxLayout;
    status_line->setSpacing(4);
    status_line->setContentsMargins(0, 0, 0, 0);
    status_line->addWidget(dot_label);
    status_line->addWidget(state_label);
    status_line->addStretch();

    auto* title_col = new QVBoxLayout;
    title_col->setSpacing(2);
    title_col->setContentsMargins(0, 0, 0, 0);
    title_col->addWidget(title_label);
    title_col->addLayout(status_line);

    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(icon_label);
    header->addLayout(title_col, 1);

    sidebar_list = new QListWidget;
    sidebar_list->setFrameShape(QFrame::NoFrame);
    sidebar_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebar_list->setSpacing(2);
    sidebar_list->addItems({
        QStringLiteral("TCP/IP"),
        QStringLiteral("DNS"),
        QStringLiteral("Routes"),
        QStringLiteral("Proxies"),
        QStringLiteral("Hardware"),
    });

    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(10);
    layout->addLayout(header);
    layout->addWidget(sidebar_list, 1);
    return frame;
}

QWidget* NetworkDetailsDialog::buildTcpIpTab()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(10);

    ipv4_mode_combo = new QComboBox;
    ipv4_mode_combo->addItem(QStringLiteral("Using DHCP"), QStringLiteral("auto"));
    ipv4_mode_combo->addItem(QStringLiteral("Using DHCP with Manual Address"), QStringLiteral("auto-manual"));
    ipv4_mode_combo->addItem(QStringLiteral("Manually"), QStringLiteral("manual"));
    ipv4_mode_combo->addItem(QStringLiteral("Link-Local Only"), QStringLiteral("link-local"));
    ipv4_mode_combo->addItem(QStringLiteral("Off"), QStringLiteral("disabled"));
    connect(ipv4_mode_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        &NetworkDetailsDialog::updateIpv4ModeFields);

    ipv4_address_edit = new QLineEdit;
    ipv4_address_edit->setPlaceholderText(QStringLiteral("e.g. 192.168.0.50"));
    ipv4_mask_edit = new QLineEdit;
    ipv4_mask_edit->setPlaceholderText(QStringLiteral("e.g. 255.255.255.0 or /24"));
    ipv4_router_edit = new QLineEdit;
    ipv4_router_edit->setPlaceholderText(QStringLiteral("e.g. 192.168.0.1"));

    connect(ipv4_address_edit, &QLineEdit::textEdited, this, [this](const QString& text) {
        const QString mode = ipv4_mode_combo->currentData().toString();
        if (mode == QLatin1String("manual") || mode == QLatin1String("auto-manual"))
        {
            manual_ip4_address = text;
        }
    });
    connect(ipv4_mask_edit, &QLineEdit::textEdited, this, [this](const QString& text) {
        const QString mode = ipv4_mode_combo->currentData().toString();
        if (mode == QLatin1String("manual") || mode == QLatin1String("auto-manual"))
        {
            manual_ip4_mask = text;
        }
    });
    connect(ipv4_router_edit, &QLineEdit::textEdited, this, [this](const QString& text) {
        if (ipv4_mode_combo->currentData().toString() == QLatin1String("manual"))
        {
            manual_ip4_gateway = text;
        }
    });

    renew_lease_button = new QPushButton(QStringLiteral("Renew DHCP Lease"));
    connect(renew_lease_button, &QPushButton::clicked, this, &NetworkDetailsDialog::renewDhcpLease);

    dhcp_client_id_edit = new QLineEdit;
    dhcp_client_id_edit->setPlaceholderText(QStringLiteral("Optional"));

    auto* ipv4_form = new QFormLayout;
    ipv4_form->setLabelAlignment(Qt::AlignRight);
    ipv4_form->setSpacing(8);
    ipv4_form->addRow(QStringLiteral("Configure IPv4:"), ipv4_mode_combo);
    ipv4_form->addRow(QStringLiteral("IP Address:"), ipv4_address_edit);
    ipv4_form->addRow(QStringLiteral("Subnet Mask:"), ipv4_mask_edit);
    ipv4_form->addRow(QStringLiteral("Router:"), ipv4_router_edit);
    ipv4_form->addRow(QStringLiteral("DHCP Lease:"), renew_lease_button);
    ipv4_form->addRow(QStringLiteral("DHCP Client ID:"), dhcp_client_id_edit);

    auto* divider = new QFrame;
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Sunken);

    ipv6_mode_combo = new QComboBox;
    ipv6_mode_combo->addItem(QStringLiteral("Automatically"), QStringLiteral("auto"));
    ipv6_mode_combo->addItem(QStringLiteral("Manually"), QStringLiteral("manual"));
    ipv6_mode_combo->addItem(QStringLiteral("Link-Local Only"), QStringLiteral("link-local"));
    ipv6_mode_combo->addItem(QStringLiteral("Off"), QStringLiteral("disabled"));
    connect(ipv6_mode_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        &NetworkDetailsDialog::updateIpv6ModeFields);

    ipv6_address_edit = new QLineEdit;
    ipv6_address_edit->setPlaceholderText(QStringLiteral("e.g. fd00::10"));
    ipv6_prefix_spin = new QSpinBox;
    ipv6_prefix_spin->setRange(1, 128);
    ipv6_prefix_spin->setValue(64);
    ipv6_router_edit = new QLineEdit;
    ipv6_router_edit->setPlaceholderText(QStringLiteral("Optional"));

    connect(ipv6_address_edit, &QLineEdit::textEdited, this, [this](const QString& text) {
        if (ipv6_mode_combo->currentData().toString() == QLatin1String("manual"))
        {
            manual_ip6_address = text;
        }
    });
    connect(ipv6_prefix_spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
        if (ipv6_mode_combo->currentData().toString() == QLatin1String("manual"))
        {
            manual_ip6_prefix = val;
        }
    });
    connect(ipv6_router_edit, &QLineEdit::textEdited, this, [this](const QString& text) {
        if (ipv6_mode_combo->currentData().toString() == QLatin1String("manual"))
        {
            manual_ip6_gateway = text;
        }
    });

    auto* ipv6_form = new QFormLayout;
    ipv6_form->setLabelAlignment(Qt::AlignRight);
    ipv6_form->setSpacing(8);
    ipv6_form->addRow(QStringLiteral("Configure IPv6:"), ipv6_mode_combo);
    ipv6_form->addRow(QStringLiteral("IPv6 Address:"), ipv6_address_edit);
    ipv6_form->addRow(QStringLiteral("Prefix Length:"), ipv6_prefix_spin);
    ipv6_form->addRow(QStringLiteral("Router:"), ipv6_router_edit);

    layout->addLayout(ipv4_form);
    layout->addWidget(divider);
    layout->addLayout(ipv6_form);
    layout->addStretch();
    return page;
}

QWidget* NetworkDetailsDialog::buildDnsTab()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(8);

    auto* dns_heading = new QLabel(QStringLiteral("DNS Servers:"));
    dns_servers_list = new QListWidget;
    dns_servers_list->setFixedHeight(112);
    connect(dns_servers_list, &QListWidget::currentRowChanged, this, &NetworkDetailsDialog::updateDnsButtons);

    auto* dns_add = new QPushButton(QStringLiteral("+"));
    dns_add->setFixedWidth(32);
    dns_remove_button = new QPushButton(QStringLiteral("−"));
    dns_remove_button->setFixedWidth(32);
    connect(dns_add, &QPushButton::clicked, this, &NetworkDetailsDialog::addDnsServer);
    connect(dns_remove_button, &QPushButton::clicked, this, &NetworkDetailsDialog::removeDnsServer);

    auto* dns_buttons = new QHBoxLayout;
    dns_buttons->addWidget(dns_add);
    dns_buttons->addWidget(dns_remove_button);
    dns_buttons->addStretch();

    active_dns_hint = new QLabel;
    active_dns_hint->setWordWrap(true);
    active_dns_hint->setFont(scaled_font(active_dns_hint->font(), small_words_scale));
    active_dns_hint->setStyleSheet(QStringLiteral("color: palette(placeholderText); font-style: italic;"));

    ignore_auto_dns_check = new QCheckBox(QStringLiteral("Ignore automatic DNS servers from DHCP"));

    auto* domains_heading = new QLabel(QStringLiteral("Search Domains:"));
    search_domains_list = new QListWidget;
    search_domains_list->setFixedHeight(92);
    connect(search_domains_list, &QListWidget::currentRowChanged, this, &NetworkDetailsDialog::updateDnsButtons);

    auto* domain_add = new QPushButton(QStringLiteral("+"));
    domain_add->setFixedWidth(32);
    domain_remove_button = new QPushButton(QStringLiteral("−"));
    domain_remove_button->setFixedWidth(32);
    connect(domain_add, &QPushButton::clicked, this, &NetworkDetailsDialog::addSearchDomain);
    connect(domain_remove_button, &QPushButton::clicked, this, &NetworkDetailsDialog::removeSearchDomain);

    auto* domain_buttons = new QHBoxLayout;
    domain_buttons->addWidget(domain_add);
    domain_buttons->addWidget(domain_remove_button);
    domain_buttons->addStretch();

    active_domains_hint = new QLabel;
    active_domains_hint->setWordWrap(true);
    active_domains_hint->setFont(scaled_font(active_domains_hint->font(), small_words_scale));
    active_domains_hint->setStyleSheet(QStringLiteral("color: palette(placeholderText); font-style: italic;"));

    layout->addWidget(dns_heading);
    layout->addWidget(dns_servers_list);
    layout->addLayout(dns_buttons);
    layout->addWidget(active_dns_hint);
    layout->addWidget(ignore_auto_dns_check);
    layout->addSpacing(6);
    layout->addWidget(domains_heading);
    layout->addWidget(search_domains_list);
    layout->addLayout(domain_buttons);
    layout->addWidget(active_domains_hint);
    layout->addStretch();
    return page;
}

QWidget* NetworkDetailsDialog::buildRoutesTab()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(8);

    auto* heading = new QLabel(QStringLiteral("Static IPv4 Routes:"));
    routes_table = new QTableWidget(0, 3);
    routes_table->setHorizontalHeaderLabels({
        QStringLiteral("Destination (CIDR)"),
        QStringLiteral("Gateway"),
        QStringLiteral("Metric"),
    });
    routes_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    routes_table->setSelectionMode(QAbstractItemView::SingleSelection);
    routes_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    routes_table->verticalHeader()->setVisible(false);
    routes_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    routes_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    routes_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    connect(routes_table, &QTableWidget::itemSelectionChanged, this, &NetworkDetailsDialog::updateRouteButtons);

    auto* add_btn = new QPushButton(QStringLiteral("+"));
    add_btn->setFixedWidth(32);
    route_remove_button = new QPushButton(QStringLiteral("−"));
    route_remove_button->setFixedWidth(32);
    connect(add_btn, &QPushButton::clicked, this, &NetworkDetailsDialog::addStaticRoute);
    connect(route_remove_button, &QPushButton::clicked, this, &NetworkDetailsDialog::removeStaticRoute);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(add_btn);
    buttons->addWidget(route_remove_button);
    buttons->addStretch();

    never_default_check =
        new QCheckBox(QStringLiteral("Use this connection only for resources on its network"));

    layout->addWidget(heading);
    layout->addWidget(routes_table, 1);
    layout->addLayout(buttons);
    layout->addWidget(never_default_check);
    return page;
}

QWidget* NetworkDetailsDialog::buildProxiesTab()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(10);

    proxy_method_combo = new QComboBox;
    proxy_method_combo->addItem(QStringLiteral("None"), QStringLiteral("none"));
    proxy_method_combo->addItem(QStringLiteral("Automatic Proxy Configuration (PAC)"), QStringLiteral("auto"));
    connect(proxy_method_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        &NetworkDetailsDialog::updateProxyFields);

    pac_url_edit = new QLineEdit;
    pac_url_edit->setPlaceholderText(QStringLiteral("http://proxy.example.com/proxy.pac"));

    proxy_browser_only_check =
        new QCheckBox(QStringLiteral("Use this proxy configuration for browsers only"));

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    form->setSpacing(8);
    form->addRow(QStringLiteral("Proxy Configuration:"), proxy_method_combo);
    form->addRow(QStringLiteral("PAC URL:"), pac_url_edit);
    form->addRow(QString(), proxy_browser_only_check);

    auto* note = new QLabel(QStringLiteral(
        "NetworkManager stores automatic PAC proxy settings per connection. "
        "Manual HTTP/HTTPS/SOCKS proxies on Linux are configured per application or via environment variables."));
    note->setWordWrap(true);
    note->setFont(scaled_font(note->font(), small_words_scale));
    note->setStyleSheet(QStringLiteral("color: palette(placeholderText);"));

    layout->addLayout(form);
    layout->addWidget(note);
    layout->addStretch();
    return page;
}

QWidget* NetworkDetailsDialog::buildHardwareTab()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(10);

    hw_interface_label = new QLabel;
    hw_interface_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    hw_mac_label = new QLabel;
    hw_mac_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    hw_speed_label = new QLabel;

    cloned_mac_edit = new QLineEdit;
    cloned_mac_edit->setPlaceholderText(
        QStringLiteral("Default (permanent, preserve, random, stable, or XX:XX:XX:XX:XX:XX)"));

    mtu_combo = new QComboBox;
    mtu_combo->addItem(QStringLiteral("Automatic"), QStringLiteral("auto"));
    mtu_combo->addItem(QStringLiteral("Standard (1500)"), QStringLiteral("1500"));
    mtu_combo->addItem(QStringLiteral("Jumbo (9000)"), QStringLiteral("9000"));
    mtu_combo->addItem(QStringLiteral("Custom…"), QStringLiteral("custom"));
    connect(mtu_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        &NetworkDetailsDialog::updateMtuFields);

    mtu_custom_spin = new QSpinBox;
    mtu_custom_spin->setRange(576, 9216);
    mtu_custom_spin->setValue(1500);

    auto* mtu_row = new QHBoxLayout;
    mtu_row->setSpacing(8);
    mtu_row->addWidget(mtu_combo);
    mtu_row->addWidget(mtu_custom_spin);
    mtu_row->addStretch();

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    form->setSpacing(8);
    form->addRow(QStringLiteral("Interface:"), hw_interface_label);
    form->addRow(QStringLiteral("MAC Address:"), hw_mac_label);
    form->addRow(QStringLiteral("Link Speed:"), hw_speed_label);
    form->addRow(QStringLiteral("Cloned MAC Address:"), cloned_mac_edit);
    form->addRow(QStringLiteral("MTU:"), mtu_row);

    layout->addLayout(form);
    layout->addStretch();
    return page;
}

void NetworkDetailsDialog::loadHardwareSysfs()
{
    hw_interface_label->setText(interface_name.isEmpty() ? QStringLiteral("—") : interface_name);
    if (interface_name.isEmpty() || interface_name.contains(QLatin1Char('/')) ||
        interface_name.contains(QStringLiteral("..")))
    {
        hw_mac_label->setText(QStringLiteral("—"));
        hw_speed_label->setText(QStringLiteral("Unavailable"));
        return;
    }

    const QString base = QStringLiteral("/sys/class/net/") + interface_name;
    const QString mac = readSysfsLine(base + QStringLiteral("/address"));
    hw_mac_label->setText(mac.isEmpty() ? QStringLiteral("—") : mac);

    if (is_wifi)
    {
        hw_speed_label->setText(QStringLiteral("Managed by Wi-Fi"));
        return;
    }

    const QString speed_str = readSysfsLine(base + QStringLiteral("/speed"));
    bool ok = false;
    const int speed_mbps = speed_str.toInt(&ok);
    if (ok && speed_mbps > 0)
    {
        const QString duplex = readSysfsLine(base + QStringLiteral("/duplex"));
        hw_speed_label->setText(duplex.isEmpty()
                                    ? QStringLiteral("%1 Mb/s").arg(speed_mbps)
                                    : QStringLiteral("%1 Mb/s (%2 duplex)").arg(speed_mbps).arg(duplex));
    }
    else
    {
        hw_speed_label->setText(QStringLiteral("Unavailable"));
    }
}

void NetworkDetailsDialog::loadConnection()
{
    if (connection_uuid.isEmpty())
    {
        showError(kTabTcpIp, QStringLiteral("No NetworkManager connection profile found for this device."));
        ok_button->setEnabled(false);
        delete_button->setEnabled(false);
        return;
    }

    const QString fields_arg = QStringLiteral(
        "ipv4.method,ipv4.addresses,ipv4.gateway,ipv4.dns,ipv4.dns-search,ipv4.ignore-auto-dns,"
        "ipv4.dhcp-client-id,ipv4.routes,ipv4.never-default,"
        "ipv6.method,ipv6.addresses,ipv6.gateway,ipv6.dns,ipv6.ignore-auto-dns,"
        "proxy.method,proxy.pac-url,proxy.browser-only,"
        "802-3-ethernet.mtu,802-3-ethernet.cloned-mac-address,"
        "802-11-wireless.mtu,802-11-wireless.cloned-mac-address,"
        "IP4.ADDRESS,IP4.GATEWAY,IP4.DNS,IP4.DOMAIN,IP6.ADDRESS,IP6.GATEWAY");

    QProcess proc;
    proc.start(QStringLiteral("nmcli"), {QStringLiteral("-t"), QStringLiteral("-f"), fields_arg,
                                            QStringLiteral("connection"), QStringLiteral("show"),
                                            QStringLiteral("uuid"), connection_uuid});
    if (!proc.waitForFinished(3000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
    {
        const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        showError(kTabTcpIp, err.isEmpty() ? QStringLiteral("Could not load connection details via nmcli.") : err);
        return;
    }

    const QMap<QString, QStringList> fields =
        NetworkIpUtils::parseNmcliTerseFields(QString::fromUtf8(proc.readAllStandardOutput()));

    // Runtime IPv4 values.
    int active_v4_prefix = -1;
    splitAddressPrefix(firstValue(fields, "IP4.ADDRESS"), active_ip4_address, active_v4_prefix);
    active_ip4_mask = active_v4_prefix >= 0 ? NetworkIpUtils::prefixToSubnetMask(active_v4_prefix) : QString();
    active_ip4_gateway = firstValue(fields, "IP4.GATEWAY");

    // Configured IPv4 values.
    const QString cfg_v4_addr = firstValue(fields, "ipv4.addresses");
    int cfg_v4_prefix = -1;
    splitAddressPrefix(cfg_v4_addr, manual_ip4_address, cfg_v4_prefix);
    manual_ip4_mask = cfg_v4_prefix >= 0 ? NetworkIpUtils::prefixToSubnetMask(cfg_v4_prefix) : QString();
    manual_ip4_gateway = firstValue(fields, "ipv4.gateway");

    const QString v4_method_raw = firstValue(fields, "ipv4.method");
    QString v4_mode = QStringLiteral("auto");
    if (v4_method_raw == QLatin1String("auto") && !cfg_v4_addr.isEmpty())
    {
        v4_mode = QStringLiteral("auto-manual");
    }
    else if (v4_method_raw == QLatin1String("manual") || v4_method_raw == QLatin1String("link-local") ||
             v4_method_raw == QLatin1String("disabled"))
    {
        v4_mode = v4_method_raw;
    }
    {
        const QSignalBlocker block(ipv4_mode_combo);
        const int idx = ipv4_mode_combo->findData(v4_mode);
        ipv4_mode_combo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    dhcp_client_id_edit->setText(firstValue(fields, "ipv4.dhcp-client-id"));
    updateIpv4ModeFields();

    // Runtime IPv6 values (prefer first non-link-local address).
    const QStringList active_v6_list = fields.value(QStringLiteral("IP6.ADDRESS"));
    QString chosen_active_v6 = active_v6_list.value(0);
    for (const QString& candidate : active_v6_list)
    {
        if (!candidate.startsWith(QLatin1String("fe80:"), Qt::CaseInsensitive))
        {
            chosen_active_v6 = candidate;
            break;
        }
    }
    int parsed_active_v6_prefix = -1;
    splitAddressPrefix(chosen_active_v6, active_ip6_address, parsed_active_v6_prefix);
    active_ip6_prefix = (parsed_active_v6_prefix >= 1 && parsed_active_v6_prefix <= 128) ? parsed_active_v6_prefix : 64;
    active_ip6_gateway = firstValue(fields, "IP6.GATEWAY");

    // Configured IPv6 values.
    const QString cfg_v6_addr = firstValue(fields, "ipv6.addresses");
    int parsed_cfg_v6_prefix = -1;
    splitAddressPrefix(cfg_v6_addr, manual_ip6_address, parsed_cfg_v6_prefix);
    manual_ip6_prefix = (parsed_cfg_v6_prefix >= 1 && parsed_cfg_v6_prefix <= 128) ? parsed_cfg_v6_prefix : 64;
    manual_ip6_gateway = firstValue(fields, "ipv6.gateway");

    const QString v6_method_raw = firstValue(fields, "ipv6.method");
    QString v6_mode = QStringLiteral("auto");
    if (v6_method_raw == QLatin1String("disabled") || v6_method_raw == QLatin1String("ignore"))
    {
        v6_mode = QStringLiteral("disabled");
    }
    else if (v6_method_raw == QLatin1String("manual") || v6_method_raw == QLatin1String("link-local"))
    {
        v6_mode = v6_method_raw;
    }
    {
        const QSignalBlocker block(ipv6_mode_combo);
        const int idx = ipv6_mode_combo->findData(v6_mode);
        ipv6_mode_combo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    updateIpv6ModeFields();

    // DNS tab.
    dns_servers_list->clear();
    QStringList configured_dns;
    configured_dns << NetworkIpUtils::splitCsvTrimmed(firstValue(fields, "ipv4.dns"));
    configured_dns << NetworkIpUtils::splitCsvTrimmed(firstValue(fields, "ipv6.dns"));
    for (const QString& server : configured_dns)
    {
        if (dns_servers_list->findItems(server, Qt::MatchFixedString).isEmpty())
        {
            dns_servers_list->addItem(server);
        }
    }
    active_dns_servers = fields.value(QStringLiteral("IP4.DNS"));
    if (configured_dns.isEmpty() && !active_dns_servers.isEmpty())
    {
        active_dns_hint->setText(
            QStringLiteral("Current automatic DNS: %1").arg(active_dns_servers.join(QStringLiteral(", "))));
        active_dns_hint->show();
    }
    else
    {
        active_dns_hint->clear();
        active_dns_hint->hide();
    }

    ignore_auto_dns_check->setChecked(isTruthyNm(firstValue(fields, "ipv4.ignore-auto-dns")) ||
                                      isTruthyNm(firstValue(fields, "ipv6.ignore-auto-dns")));

    search_domains_list->clear();
    const QStringList configured_domains = NetworkIpUtils::splitCsvTrimmed(firstValue(fields, "ipv4.dns-search"));
    for (const QString& domain : configured_domains)
    {
        search_domains_list->addItem(domain);
    }
    active_search_domains = fields.value(QStringLiteral("IP4.DOMAIN"));
    if (configured_domains.isEmpty() && !active_search_domains.isEmpty())
    {
        active_domains_hint->setText(
            QStringLiteral("Current automatic domain: %1").arg(active_search_domains.join(QStringLiteral(", "))));
        active_domains_hint->show();
    }
    else
    {
        active_domains_hint->clear();
        active_domains_hint->hide();
    }
    updateDnsButtons();

    // Routes tab.
    routes_table->setRowCount(0);
    const QList<NetworkIpUtils::StaticRoute> routes =
        NetworkIpUtils::parseNmcliRoutes(fields.value(QStringLiteral("ipv4.routes")));
    for (const auto& route : routes)
    {
        const int row = routes_table->rowCount();
        routes_table->insertRow(row);
        routes_table->setItem(row, 0, new QTableWidgetItem(route.destination));
        routes_table->setItem(row, 1, new QTableWidgetItem(route.gateway));
        routes_table->setItem(row, 2, new QTableWidgetItem(route.metric));
    }
    never_default_check->setChecked(isTruthyNm(firstValue(fields, "ipv4.never-default")));
    updateRouteButtons();

    // Proxies tab.
    const QString proxy_method = firstValue(fields, "proxy.method");
    {
        const QSignalBlocker block(proxy_method_combo);
        const int idx = proxy_method_combo->findData(proxy_method == QLatin1String("auto") ? QStringLiteral("auto")
                                                                                           : QStringLiteral("none"));
        proxy_method_combo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    pac_url_edit->setText(firstValue(fields, "proxy.pac-url"));
    proxy_browser_only_check->setChecked(isTruthyNm(firstValue(fields, "proxy.browser-only")));
    updateProxyFields();

    // Hardware tab.
    const QString link_section = is_wifi ? QStringLiteral("802-11-wireless") : QStringLiteral("802-3-ethernet");
    cloned_mac_edit->setText(fields.value(link_section + QStringLiteral(".cloned-mac-address")).value(0));
    const QString mtu_raw = fields.value(link_section + QStringLiteral(".mtu")).value(0).trimmed();
    {
        const QSignalBlocker block(mtu_combo);
        if (mtu_raw.isEmpty() || mtu_raw == QLatin1String("auto") || mtu_raw == QLatin1String("0"))
        {
            mtu_combo->setCurrentIndex(mtu_combo->findData(QStringLiteral("auto")));
        }
        else if (mtu_raw == QLatin1String("1500") || mtu_raw == QLatin1String("9000"))
        {
            mtu_combo->setCurrentIndex(mtu_combo->findData(mtu_raw));
        }
        else
        {
            bool ok = false;
            const int mtu_val = mtu_raw.toInt(&ok);
            if (ok && mtu_val >= 576 && mtu_val <= 9216)
            {
                mtu_combo->setCurrentIndex(mtu_combo->findData(QStringLiteral("custom")));
                mtu_custom_spin->setValue(mtu_val);
            }
            else
            {
                mtu_combo->setCurrentIndex(mtu_combo->findData(QStringLiteral("auto")));
            }
        }
    }
    updateMtuFields();
}

void NetworkDetailsDialog::updateIpv4ModeFields()
{
    const QString mode = ipv4_mode_combo->currentData().toString();
    const bool editable_ip = (mode == QLatin1String("manual") || mode == QLatin1String("auto-manual"));
    const bool editable_gw = (mode == QLatin1String("manual"));
    const bool is_disabled = (mode == QLatin1String("disabled"));
    const bool is_dhcp = (mode == QLatin1String("auto") || mode == QLatin1String("auto-manual"));

    ipv4_address_edit->setReadOnly(!editable_ip);
    ipv4_address_edit->setEnabled(!is_disabled);
    ipv4_mask_edit->setReadOnly(!editable_ip);
    ipv4_mask_edit->setEnabled(!is_disabled);
    ipv4_router_edit->setReadOnly(!editable_gw);
    ipv4_router_edit->setEnabled(editable_gw || is_dhcp);

    if (is_disabled)
    {
        ipv4_address_edit->clear();
        ipv4_mask_edit->clear();
        ipv4_router_edit->clear();
    }
    else if (editable_ip)
    {
        ipv4_address_edit->setText(manual_ip4_address);
        ipv4_mask_edit->setText(manual_ip4_mask);
        ipv4_router_edit->setText(editable_gw ? manual_ip4_gateway : active_ip4_gateway);
    }
    else
    {
        ipv4_address_edit->setText(active_ip4_address);
        ipv4_mask_edit->setText(active_ip4_mask);
        ipv4_router_edit->setText(mode == QLatin1String("link-local") ? QString() : active_ip4_gateway);
    }

    renew_lease_button->setEnabled(is_connected && is_dhcp);
    dhcp_client_id_edit->setEnabled(is_dhcp);
}

void NetworkDetailsDialog::updateIpv6ModeFields()
{
    const QString mode = ipv6_mode_combo->currentData().toString();
    const bool editable = (mode == QLatin1String("manual"));
    const bool is_disabled = (mode == QLatin1String("disabled"));

    ipv6_address_edit->setReadOnly(!editable);
    ipv6_address_edit->setEnabled(!is_disabled);
    ipv6_prefix_spin->setEnabled(editable);
    ipv6_router_edit->setReadOnly(!editable);
    ipv6_router_edit->setEnabled(!is_disabled);

    if (is_disabled)
    {
        ipv6_address_edit->clear();
        ipv6_router_edit->clear();
        const QSignalBlocker block(ipv6_prefix_spin);
        ipv6_prefix_spin->setValue(64);
    }
    else if (editable)
    {
        ipv6_address_edit->setText(manual_ip6_address);
        {
            const QSignalBlocker block(ipv6_prefix_spin);
            ipv6_prefix_spin->setValue(manual_ip6_prefix);
        }
        ipv6_router_edit->setText(manual_ip6_gateway);
    }
    else
    {
        ipv6_address_edit->setText(active_ip6_address);
        {
            const QSignalBlocker block(ipv6_prefix_spin);
            ipv6_prefix_spin->setValue(active_ip6_prefix);
        }
        ipv6_router_edit->setText(mode == QLatin1String("link-local") ? QString() : active_ip6_gateway);
    }
}

void NetworkDetailsDialog::updateProxyFields()
{
    const bool is_auto = (proxy_method_combo->currentData().toString() == QLatin1String("auto"));
    pac_url_edit->setEnabled(is_auto);
    proxy_browser_only_check->setEnabled(is_auto);
}

void NetworkDetailsDialog::updateMtuFields()
{
    const bool is_custom = (mtu_combo->currentData().toString() == QLatin1String("custom"));
    mtu_custom_spin->setVisible(is_custom);
    mtu_custom_spin->setEnabled(is_custom);
}

void NetworkDetailsDialog::updateDnsButtons()
{
    dns_remove_button->setEnabled(dns_servers_list->currentRow() >= 0);
    domain_remove_button->setEnabled(search_domains_list->currentRow() >= 0);
}

void NetworkDetailsDialog::updateRouteButtons()
{
    route_remove_button->setEnabled(routes_table->currentRow() >= 0);
}

void NetworkDetailsDialog::addDnsServer()
{
    clearError();
    bool ok = false;
    const QString raw =
        QInputDialog::getText(this, QStringLiteral("Add DNS Server"),
            QStringLiteral("Enter an IPv4 or IPv6 DNS server address:"), QLineEdit::Normal, QString(), &ok)
            .trimmed();
    if (!ok || raw.isEmpty())
    {
        return;
    }
    if (!NetworkIpUtils::isValidIpv4(raw) && !NetworkIpUtils::isValidIpv6(raw))
    {
        showError(kTabDns, QStringLiteral("“%1” is not a valid IPv4 or IPv6 address.").arg(raw));
        return;
    }
    if (!dns_servers_list->findItems(raw, Qt::MatchFixedString).isEmpty())
    {
        showError(kTabDns, QStringLiteral("DNS server “%1” is already in the list.").arg(raw));
        return;
    }
    dns_servers_list->addItem(raw);
    active_dns_hint->hide();
    updateDnsButtons();
}

void NetworkDetailsDialog::removeDnsServer()
{
    delete dns_servers_list->takeItem(dns_servers_list->currentRow());
    if (dns_servers_list->count() == 0 && !active_dns_servers.isEmpty())
    {
        active_dns_hint->setText(
            QStringLiteral("Current automatic DNS: %1").arg(active_dns_servers.join(QStringLiteral(", "))));
        active_dns_hint->show();
    }
    updateDnsButtons();
}

void NetworkDetailsDialog::addSearchDomain()
{
    clearError();
    bool ok = false;
    const QString raw =
        QInputDialog::getText(this, QStringLiteral("Add Search Domain"),
            QStringLiteral("Enter a DNS search domain (e.g. lan or example.com):"), QLineEdit::Normal, QString(), &ok)
            .trimmed();
    if (!ok || raw.isEmpty())
    {
        return;
    }
    if (raw.contains(QLatin1Char(' ')) || raw.contains(QLatin1Char(',')))
    {
        showError(kTabDns, QStringLiteral("Search domain cannot contain spaces or commas."));
        return;
    }
    if (!search_domains_list->findItems(raw, Qt::MatchFixedString).isEmpty())
    {
        return;
    }
    search_domains_list->addItem(raw);
    active_domains_hint->hide();
    updateDnsButtons();
}

void NetworkDetailsDialog::removeSearchDomain()
{
    delete search_domains_list->takeItem(search_domains_list->currentRow());
    if (search_domains_list->count() == 0 && !active_search_domains.isEmpty())
    {
        active_domains_hint->setText(
            QStringLiteral("Current automatic domain: %1").arg(active_search_domains.join(QStringLiteral(", "))));
        active_domains_hint->show();
    }
    updateDnsButtons();
}

void NetworkDetailsDialog::addStaticRoute()
{
    clearError();
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Add Static Route"));

    auto* dest_edit = new QLineEdit;
    dest_edit->setPlaceholderText(QStringLiteral("e.g. 10.20.0.0/16"));
    auto* gw_edit = new QLineEdit;
    gw_edit->setPlaceholderText(QStringLiteral("e.g. 192.168.0.1"));
    auto* metric_edit = new QLineEdit;
    metric_edit->setPlaceholderText(QStringLiteral("Optional (e.g. 100)"));

    auto* inline_err = new QLabel;
    inline_err->setStyleSheet(QStringLiteral("color: #c93b2f;"));
    inline_err->setWordWrap(true);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&]() {
        const QString dest = dest_edit->text().trimmed();
        const QString gw = gw_edit->text().trimmed();
        const QString metric = metric_edit->text().trimmed();
        if (!NetworkIpUtils::isValidIpv4Cidr(dest))
        {
            inline_err->setText(QStringLiteral("Destination must be a valid IPv4 CIDR (e.g. 10.20.0.0/16)."));
            dest_edit->setFocus();
            return;
        }
        if (!NetworkIpUtils::isValidIpv4(gw))
        {
            inline_err->setText(QStringLiteral("Gateway must be a valid IPv4 address."));
            gw_edit->setFocus();
            return;
        }
        if (!metric.isEmpty())
        {
            bool ok = false;
            const int m = metric.toInt(&ok);
            if (!ok || m <= 0)
            {
                inline_err->setText(QStringLiteral("Metric must be a positive integer or left empty."));
                metric_edit->setFocus();
                return;
            }
        }
        dlg.accept();
    });

    auto* form = new QFormLayout(&dlg);
    form->addRow(QStringLiteral("Destination (CIDR):"), dest_edit);
    form->addRow(QStringLiteral("Gateway:"), gw_edit);
    form->addRow(QStringLiteral("Metric:"), metric_edit);
    form->addRow(inline_err);
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted)
    {
        return;
    }

    const int row = routes_table->rowCount();
    routes_table->insertRow(row);
    routes_table->setItem(row, 0, new QTableWidgetItem(dest_edit->text().trimmed()));
    routes_table->setItem(row, 1, new QTableWidgetItem(gw_edit->text().trimmed()));
    routes_table->setItem(row, 2, new QTableWidgetItem(metric_edit->text().trimmed()));
    updateRouteButtons();
}

void NetworkDetailsDialog::removeStaticRoute()
{
    const int row = routes_table->currentRow();
    if (row >= 0)
    {
        routes_table->removeRow(row);
    }
    updateRouteButtons();
}

void NetworkDetailsDialog::renewDhcpLease()
{
    if (connection_uuid.isEmpty())
    {
        return;
    }
    clearError();
    setBusy(true, QStringLiteral("Renewing DHCP lease…"));

    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, proc](int exitCode, QProcess::ExitStatus status) {
            proc->deleteLater();
            setBusy(false);
            if (status != QProcess::NormalExit || exitCode != 0)
            {
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                showError(kTabTcpIp, err.isEmpty() ? QStringLiteral("Failed to renew DHCP lease.") : err);
                return;
            }
            loadConnection();
        });
    proc->start(QStringLiteral("nmcli"),
                {QStringLiteral("connection"), QStringLiteral("up"), QStringLiteral("uuid"), connection_uuid});
}

void NetworkDetailsDialog::deleteProfile()
{
    if (connection_uuid.isEmpty())
    {
        return;
    }
    const QString title = is_wifi ? QStringLiteral("Forget This Network?") : QStringLiteral("Delete Profile?");
    const QString label = connection_name.isEmpty() ? interface_name : connection_name;
    const QString text =
        is_wifi ? QStringLiteral("Remove saved settings and password for “%1”?").arg(label)
                : QStringLiteral("Delete the NetworkManager profile “%1”?").arg(label);
    if (QMessageBox::warning(this, title, text, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) !=
        QMessageBox::Yes)
    {
        return;
    }

    setBusy(true, QStringLiteral("Deleting profile…"));
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, proc](int exitCode, QProcess::ExitStatus status) {
            proc->deleteLater();
            setBusy(false);
            if (status != QProcess::NormalExit || exitCode != 0)
            {
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                showError(sidebar_list->currentRow(),
                    err.isEmpty() ? QStringLiteral("Could not delete connection profile.") : err);
                return;
            }
            accept();
        });
    proc->start(QStringLiteral("nmcli"),
                {QStringLiteral("connection"), QStringLiteral("delete"), QStringLiteral("uuid"), connection_uuid});
}

void NetworkDetailsDialog::applyChanges()
{
    clearError();

    QStringList args{QStringLiteral("connection"), QStringLiteral("modify"), QStringLiteral("uuid"),
                     connection_uuid};

    // Validate & collect IPv4 settings atomically.
    const QString v4_mode = ipv4_mode_combo->currentData().toString();
    if (v4_mode == QLatin1String("manual") || v4_mode == QLatin1String("auto-manual"))
    {
        const QString ip = ipv4_address_edit->text().trimmed();
        const QString mask = ipv4_mask_edit->text().trimmed();
        if (!NetworkIpUtils::isValidIpv4(ip))
        {
            showError(kTabTcpIp, QStringLiteral("Enter a valid IPv4 address."), ipv4_address_edit);
            return;
        }
        const int prefix = NetworkIpUtils::subnetMaskToPrefix(mask);
        if (prefix < 0)
        {
            showError(kTabTcpIp, QStringLiteral("Enter a valid subnet mask (e.g. 255.255.255.0 or /24)."),
                ipv4_mask_edit);
            return;
        }
        const QString cidr = QStringLiteral("%1/%2").arg(ip).arg(prefix);
        if (v4_mode == QLatin1String("manual"))
        {
            const QString gw = ipv4_router_edit->text().trimmed();
            if (!gw.isEmpty() && !NetworkIpUtils::isValidIpv4(gw))
            {
                showError(kTabTcpIp, QStringLiteral("Enter a valid IPv4 router address."), ipv4_router_edit);
                return;
            }
            args << QStringLiteral("ipv4.method") << QStringLiteral("manual") << QStringLiteral("ipv4.addresses")
                 << cidr << QStringLiteral("ipv4.gateway") << gw;
        }
        else
        {
            args << QStringLiteral("ipv4.method") << QStringLiteral("auto") << QStringLiteral("ipv4.addresses") << cidr
                 << QStringLiteral("ipv4.gateway") << QString();
        }
    }
    else
    {
        args << QStringLiteral("ipv4.method") << v4_mode << QStringLiteral("ipv4.addresses") << QString()
             << QStringLiteral("ipv4.gateway") << QString();
    }

    const bool is_dhcp = (v4_mode == QLatin1String("auto") || v4_mode == QLatin1String("auto-manual"));
    args << QStringLiteral("ipv4.dhcp-client-id") << (is_dhcp ? dhcp_client_id_edit->text().trimmed() : QString());

    // Validate & collect IPv6 settings atomically.
    const QString v6_mode = ipv6_mode_combo->currentData().toString();
    if (v6_mode == QLatin1String("manual"))
    {
        const QString ip6 = ipv6_address_edit->text().trimmed();
        const QString gw6 = ipv6_router_edit->text().trimmed();
        if (!NetworkIpUtils::isValidIpv6(ip6))
        {
            showError(kTabTcpIp, QStringLiteral("Enter a valid IPv6 address."), ipv6_address_edit);
            return;
        }
        if (!gw6.isEmpty() && !NetworkIpUtils::isValidIpv6(gw6))
        {
            showError(kTabTcpIp, QStringLiteral("Enter a valid IPv6 router address."), ipv6_router_edit);
            return;
        }
        const QString cidr6 = QStringLiteral("%1/%2").arg(ip6).arg(ipv6_prefix_spin->value());
        args << QStringLiteral("ipv6.method") << QStringLiteral("manual") << QStringLiteral("ipv6.addresses") << cidr6
             << QStringLiteral("ipv6.gateway") << gw6;
    }
    else
    {
        args << QStringLiteral("ipv6.method") << v6_mode << QStringLiteral("ipv6.addresses") << QString()
             << QStringLiteral("ipv6.gateway") << QString();
    }

    // DNS settings.
    QStringList v4_dns;
    QStringList v6_dns;
    for (int i = 0; i < dns_servers_list->count(); ++i)
    {
        const QString server = dns_servers_list->item(i)->text().trimmed();
        if (NetworkIpUtils::isValidIpv4(server))
        {
            v4_dns.append(server);
        }
        else if (NetworkIpUtils::isValidIpv6(server))
        {
            v6_dns.append(server);
        }
    }
    QStringList domains;
    for (int i = 0; i < search_domains_list->count(); ++i)
    {
        domains.append(search_domains_list->item(i)->text().trimmed());
    }
    const QString ignore_dns = ignore_auto_dns_check->isChecked() ? QStringLiteral("yes") : QStringLiteral("no");
    args << QStringLiteral("ipv4.dns") << v4_dns.join(QLatin1Char(',')) << QStringLiteral("ipv6.dns")
         << v6_dns.join(QLatin1Char(',')) << QStringLiteral("ipv4.ignore-auto-dns") << ignore_dns
         << QStringLiteral("ipv6.ignore-auto-dns") << ignore_dns << QStringLiteral("ipv4.dns-search")
         << domains.join(QLatin1Char(','));

    // Routes settings.
    QList<NetworkIpUtils::StaticRoute> routes;
    for (int r = 0; r < routes_table->rowCount(); ++r)
    {
        NetworkIpUtils::StaticRoute route;
        route.destination = routes_table->item(r, 0)->text().trimmed();
        route.gateway = routes_table->item(r, 1)->text().trimmed();
        route.metric = routes_table->item(r, 2)->text().trimmed();
        routes.append(route);
    }
    args << QStringLiteral("ipv4.routes") << NetworkIpUtils::formatNmcliRoutesArg(routes)
         << QStringLiteral("ipv4.never-default")
         << (never_default_check->isChecked() ? QStringLiteral("yes") : QStringLiteral("no"));

    // Proxy settings.
    const QString proxy_method = proxy_method_combo->currentData().toString();
    if (proxy_method == QLatin1String("auto"))
    {
        const QString pac_url = pac_url_edit->text().trimmed();
        const QUrl parsed_pac(pac_url);
        const QString pac_scheme = parsed_pac.scheme().toLower();
        if (pac_url.isEmpty() || !parsed_pac.isValid() || parsed_pac.host().isEmpty() ||
            (pac_scheme != QLatin1String("http") && pac_scheme != QLatin1String("https")))
        {
            showError(kTabProxies, QStringLiteral("Enter a valid http:// or https:// PAC URL."), pac_url_edit);
            return;
        }
        args << QStringLiteral("proxy.method") << QStringLiteral("auto") << QStringLiteral("proxy.pac-url") << pac_url
             << QStringLiteral("proxy.browser-only")
             << (proxy_browser_only_check->isChecked() ? QStringLiteral("yes") : QStringLiteral("no"));
    }
    else
    {
        args << QStringLiteral("proxy.method") << QStringLiteral("none") << QStringLiteral("proxy.pac-url") << QString()
             << QStringLiteral("proxy.browser-only") << QStringLiteral("no");
    }

    // Hardware settings.
    const QString cloned_mac = cloned_mac_edit->text().trimmed();
    if (!NetworkIpUtils::isValidMacAddress(cloned_mac))
    {
        showError(kTabHardware,
            QStringLiteral("Enter a valid MAC address (XX:XX:XX:XX:XX:XX) or permanent/preserve/random/stable."),
            cloned_mac_edit);
        return;
    }
    const QString link_section = is_wifi ? QStringLiteral("802-11-wireless") : QStringLiteral("802-3-ethernet");
    const QString mtu_choice = mtu_combo->currentData().toString();
    const QString mtu_value =
        (mtu_choice == QLatin1String("custom")) ? QString::number(mtu_custom_spin->value()) : mtu_choice;
    args << (link_section + QStringLiteral(".cloned-mac-address")) << cloned_mac
         << (link_section + QStringLiteral(".mtu")) << mtu_value;

    setBusy(true, QStringLiteral("Applying settings…"));
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, proc](int exitCode, QProcess::ExitStatus status) {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            proc->deleteLater();
            if (status != QProcess::NormalExit || exitCode != 0)
            {
                setBusy(false);
                showError(sidebar_list->currentRow(),
                    err.isEmpty() ? QStringLiteral("Failed to save connection settings.") : err);
                return;
            }
            if (!is_connected)
            {
                setBusy(false);
                accept();
                return;
            }
            auto* up = new QProcess(this);
            connect(up, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, up](int upCode, QProcess::ExitStatus upStatus) {
                    const QString upErr = QString::fromUtf8(up->readAllStandardError()).trimmed();
                    up->deleteLater();
                    setBusy(false);
                    if (upStatus != QProcess::NormalExit || upCode != 0)
                    {
                        showError(sidebar_list->currentRow(),
                            QStringLiteral("Settings saved, but reconnecting failed: %1")
                                .arg(upErr.isEmpty() ? QStringLiteral("unknown error") : upErr));
                        return;
                    }
                    accept();
                });
            up->start(QStringLiteral("nmcli"),
                      {QStringLiteral("connection"), QStringLiteral("up"), QStringLiteral("uuid"), connection_uuid});
        });
    proc->start(QStringLiteral("nmcli"), args);
}

void NetworkDetailsDialog::setBusy(bool busy, const QString& message)
{
    ok_button->setEnabled(!busy);
    cancel_button->setEnabled(!busy);
    delete_button->setEnabled(!busy && !connection_uuid.isEmpty());
    renew_lease_button->setEnabled(!busy && is_connected &&
                                   (ipv4_mode_combo->currentData().toString() == QLatin1String("auto") ||
                                       ipv4_mode_combo->currentData().toString() == QLatin1String("auto-manual")));
    if (busy)
    {
        error_label->setStyleSheet(QStringLiteral("color: palette(placeholderText);"));
        error_label->setText(message);
    }
}

void NetworkDetailsDialog::showError(int tabIndex, const QString& message, QWidget* focusTarget)
{
    if (tabIndex >= 0 && tabIndex < pages->count())
    {
        sidebar_list->setCurrentRow(tabIndex);
    }
    error_label->setStyleSheet(QStringLiteral("color: #c93b2f;"));
    error_label->setText(message);
    if (focusTarget != nullptr)
    {
        focusTarget->setFocus();
    }
}

void NetworkDetailsDialog::clearError()
{
    error_label->clear();
}

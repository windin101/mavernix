// macOS-style "Details…" sidebar sheet for editing a NetworkManager connection
// profile: TCP/IP (IPv4/IPv6 static/DHCP), DNS, Routes, Proxies (PAC), and Hardware.

#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProcess;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

class NetworkDetailsDialog : public QDialog
{
    Q_OBJECT

  public:
    NetworkDetailsDialog(const QString& connectionUuid, const QString& connectionName, const QString& interfaceName,
        bool isWifi, bool isConnected, QWidget* parent = nullptr);

  private:
    QWidget* buildSidebar();
    QWidget* buildTcpIpTab();
    QWidget* buildDnsTab();
    QWidget* buildRoutesTab();
    QWidget* buildProxiesTab();
    QWidget* buildHardwareTab();

    void loadConnection();
    void loadHardwareSysfs();
    void updateIpv4ModeFields();
    void updateIpv6ModeFields();
    void updateProxyFields();
    void updateMtuFields();
    void updateDnsButtons();
    void updateRouteButtons();
    void addDnsServer();
    void removeDnsServer();
    void addSearchDomain();
    void removeSearchDomain();
    void addStaticRoute();
    void removeStaticRoute();
    void renewDhcpLease();
    void deleteProfile();
    void applyChanges();
    void setBusy(bool busy, const QString& message = QString());
    void showError(int tabIndex, const QString& message, QWidget* focusTarget = nullptr);
    void clearError();

    QString connection_uuid;
    QString connection_name;
    QString interface_name;
    bool is_wifi = false;
    bool is_connected = false;

    // Active runtime values kept separate from configured static values.
    QString active_ip4_address;
    QString active_ip4_mask;
    QString active_ip4_gateway;
    QString active_ip6_address;
    int active_ip6_prefix = 64;
    QString active_ip6_gateway;
    QStringList active_dns_servers;
    QStringList active_search_domains;

    // Configured manual values retained while switching modes.
    QString manual_ip4_address;
    QString manual_ip4_mask;
    QString manual_ip4_gateway;
    QString manual_ip6_address;
    int manual_ip6_prefix = 64;
    QString manual_ip6_gateway;

    // Navigation and footer.
    QListWidget* sidebar_list = nullptr;
    QStackedWidget* pages = nullptr;
    QLabel* error_label = nullptr;
    QPushButton* delete_button = nullptr;
    QPushButton* cancel_button = nullptr;
    QPushButton* ok_button = nullptr;

    // TCP/IP tab.
    QComboBox* ipv4_mode_combo = nullptr;
    QLineEdit* ipv4_address_edit = nullptr;
    QLineEdit* ipv4_mask_edit = nullptr;
    QLineEdit* ipv4_router_edit = nullptr;
    QPushButton* renew_lease_button = nullptr;
    QLineEdit* dhcp_client_id_edit = nullptr;
    QComboBox* ipv6_mode_combo = nullptr;
    QLineEdit* ipv6_address_edit = nullptr;
    QSpinBox* ipv6_prefix_spin = nullptr;
    QLineEdit* ipv6_router_edit = nullptr;

    // DNS tab.
    QListWidget* dns_servers_list = nullptr;
    QPushButton* dns_remove_button = nullptr;
    QLabel* active_dns_hint = nullptr;
    QCheckBox* ignore_auto_dns_check = nullptr;
    QListWidget* search_domains_list = nullptr;
    QPushButton* domain_remove_button = nullptr;
    QLabel* active_domains_hint = nullptr;

    // Routes tab.
    QTableWidget* routes_table = nullptr;
    QPushButton* route_remove_button = nullptr;
    QCheckBox* never_default_check = nullptr;

    // Proxies tab.
    QComboBox* proxy_method_combo = nullptr;
    QLineEdit* pac_url_edit = nullptr;
    QCheckBox* proxy_browser_only_check = nullptr;

    // Hardware tab.
    QLabel* hw_interface_label = nullptr;
    QLabel* hw_mac_label = nullptr;
    QLabel* hw_speed_label = nullptr;
    QLineEdit* cloned_mac_edit = nullptr;
    QComboBox* mtu_combo = nullptr;
    QSpinBox* mtu_custom_spin = nullptr;
};

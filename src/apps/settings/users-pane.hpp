// The Users & Groups pane: full AccountsService/Polkit user administration
// (add/delete users, account type, passwords, login shell, groups, lock,
// automatic login, avatar picker, Login Items jump) plus Howdy face
// authentication administration (enable/disable, camera device, thresholds,
// enrolled faces).

#pragma once

#include "users-admin.hpp"

#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QVector>
#include <QWidget>

namespace SettingsUI
{
class ToggleSwitch;
}

class AvatarButton;
class Choices;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QVBoxLayout;

class UsersPane : public QWidget
{
    Q_OBJECT

  public:
    explicit UsersPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& name);

  private:
    void reloadAll(const QString& selectUsername = QString());
    void populateUserList(const QString& selectUsername);
    void showAccount(int index);
    QPixmap avatarForAccount(const UsersAdmin::UserAccount& account, int size) const;
    void refreshCurrentAvatar();
    void openAvatarPicker();
    void updateNameButton();
    void applyFullName();

    void onAccountTypeChanged(int comboIndex);
    void onShellChanged(int comboIndex);
    void onAutoLoginToggled(bool checked);
    void onLockedToggled(bool checked);
    void openPasswordDialog();
    void openGroupsDialog();
    void openAddUserDialog();
    void openDeleteUserDialog();

    // Howdy face authentication
    void refreshHowdyUi();
    void rebuildHowdyModelsList();
    void applyHowdyDevice();
    void openHowdySettingsDialog();
    void enrollHowdyFace();
    void removeHowdyFace(int modelId, const QString& label);
    void clearHowdyFaces();
    void runHowdyCommand(const QString& statusText, const QStringList& args);
    void runHowdyBatch(const QString& statusText, const QVector<QStringList>& argSets);

    // Fault-finding error card
    void showError(const UsersAdmin::AdminOpResult& res);
    void clearError();
    void copyErrorReport();

    Choices& choices;
    QVector<UsersAdmin::UserAccount> accounts;
    int selected_index = 0;
    bool updating_ui = false;

    HowdyAdmin::HowdyConfig howdy_cfg;
    QVector<HowdyAdmin::HowdyModel> howdy_models;
    QVector<HowdyAdmin::VideoDeviceInfo> video_devices;

    // Hero card
    AvatarButton* avatar_button = nullptr;
    QLabel* display_name_label = nullptr;
    QLabel* account_subtitle = nullptr;
    QLabel* avatar_note = nullptr;
    QPushButton* login_items_btn = nullptr;
    QPushButton* hero_password_btn = nullptr;

    // Account Details card
    QLineEdit* full_name_edit = nullptr;
    QPushButton* apply_name_btn = nullptr;
    QLabel* username_value = nullptr;
    QComboBox* account_type_combo = nullptr;
    QPushButton* password_btn = nullptr;
    QComboBox* shell_combo = nullptr;
    QLabel* home_value = nullptr;
    QLabel* groups_summary = nullptr;
    QPushButton* manage_groups_btn = nullptr;
    SettingsUI::ToggleSwitch* auto_login_toggle = nullptr;
    QWidget* locked_row = nullptr;
    SettingsUI::ToggleSwitch* locked_toggle = nullptr;

    // Fault-finding error card
    QFrame* error_card = nullptr;
    QLabel* error_title = nullptr;
    QLabel* error_cmd = nullptr;
    QPlainTextEdit* error_output = nullptr;
    QPointer<QPushButton> copy_error_btn;
    UsersAdmin::AdminOpResult last_error;

    // Users card
    QListWidget* user_list = nullptr;
    QPushButton* add_user_btn = nullptr;
    QPushButton* delete_user_btn = nullptr;

    // Howdy card
    QWidget* howdy_section_host = nullptr;
    SettingsUI::ToggleSwitch* howdy_enabled_toggle = nullptr;
    QComboBox* howdy_device_combo = nullptr;
    QPushButton* howdy_device_apply_btn = nullptr;
    QLabel* howdy_settings_summary = nullptr;
    QPushButton* howdy_configure_btn = nullptr;
    QVBoxLayout* howdy_models_layout = nullptr;
    QPushButton* howdy_enroll_btn = nullptr;
    QPushButton* howdy_clear_btn = nullptr;
    QLabel* howdy_status_label = nullptr;
    QPlainTextEdit* howdy_live_log = nullptr;

    QPointer<QProcess> howdy_proc;
    QVector<QStringList> howdy_queue;
    QByteArray howdy_stdout;
    QByteArray howdy_stderr;
    QString howdy_current_cmd;
    QString howdy_current_title;
};

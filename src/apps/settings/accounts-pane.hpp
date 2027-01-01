// Internet Accounts pane: macOS-style multi-provider account management for
// Google and Microsoft (OAuth 2.0 loopback PKCE sign-in, storage quota bars,
// and rclone Drive/OneDrive mount controls).

#pragma once

#include <QPixmap>
#include <QString>
#include <QWidget>

class Choices;
class GoogleAccountManager;
class MicrosoftAccountManager;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;

class AccountsPane : public QWidget
{
    Q_OBJECT

  public:
    explicit AccountsPane(Choices& choices, QWidget* parent = nullptr);

  private:
    void selectProvider(int index);
    void refreshUi();
    void refreshGoogleUi();
    void refreshMicrosoftUi();
    void refreshAccountSelector();
    void updateGoogleAvatar(const QPixmap& source);
    void updateMicrosoftAvatar(const QPixmap& source);
    void importGoogleClientJson();
    void handleGooglePrimaryAuthClick();
    void handleMicrosoftPrimaryAuthClick();
    void saveMicrosoftAppConfig();
    void syncMicrosoftConfigFieldsFromState();
    void openGoogleDriveFolder();
    void openOneDriveFolder();

    Choices& choices;
    GoogleAccountManager* manager = nullptr;
    MicrosoftAccountManager* ms_manager = nullptr;
    QPixmap google_avatar_pixmap;
    QPixmap ms_avatar_pixmap;
    int selected_provider = 0;

    // Provider selector card
    QPushButton* google_row_btn = nullptr;
    QLabel* google_row_icon = nullptr;
    QLabel* google_row_subtitle = nullptr;
    QLabel* google_row_status = nullptr;

    QPushButton* ms_row_btn = nullptr;
    QLabel* ms_row_icon = nullptr;
    QLabel* ms_row_subtitle = nullptr;
    QLabel* ms_row_status = nullptr;

    QStackedWidget* provider_stack = nullptr;

    // Google widgets
    QLabel* avatar_label = nullptr;
    QLabel* name_label = nullptr;
    QLabel* email_label = nullptr;
    QLabel* cred_badge = nullptr;
    QPushButton* import_btn = nullptr;
    QPushButton* auth_btn = nullptr;

    QLabel* status_banner = nullptr;
    QLabel* setup_tip = nullptr;

    QFrame* quota_card = nullptr;
    QLabel* quota_label = nullptr;
    QProgressBar* quota_bar = nullptr;

    QCheckBox* drive_check = nullptr;
    QLabel* drive_status_label = nullptr;
    QPushButton* open_drive_btn = nullptr;
    QPushButton* remount_btn = nullptr;

    QCheckBox* calendar_check = nullptr;
    QCheckBox* tasks_check = nullptr;
    QCheckBox* contacts_check = nullptr;

    QLabel* mail_status_label = nullptr;
    QPushButton* open_mail_btn = nullptr;
    QString mailcraft_exec;

    // Microsoft widgets
    QLabel* ms_avatar_label = nullptr;
    QLabel* ms_name_label = nullptr;
    QLabel* ms_email_label = nullptr;
    QLabel* ms_cred_badge = nullptr;
    QPushButton* ms_config_btn = nullptr;
    QPushButton* ms_auth_btn = nullptr;

    QLabel* ms_status_banner = nullptr;

    QFrame* ms_config_card = nullptr;
    QLineEdit* ms_client_id_edit = nullptr;
    QComboBox* ms_tenant_combo = nullptr;
    QLineEdit* ms_custom_tenant_edit = nullptr;
    QPushButton* ms_save_config_btn = nullptr;
    bool ms_config_expanded = false;

    QFrame* ms_quota_card = nullptr;
    QLabel* ms_quota_title = nullptr;
    QLabel* ms_quota_label = nullptr;
    QProgressBar* ms_quota_bar = nullptr;

    QCheckBox* ms_onedrive_check = nullptr;
    QLabel* ms_onedrive_status_label = nullptr;
    QPushButton* ms_open_onedrive_btn = nullptr;
    QPushButton* ms_remount_btn = nullptr;

    QCheckBox* ms_calendar_check = nullptr;
    QCheckBox* ms_tasks_check = nullptr;
    QCheckBox* ms_contacts_check = nullptr;
};

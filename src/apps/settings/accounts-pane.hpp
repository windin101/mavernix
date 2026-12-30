// Internet Accounts pane: macOS iCloud-style Google account management,
// OAuth 2.0 loopback sign-in, storage quota bar, and Google Drive mount control.

#pragma once

#include <QPixmap>
#include <QString>
#include <QWidget>

class Choices;
class GoogleAccountManager;
class QCheckBox;
class QFrame;
class QLabel;
class QProgressBar;
class QPushButton;

class AccountsPane : public QWidget
{
    Q_OBJECT

  public:
    explicit AccountsPane(Choices& choices, QWidget* parent = nullptr);

  private:
    void refreshUi();
    void updateAvatar(const QPixmap& source);
    void importClientJson();
    void handlePrimaryAuthClick();
    void openDriveFolder();

    Choices& choices;
    GoogleAccountManager* manager = nullptr;
    QPixmap avatar_pixmap;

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
};

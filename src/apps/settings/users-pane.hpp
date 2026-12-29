// The Users & Groups pane: macOS-style two-column account list, clickable
// avatar with visual picker dialog, full name editing, and Login Items jump.

#pragma once

#include <QList>
#include <QPixmap>
#include <QString>
#include <QWidget>

class AvatarButton;
class Choices;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class UsersPane : public QWidget
{
    Q_OBJECT

  public:
    explicit UsersPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& name);

  private:
    struct AccountInfo
    {
        QString username;
        QString full_name;
        QString home_dir;
        QString login_shell;
        QString account_type;
        bool is_current = false;
    };

    void loadAccounts();
    void showAccount(int index);
    QPixmap avatarForAccount(const AccountInfo& account, int size) const;
    void refreshCurrentAvatar();
    void openAvatarPicker();
    void updateNameButton();
    void applyFullName();

    Choices& choices;
    QList<AccountInfo> accounts;
    int selected_index = 0;

    QListWidget* user_list = nullptr;
    AvatarButton* avatar_button = nullptr;
    QLabel* display_name_label = nullptr;
    QLabel* account_subtitle = nullptr;
    QLabel* avatar_note = nullptr;
    QLineEdit* full_name_edit = nullptr;
    QPushButton* apply_name_btn = nullptr;
    QLabel* username_value = nullptr;
    QLabel* account_type_value = nullptr;
    QLabel* home_value = nullptr;
    QLabel* shell_value = nullptr;
    QLabel* problem_label = nullptr;
    QPushButton* login_items_btn = nullptr;
};

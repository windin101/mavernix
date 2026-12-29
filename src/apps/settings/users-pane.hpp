// The Users & Groups pane: current user avatar (~/.face), full name,
// account details, and shortcut to Login Items (Startup pane).

#pragma once

#include <QString>
#include <QWidget>

class Choices;
class QLabel;
class QLineEdit;
class QPushButton;

class UsersPane : public QWidget
{
    Q_OBJECT

  public:
    explicit UsersPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& name);

  private:
    void loadUserInfo();
    void refreshAvatar();
    void choosePicture();
    void removePicture();
    void updateNameButton();
    void applyFullName();

    Choices& choices;
    QString username;
    QString full_name;
    QString home_dir;
    QString login_shell;
    QString account_type;

    QLabel* avatar_label = nullptr;
    QPushButton* remove_picture_btn = nullptr;
    QLabel* avatar_note = nullptr;
    QLineEdit* full_name_edit = nullptr;
    QPushButton* apply_name_btn = nullptr;
    QLabel* problem_label = nullptr;
};

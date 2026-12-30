// macOS Contacts-style two-pane Qt 6 window backed by Google People API.

#pragma once

#include <QMainWindow>
#include <QString>

#include "contacts-api.hpp"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class QWidget;

class ContactsWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit ContactsWindow(QWidget* parent = nullptr);

  private:
    void setupUi();
    void setStarredFilter(bool starredOnly);
    void rebuildList();
    void showContactDetail(const ContactsApiUtil::ContactDetail& contact);
    void showEmptyState(const QString& title, const QString& subtitle, bool showAccountsButton);
    void resetDetailContainer();
    void copyToClipboard(const QString& text, const QString& label);
    static QPixmap renderCircularAvatar(const QPixmap& photo, const QString& initials, const QString& colorHex,
                                        int size);

    ContactsClient m_client;
    QString m_accentHex;
    bool m_starredOnly = false;
    QString m_activeResourceId;

    QPushButton* m_allBtn = nullptr;
    QPushButton* m_starredBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_listWidget = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QLabel* m_statusLabel = nullptr;

    QScrollArea* m_scrollArea = nullptr;
    QWidget* m_detailContainer = nullptr;
    QVBoxLayout* m_detailLayout = nullptr;
};

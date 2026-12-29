// Google People API client and pure JSON/filter helpers for mavernix-contacts.

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QStringList>

#include <functional>

#include "google-token.hpp"

namespace ContactsApiUtil
{

struct ContactDetail
{
    QString resourceId;
    QString name;
    QString initials;
    QString color;
    QString organization;
    QString jobTitle;
    QStringList emails;
    QStringList phones;
    QStringList addresses;
    QString birthday;
    QString notes;
    bool starred = false;
    QString photoUrl;
    QString webUrl;
};

QList<ContactDetail> parseContactsJson(const QByteArray& raw);
QList<ContactDetail> filterContacts(const QList<ContactDetail>& contacts, const QString& query, bool starredOnly);

} // namespace ContactsApiUtil

class ContactsClient : public QObject
{
    Q_OBJECT

  public:
    explicit ContactsClient(QObject* parent = nullptr);

    bool isEnabled() const { return m_tokenStore.contactsEnabled(); }
    bool isConnected() const { return m_tokenStore.hasToken(); }
    const QList<ContactsApiUtil::ContactDetail>& contacts() const { return m_contacts; }

    void refresh();
    void fetchPhoto(const QString& url, std::function<void(const QPixmap& pixmap)> done);

  signals:
    void dataChanged();
    void statusChanged(const QString& message);
    void errorOccurred(const QString& message);
    void loadingChanged(bool loading);

  private:
    GoogleTokenStore m_tokenStore;
    QNetworkAccessManager m_network;
    QList<ContactsApiUtil::ContactDetail> m_contacts;
    QHash<QString, QPixmap> m_photoCache;
};

// Multi-provider Contacts client (Google People API v1 + Microsoft Graph)
// and pure JSON/filter/sort helpers for mavernix-contacts.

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
#include "microsoft-token.hpp"

namespace ContactsApiUtil
{

enum class ContactProvider
{
    Local,
    Google,
    Microsoft,
};

inline constexpr const char* kLocalIdPrefix = "local:";
inline constexpr const char* kMicrosoftIdPrefix = "ms:";

bool isLocalId(const QString& id);
QString makeLocalId(const QString& rawId);
QString stripLocalIdPrefix(const QString& id);
bool isMicrosoftId(const QString& id);
QString makeMicrosoftId(const QString& rawId);
QString stripMicrosoftIdPrefix(const QString& id);

struct LabeledValue
{
    QString label;
    QString value;
};

struct PostalAddress
{
    QString label;
    QString street;
    QString city;
    QString region;
    QString postalCode;
    QString country;
    QString formatted;
};

struct ImHandle
{
    QString label;
    QString protocol;
    QString username;
};

struct ContactGroup
{
    QString resourceName;
    QString groupId;
    QString name;
    QString groupType;
    ContactProvider provider = ContactProvider::Google;
    int memberCount = 0;
    QString etag;
};

struct ContactDetail
{
    QString resourceId;
    QString etag;
    ContactProvider provider = ContactProvider::Google;
    QString name;
    QString initials;
    QString color;
    QString givenName;
    QString middleName;
    QString familyName;
    QString honorificPrefix;
    QString honorificSuffix;
    QString phoneticGivenName;
    QString phoneticFamilyName;
    QString nickname;
    QString organization;
    QString jobTitle;
    QString department;
    bool isCompany = false;
    QStringList emails;
    QStringList phones;
    QStringList addresses;
    QList<LabeledValue> typedPhones;
    QList<LabeledValue> typedEmails;
    QList<LabeledValue> urls;
    QList<LabeledValue> relatedNames;
    QList<PostalAddress> typedAddresses;
    QList<ImHandle> imHandles;
    QStringList groupIds;
    QStringList categories;
    QString birthday;
    int birthdayYear = 0;
    int birthdayMonth = 0;
    int birthdayDay = 0;
    QString notes;
    bool starred = false;
    QString photoUrl;
    QString webUrl;
};

QList<ContactDetail> parseContactsJson(const QByteArray& raw);
QString extractNextPageToken(const QByteArray& raw);
QList<ContactGroup> parseContactGroupsJson(const QByteArray& raw);
QByteArray buildPersonPayload(const ContactDetail& contact, bool includeEtag = true);
QList<ContactDetail> parseMicrosoftContactsJson(const QByteArray& raw);
QString extractMicrosoftNextLink(const QByteArray& raw);
QList<ContactGroup> parseMicrosoftContactFoldersJson(const QByteArray& raw);
QByteArray buildMicrosoftContactPayload(const ContactDetail& contact);
QList<ContactDetail> filterContacts(const QList<ContactDetail>& contacts, const QString& query, bool starredOnly);
QString formatDisplayName(const ContactDetail& contact, bool firstBeforeLast);
QString sortKey(const ContactDetail& contact, bool sortByLastName);
QString sectionLetter(const ContactDetail& contact, bool sortByLastName);

} // namespace ContactsApiUtil

class ContactsClient : public QObject
{
    Q_OBJECT

  public:
    explicit ContactsClient(QObject* parent = nullptr);

    bool isGoogleEnabled() const { return m_tokenStore.contactsEnabled(); }
    bool isMicrosoftEnabled() const { return m_msTokenStore.contactsEnabled(); }
    bool hasCloudAccount() const { return m_tokenStore.contactsEnabled() || m_msTokenStore.contactsEnabled(); }
    bool isEnabled() const { return true; }
    bool isConnected() const { return m_tokenStore.hasToken() || m_msTokenStore.hasToken(); }
    bool hasGoogleWriteScope() const { return m_tokenStore.hasContactsWriteScope(); }
    bool hasWriteScope() const { return true; }
    bool canWriteContact(const QString& resourceId) const;

    void setLocalStorePath(const QString& path);
    QString localStorePath() const { return m_localStorePath; }
    void loadLocalStore();
    bool saveLocalStore() const;
    QString googleEmail() const { return m_tokenStore.accountEmail(); }
    QString microsoftEmail() const { return m_msTokenStore.accountEmail(); }
    QString accountEmail() const;
    const QList<ContactsApiUtil::ContactDetail>& contacts() const { return m_contacts; }
    const QList<ContactsApiUtil::ContactGroup>& groups() const { return m_groups; }

    void refresh();
    void fetchPhoto(const QString& url, ContactsApiUtil::ContactProvider provider,
                    std::function<void(const QPixmap& pixmap)> done);

    void createContact(const ContactsApiUtil::ContactDetail& draft,
                       std::function<void(const QString& newResourceId)> onCreated = {},
                       bool refreshAfter = true);
    void updateContact(const ContactsApiUtil::ContactDetail& updated);
    void deleteContact(const QString& resourceId);
    void setContactStarred(const QString& resourceId, bool starred);

    void createGroup(const QString& name);
    void createGroup(const QString& name, ContactsApiUtil::ContactProvider provider);
    void renameGroup(const QString& groupId, const QString& newName, const QString& etag);
    void deleteGroup(const QString& groupId);
    void modifyGroupMembership(const QString& groupId, const QString& resourceId, bool add);

    void updateContactPhoto(const QString& resourceId, const QByteArray& imageBytes);
    void deleteContactPhoto(const QString& resourceId);

  signals:
    void dataChanged();
    void statusChanged(const QString& message);
    void errorOccurred(const QString& message);
    void loadingChanged(bool loading);
    void contactCreated(const QString& resourceId);
    void groupCreated(const QString& groupId);

  private:
    void fetchConnectionsPage(int generation, const QString& accessToken, const QString& pageToken, int pageCount);
    void fetchGroups(int generation, const QString& accessToken);
    void fetchMicrosoftContactsPage(int generation, const QString& accessToken, const QUrl& url, int pageCount);
    void fetchMicrosoftFolders(int generation, const QString& accessToken);
    void finishSyncPart(int generation);
    void mergeLocalIntoCurrent();
    bool ensureWriteAccess();
    bool ensureMicrosoftAccess();

    GoogleTokenStore m_tokenStore;
    MicrosoftTokenStore m_msTokenStore;
    QNetworkAccessManager m_network;
    QString m_localStorePath;
    QString m_localPhotosDir;
    QList<ContactsApiUtil::ContactDetail> m_localContacts;
    QList<ContactsApiUtil::ContactGroup> m_localGroups;
    QList<ContactsApiUtil::ContactDetail> m_contacts;
    QList<ContactsApiUtil::ContactGroup> m_groups;
    QList<ContactsApiUtil::ContactDetail> m_accumulatedContacts;
    QList<ContactsApiUtil::ContactGroup> m_accumulatedGroups;
    QStringList m_syncErrors;
    QHash<QString, QPixmap> m_photoCache;
    int m_syncGeneration = 0;
    int m_pendingSyncParts = 0;
};

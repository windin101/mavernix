// Local metadata sidecar for mavernix-contacts (Smart Lists, My Card, Last Import, prefs).

#pragma once

#include <QDate>
#include <QString>
#include <QStringList>
#include <QVector>

#include "contacts-api.hpp"

enum class ContactSortOrder
{
    FirstName = 0,
    LastName = 1
};

enum class ContactNameDisplay
{
    FirstBeforeLast = 0,
    LastBeforeFirst = 1
};

enum class ContactSmartRuleField
{
    AnyText = 0,
    Name = 1,
    Company = 2,
    Email = 3,
    Phone = 4,
    Address = 5,
    Notes = 6,
    BirthdayMonth = 7,
    MissingEmail = 8,
    MissingPhone = 9
};

struct ContactSmartList
{
    QString id;
    QString name;
    ContactSmartRuleField field = ContactSmartRuleField::AnyText;
    QString containsValue;
};

struct ContactsStoreData
{
    QVector<ContactSmartList> smartLists;
    QString myCardResourceId;
    QStringList lastImportIds;
    ContactSortOrder sortOrder = ContactSortOrder::FirstName;
    ContactNameDisplay nameDisplay = ContactNameDisplay::FirstBeforeLast;
    bool showListsSidebar = true;
    int windowWidth = 1040;
    int windowHeight = 680;
    int sidebarWidth = 210;
    int listWidth = 270;
    int refreshIntervalMinutes = 15;
    QStringList defaultTemplateFields = {
        QStringLiteral("nickname"),
        QStringLiteral("jobTitle"),
        QStringLiteral("birthday"),
        QStringLiteral("url"),
    };
};

struct DuplicatePair
{
    QString primaryId;
    QString duplicateId;
    QString reason;
};

namespace ContactsStoreUtil
{

QString defaultStorePath();
ContactsStoreData loadStore(const QString& path = QString());
bool saveStore(const ContactsStoreData& data, const QString& path = QString());
QString newShortId();
bool matchesSmartList(const ContactsApiUtil::ContactDetail& contact, const ContactSmartList& rule, const QDate& today);
QString buildMapsSearchUrl(const QString& address);
QVector<DuplicatePair> findDuplicateContacts(const QList<ContactsApiUtil::ContactDetail>& contacts);
ContactsApiUtil::ContactDetail mergeContacts(const ContactsApiUtil::ContactDetail& primary,
                                             const ContactsApiUtil::ContactDetail& secondary);

} // namespace ContactsStoreUtil

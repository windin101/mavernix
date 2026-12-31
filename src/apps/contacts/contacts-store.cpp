#include "contacts-store.hpp"
#include "google-token.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

namespace
{

int clampRefresh(int mins)
{
    static constexpr int kAllowed[] = {0, 1, 5, 15, 30, 60};
    for (int v : kAllowed)
    {
        if (mins == v) return v;
    }
    return 15;
}

bool listContains(const QStringList& values, const QString& needle)
{
    for (const QString& v : values)
    {
        if (v.toLower().contains(needle)) return true;
    }
    return false;
}

QString digitsOnly(const QString& s)
{
    QString out;
    out.reserve(s.size());
    for (const QChar& ch : s)
    {
        if (ch.isDigit()) out.append(ch);
    }
    return out;
}

bool phonesMatch(const QString& a, const QString& b)
{
    const QString da = digitsOnly(a);
    const QString db = digitsOnly(b);
    if (da.size() < 7 || db.size() < 7) return false;
    if (da == db) return true;
    if (da.size() >= 8 && db.size() >= 8 && da.right(8) == db.right(8)) return true;
    return false;
}

int contactRichnessScore(const ContactsApiUtil::ContactDetail& c)
{
    int score = 0;
    if (!c.photoUrl.isEmpty()) score += 5;
    score += c.typedPhones.size() * 2 + c.phones.size();
    score += c.typedEmails.size() * 2 + c.emails.size();
    score += c.typedAddresses.size() * 2 + c.urls.size() + c.relatedNames.size() + c.imHandles.size();
    if (!c.notes.isEmpty()) score += 2;
    if (c.birthdayMonth > 0) score += 2;
    if (!c.organization.isEmpty()) score += 1;
    if (!c.jobTitle.isEmpty()) score += 1;
    return score;
}

} // namespace

namespace ContactsStoreUtil
{

QString defaultStorePath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg).filePath(QStringLiteral("mavernix/contacts.json"));
}

QString newShortId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

QString buildMapsSearchUrl(const QString& address)
{
    const QString trimmed = address.simplified();
    if (trimmed.isEmpty())
    {
        return QString();
    }
    return QStringLiteral("https://www.openstreetmap.org/search?query=%1")
        .arg(QString::fromLatin1(QUrl::toPercentEncoding(trimmed)));
}

QVector<DuplicatePair> findDuplicateContacts(const QList<ContactsApiUtil::ContactDetail>& contacts)
{
    QVector<DuplicatePair> out;
    for (int i = 0; i < contacts.size(); ++i)
    {
        const auto& a = contacts[i];
        const QString nameA = a.name.simplified().toLower();
        for (int j = i + 1; j < contacts.size(); ++j)
        {
            const auto& b = contacts[j];
            const QString nameB = b.name.simplified().toLower();
            QString reason;

            if (!nameA.isEmpty() && nameA == nameB)
            {
                reason = QStringLiteral("Same name");
            }
            if (reason.isEmpty())
            {
                for (const QString& ea : a.emails)
                {
                    const QString la = ea.trimmed().toLower();
                    if (la.isEmpty()) continue;
                    for (const QString& eb : b.emails)
                    {
                        if (la == eb.trimmed().toLower())
                        {
                            reason = QStringLiteral("Shared email");
                            break;
                        }
                    }
                    if (!reason.isEmpty()) break;
                }
            }
            if (reason.isEmpty())
            {
                for (const QString& pa : a.phones)
                {
                    for (const QString& pb : b.phones)
                    {
                        if (phonesMatch(pa, pb))
                        {
                            reason = QStringLiteral("Shared phone");
                            break;
                        }
                    }
                    if (!reason.isEmpty()) break;
                }
            }
            if (reason.isEmpty()) continue;

            if (contactRichnessScore(b) > contactRichnessScore(a))
            {
                out.append({b.resourceId, a.resourceId, reason});
            }
            else
            {
                out.append({a.resourceId, b.resourceId, reason});
            }
        }
    }
    return out;
}

ContactsApiUtil::ContactDetail mergeContacts(const ContactsApiUtil::ContactDetail& primary,
                                             const ContactsApiUtil::ContactDetail& secondary)
{
    ContactsApiUtil::ContactDetail m = primary;
    m.starred = primary.starred || secondary.starred;

    auto fillIfEmpty = [](QString& dst, const QString& src) {
        if (dst.trimmed().isEmpty() && !src.trimmed().isEmpty()) dst = src.trimmed();
    };
    fillIfEmpty(m.givenName, secondary.givenName);
    fillIfEmpty(m.middleName, secondary.middleName);
    fillIfEmpty(m.familyName, secondary.familyName);
    fillIfEmpty(m.honorificPrefix, secondary.honorificPrefix);
    fillIfEmpty(m.honorificSuffix, secondary.honorificSuffix);
    fillIfEmpty(m.phoneticGivenName, secondary.phoneticGivenName);
    fillIfEmpty(m.phoneticFamilyName, secondary.phoneticFamilyName);
    fillIfEmpty(m.nickname, secondary.nickname);
    fillIfEmpty(m.organization, secondary.organization);
    fillIfEmpty(m.jobTitle, secondary.jobTitle);
    fillIfEmpty(m.department, secondary.department);

    if (m.birthdayMonth == 0 && secondary.birthdayMonth > 0)
    {
        m.birthdayYear = secondary.birthdayYear;
        m.birthdayMonth = secondary.birthdayMonth;
        m.birthdayDay = secondary.birthdayDay;
        m.birthday = secondary.birthday;
    }

    for (const auto& sp : secondary.typedPhones)
    {
        bool exists = false;
        for (const auto& mp : m.typedPhones)
        {
            if (phonesMatch(mp.value, sp.value) ||
                mp.value.simplified().compare(sp.value.simplified(), Qt::CaseInsensitive) == 0)
            {
                exists = true;
                break;
            }
        }
        if (!exists && !sp.value.trimmed().isEmpty()) m.typedPhones.append(sp);
    }
    m.phones.clear();
    for (const auto& mp : m.typedPhones)
    {
        if (!mp.value.trimmed().isEmpty() && !m.phones.contains(mp.value)) m.phones.append(mp.value);
    }

    for (const auto& se : secondary.typedEmails)
    {
        const QString key = se.value.trimmed().toLower();
        if (key.isEmpty()) continue;
        bool exists = false;
        for (const auto& me : m.typedEmails)
        {
            if (me.value.trimmed().toLower() == key)
            {
                exists = true;
                break;
            }
        }
        if (!exists) m.typedEmails.append(se);
    }
    m.emails.clear();
    for (const auto& me : m.typedEmails)
    {
        if (!me.value.trimmed().isEmpty() && !m.emails.contains(me.value)) m.emails.append(me.value);
    }

    for (const auto& su : secondary.urls)
    {
        const QString key = su.value.trimmed().toLower();
        if (key.isEmpty()) continue;
        bool exists = false;
        for (const auto& mu : m.urls)
        {
            if (mu.value.trimmed().toLower() == key) { exists = true; break; }
        }
        if (!exists) m.urls.append(su);
    }

    for (const auto& sr : secondary.relatedNames)
    {
        const QString key = sr.value.trimmed().toLower();
        if (key.isEmpty()) continue;
        bool exists = false;
        for (const auto& mr : m.relatedNames)
        {
            if (mr.value.trimmed().toLower() == key) { exists = true; break; }
        }
        if (!exists) m.relatedNames.append(sr);
    }

    for (const auto& si : secondary.imHandles)
    {
        const QString key = (si.protocol + QLatin1Char(':') + si.username).trimmed().toLower();
        bool exists = false;
        for (const auto& mi : m.imHandles)
        {
            if ((mi.protocol + QLatin1Char(':') + mi.username).trimmed().toLower() == key)
            {
                exists = true;
                break;
            }
        }
        if (!exists && !si.username.trimmed().isEmpty()) m.imHandles.append(si);
    }

    for (const auto& sa : secondary.typedAddresses)
    {
        const QString key = sa.formatted.simplified().toLower();
        bool exists = false;
        for (const auto& ma : m.typedAddresses)
        {
            if (!key.isEmpty() && ma.formatted.simplified().toLower() == key)
            {
                exists = true;
                break;
            }
        }
        if (!exists && !key.isEmpty()) m.typedAddresses.append(sa);
    }
    m.addresses.clear();
    for (const auto& ma : m.typedAddresses)
    {
        if (!ma.formatted.isEmpty() && !m.addresses.contains(ma.formatted)) m.addresses.append(ma.formatted);
    }

    for (const QString& gid : secondary.groupIds)
    {
        if (!m.groupIds.contains(gid)) m.groupIds.append(gid);
    }

    if (!secondary.notes.trimmed().isEmpty())
    {
        if (m.notes.trimmed().isEmpty()) m.notes = secondary.notes.trimmed();
        else if (!m.notes.contains(secondary.notes.trimmed(), Qt::CaseInsensitive))
            m.notes += QStringLiteral("\n\n") + secondary.notes.trimmed();
    }
    return m;
}

bool matchesSmartList(const ContactsApiUtil::ContactDetail& contact, const ContactSmartList& rule, const QDate& today)
{
    const QString needle = rule.containsValue.trimmed().toLower();
    switch (rule.field)
    {
    case ContactSmartRuleField::MissingEmail:
        return contact.emails.isEmpty();
    case ContactSmartRuleField::MissingPhone:
        return contact.phones.isEmpty();
    case ContactSmartRuleField::BirthdayMonth:
        return today.isValid() && contact.birthdayMonth == today.month();
    case ContactSmartRuleField::Name:
        return needle.isEmpty() || contact.name.toLower().contains(needle) ||
               contact.nickname.toLower().contains(needle);
    case ContactSmartRuleField::Company:
        return needle.isEmpty() ? !contact.organization.isEmpty()
                                : (contact.organization.toLower().contains(needle) ||
                                   contact.jobTitle.toLower().contains(needle));
    case ContactSmartRuleField::Email:
        return needle.isEmpty() ? !contact.emails.isEmpty() : listContains(contact.emails, needle);
    case ContactSmartRuleField::Phone:
        return needle.isEmpty() ? !contact.phones.isEmpty() : listContains(contact.phones, needle);
    case ContactSmartRuleField::Address:
        return needle.isEmpty() ? !contact.addresses.isEmpty() : listContains(contact.addresses, needle);
    case ContactSmartRuleField::Notes:
        return needle.isEmpty() ? !contact.notes.isEmpty() : contact.notes.toLower().contains(needle);
    case ContactSmartRuleField::AnyText:
    default:
        if (needle.isEmpty()) return true;
        return contact.name.toLower().contains(needle) ||
               contact.nickname.toLower().contains(needle) ||
               contact.organization.toLower().contains(needle) ||
               contact.jobTitle.toLower().contains(needle) ||
               contact.notes.toLower().contains(needle) ||
               listContains(contact.emails, needle) ||
               listContains(contact.phones, needle) ||
               listContains(contact.addresses, needle);
    }
}

ContactsStoreData loadStore(const QString& path)
{
    ContactsStoreData data;
    const QString target = path.isEmpty() ? defaultStorePath() : path;
    QFile file(target);
    if (!file.open(QIODevice::ReadOnly))
    {
        return data;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return data;
    }
    const QJsonObject root = doc.object();

    for (const QJsonValue& sv : root.value(QStringLiteral("smartLists")).toArray())
    {
        const QJsonObject so = sv.toObject();
        ContactSmartList sl;
        sl.id = so.value(QStringLiteral("id")).toString();
        sl.name = so.value(QStringLiteral("name")).toString().trimmed();
        sl.field = static_cast<ContactSmartRuleField>(qBound(0, so.value(QStringLiteral("field")).toInt(0), 9));
        sl.containsValue = so.value(QStringLiteral("containsValue")).toString().trimmed();
        if (!sl.id.isEmpty() && !sl.name.isEmpty())
        {
            data.smartLists.append(sl);
        }
    }

    data.myCardResourceId = root.value(QStringLiteral("myCardResourceId")).toString();
    for (const QJsonValue& iv : root.value(QStringLiteral("lastImportIds")).toArray())
    {
        const QString id = iv.toString().trimmed();
        if (!id.isEmpty()) data.lastImportIds.append(id);
    }
    data.sortOrder = static_cast<ContactSortOrder>(qBound(0, root.value(QStringLiteral("sortOrder")).toInt(0), 1));
    data.nameDisplay = static_cast<ContactNameDisplay>(qBound(0, root.value(QStringLiteral("nameDisplay")).toInt(0), 1));
    data.showListsSidebar = root.value(QStringLiteral("showListsSidebar")).toBool(true);
    data.windowWidth = qBound(760, root.value(QStringLiteral("windowWidth")).toInt(1040), 4096);
    data.windowHeight = qBound(500, root.value(QStringLiteral("windowHeight")).toInt(680), 2560);
    data.sidebarWidth = qBound(170, root.value(QStringLiteral("sidebarWidth")).toInt(210), 340);
    data.listWidth = qBound(210, root.value(QStringLiteral("listWidth")).toInt(270), 420);
    data.refreshIntervalMinutes = clampRefresh(root.value(QStringLiteral("refreshIntervalMinutes")).toInt(15));

    if (root.contains(QStringLiteral("defaultTemplateFields")))
    {
        data.defaultTemplateFields.clear();
        for (const QJsonValue& fv : root.value(QStringLiteral("defaultTemplateFields")).toArray())
        {
            const QString f = fv.toString().trimmed();
            if (!f.isEmpty()) data.defaultTemplateFields.append(f);
        }
    }
    return data;
}

bool saveStore(const ContactsStoreData& data, const QString& path)
{
    QJsonObject root;

    QJsonArray smartArr;
    for (const auto& sl : data.smartLists)
    {
        smartArr.append(QJsonObject{
            {QStringLiteral("id"), sl.id},
            {QStringLiteral("name"), sl.name},
            {QStringLiteral("field"), static_cast<int>(sl.field)},
            {QStringLiteral("containsValue"), sl.containsValue},
        });
    }
    root.insert(QStringLiteral("smartLists"), smartArr);
    root.insert(QStringLiteral("myCardResourceId"), data.myCardResourceId);

    QJsonArray importArr;
    for (const QString& id : data.lastImportIds) importArr.append(id);
    root.insert(QStringLiteral("lastImportIds"), importArr);

    root.insert(QStringLiteral("sortOrder"), static_cast<int>(data.sortOrder));
    root.insert(QStringLiteral("nameDisplay"), static_cast<int>(data.nameDisplay));
    root.insert(QStringLiteral("showListsSidebar"), data.showListsSidebar);
    root.insert(QStringLiteral("windowWidth"), qBound(760, data.windowWidth, 4096));
    root.insert(QStringLiteral("windowHeight"), qBound(500, data.windowHeight, 2560));
    root.insert(QStringLiteral("sidebarWidth"), qBound(170, data.sidebarWidth, 340));
    root.insert(QStringLiteral("listWidth"), qBound(210, data.listWidth, 420));
    root.insert(QStringLiteral("refreshIntervalMinutes"), clampRefresh(data.refreshIntervalMinutes));

    QJsonArray fieldsArr;
    for (const QString& f : data.defaultTemplateFields) fieldsArr.append(f);
    root.insert(QStringLiteral("defaultTemplateFields"), fieldsArr);

    const QString target = path.isEmpty() ? defaultStorePath() : path;
    return writePrivateAtomicFile(target, QJsonDocument(root).toJson(QJsonDocument::Indented));
}

} // namespace ContactsStoreUtil

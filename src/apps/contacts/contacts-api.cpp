#include "contacts-api.hpp"
#include "google-token.hpp"

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

namespace
{

constexpr qint64 kMaxPhotoBytes = 4 * 1024 * 1024;
constexpr int kMaxPages = 10;

const char* const kPeopleBaseUrl = "https://people.googleapis.com/v1";
const char* const kPersonFields =
    "names,nicknames,emailAddresses,phoneNumbers,organizations,addresses,"
    "biographies,birthdays,urls,relations,imClients,memberships,photos";
const char* const kUpdatePersonFields =
    "names,nicknames,emailAddresses,phoneNumbers,organizations,addresses,"
    "biographies,birthdays,urls,relations,imClients";

const char* const kAvatarColors[] = {
    "#0a84ff", "#30d158", "#ff9f0a", "#bf5af2", "#ff375f", "#64d2ff", "#5e5ce6", "#ffd60a",
};

QString initialsFor(const QString& name)
{
    const QStringList parts = name.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty())
    {
        return QStringLiteral("?");
    }
    if (parts.size() == 1)
    {
        return parts[0].left(1).toUpper();
    }
    return (parts[0].left(1) + parts[1].left(1)).toUpper();
}

QString colorForKey(const QString& key)
{
    quint32 h = 0;
    for (const QChar& ch : key)
    {
        h = (h * 31u + ch.unicode());
    }
    constexpr size_t count = sizeof(kAvatarColors) / sizeof(kAvatarColors[0]);
    return QLatin1String(kAvatarColors[h % count]);
}

QString normalizeLabel(const QJsonObject& obj)
{
    QString lbl = obj.value(QStringLiteral("formattedType")).toString().trimmed();
    if (lbl.isEmpty())
    {
        lbl = obj.value(QStringLiteral("type")).toString().trimmed();
    }
    if (lbl.isEmpty())
    {
        return QStringLiteral("other");
    }
    return lbl.toLower();
}

QString formatBirthdayDate(int year, int month, int day)
{
    if (month < 1 || month > 12 || day < 1 || day > 31)
    {
        return QString();
    }
    if (year > 0)
    {
        const QDate d(year, month, day);
        if (d.isValid())
        {
            return d.toString(QStringLiteral("MMM d, yyyy"));
        }
    }
    const QDate d(2000, month, day);
    return d.isValid() ? d.toString(QStringLiteral("MMM d")) : QString();
}

bool containsIgnoreCase(const QStringList& values, const QString& needle)
{
    for (const QString& v : values)
    {
        if (v.toLower().contains(needle))
        {
            return true;
        }
    }
    return false;
}

QNetworkRequest authorizedPeopleRequest(const QUrl& url, const QString& accessToken, bool jsonBody = false)
{
    QNetworkRequest req(url);
    req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    if (jsonBody)
    {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(15000);
    return req;
}

QString encodeSegment(const QString& raw)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(raw));
}

QString buildFormattedAddress(const ContactsApiUtil::PostalAddress& a)
{
    if (!a.formatted.trimmed().isEmpty())
    {
        return a.formatted.trimmed();
    }
    QStringList lines;
    if (!a.street.trimmed().isEmpty()) lines.append(a.street.trimmed());
    QStringList cityLine;
    if (!a.city.trimmed().isEmpty()) cityLine.append(a.city.trimmed());
    if (!a.region.trimmed().isEmpty()) cityLine.append(a.region.trimmed());
    if (!a.postalCode.trimmed().isEmpty()) cityLine.append(a.postalCode.trimmed());
    if (!cityLine.isEmpty()) lines.append(cityLine.join(QLatin1Char(' ')));
    if (!a.country.trimmed().isEmpty()) lines.append(a.country.trimmed());
    return lines.join(QLatin1Char('\n'));
}

} // namespace

namespace ContactsApiUtil
{

QList<ContactDetail> parseContactsJson(const QByteArray& raw)
{
    QList<ContactDetail> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }

    const QJsonArray connections = doc.object().value(QStringLiteral("connections")).toArray();
    for (const QJsonValue& val : connections)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject person = val.toObject();
        ContactDetail detail;

        const QString resourceName = person.value(QStringLiteral("resourceName")).toString();
        detail.resourceId =
            resourceName.startsWith(QLatin1String("people/")) ? resourceName.mid(7) : resourceName;
        detail.etag = person.value(QStringLiteral("etag")).toString();
        if (!detail.resourceId.isEmpty())
        {
            detail.webUrl = QStringLiteral("https://contacts.google.com/person/%1")
                                .arg(encodeSegment(detail.resourceId));
        }

        const QJsonArray names = person.value(QStringLiteral("names")).toArray();
        if (!names.isEmpty() && names.first().isObject())
        {
            const QJsonObject n = names.first().toObject();
            detail.name = n.value(QStringLiteral("displayName")).toString().trimmed();
            detail.givenName = n.value(QStringLiteral("givenName")).toString().trimmed();
            detail.middleName = n.value(QStringLiteral("middleName")).toString().trimmed();
            detail.familyName = n.value(QStringLiteral("familyName")).toString().trimmed();
            detail.honorificPrefix = n.value(QStringLiteral("honorificPrefix")).toString().trimmed();
            detail.honorificSuffix = n.value(QStringLiteral("honorificSuffix")).toString().trimmed();
            detail.phoneticGivenName = n.value(QStringLiteral("phoneticGivenName")).toString().trimmed();
            detail.phoneticFamilyName = n.value(QStringLiteral("phoneticFamilyName")).toString().trimmed();
        }

        const QJsonArray nicknames = person.value(QStringLiteral("nicknames")).toArray();
        if (!nicknames.isEmpty() && nicknames.first().isObject())
        {
            detail.nickname = nicknames.first().toObject().value(QStringLiteral("value")).toString().trimmed();
        }

        for (const QJsonValue& emailVal : person.value(QStringLiteral("emailAddresses")).toArray())
        {
            const QJsonObject eo = emailVal.toObject();
            const QString email = eo.value(QStringLiteral("value")).toString().trimmed();
            if (!email.isEmpty())
            {
                if (!detail.emails.contains(email))
                {
                    detail.emails.append(email);
                }
                detail.typedEmails.append({normalizeLabel(eo), email});
            }
        }

        for (const QJsonValue& phoneVal : person.value(QStringLiteral("phoneNumbers")).toArray())
        {
            const QJsonObject po = phoneVal.toObject();
            const QString phone = po.value(QStringLiteral("value")).toString().trimmed();
            if (!phone.isEmpty())
            {
                if (!detail.phones.contains(phone))
                {
                    detail.phones.append(phone);
                }
                detail.typedPhones.append({normalizeLabel(po), phone});
            }
        }

        for (const QJsonValue& urlVal : person.value(QStringLiteral("urls")).toArray())
        {
            const QJsonObject uo = urlVal.toObject();
            const QString u = uo.value(QStringLiteral("value")).toString().trimmed();
            if (!u.isEmpty())
            {
                detail.urls.append({normalizeLabel(uo), u});
            }
        }

        for (const QJsonValue& relVal : person.value(QStringLiteral("relations")).toArray())
        {
            const QJsonObject ro = relVal.toObject();
            const QString personName = ro.value(QStringLiteral("person")).toString().trimmed();
            if (!personName.isEmpty())
            {
                detail.relatedNames.append({normalizeLabel(ro), personName});
            }
        }

        for (const QJsonValue& imVal : person.value(QStringLiteral("imClients")).toArray())
        {
            const QJsonObject io = imVal.toObject();
            const QString user = io.value(QStringLiteral("username")).toString().trimmed();
            if (!user.isEmpty())
            {
                QString proto = io.value(QStringLiteral("formattedProtocol")).toString().trimmed();
                if (proto.isEmpty())
                {
                    proto = io.value(QStringLiteral("protocol")).toString().trimmed();
                }
                detail.imHandles.append({normalizeLabel(io), proto, user});
            }
        }

        const QJsonArray orgs = person.value(QStringLiteral("organizations")).toArray();
        if (!orgs.isEmpty() && orgs.first().isObject())
        {
            const QJsonObject org = orgs.first().toObject();
            detail.organization = org.value(QStringLiteral("name")).toString().trimmed();
            detail.jobTitle = org.value(QStringLiteral("title")).toString().trimmed();
            detail.department = org.value(QStringLiteral("department")).toString().trimmed();
        }

        for (const QJsonValue& addrVal : person.value(QStringLiteral("addresses")).toArray())
        {
            const QJsonObject ao = addrVal.toObject();
            PostalAddress pa;
            pa.label = normalizeLabel(ao);
            pa.street = ao.value(QStringLiteral("streetAddress")).toString().trimmed();
            pa.city = ao.value(QStringLiteral("city")).toString().trimmed();
            pa.region = ao.value(QStringLiteral("region")).toString().trimmed();
            pa.postalCode = ao.value(QStringLiteral("postalCode")).toString().trimmed();
            pa.country = ao.value(QStringLiteral("country")).toString().trimmed();
            pa.formatted = ao.value(QStringLiteral("formattedValue")).toString().trimmed();
            const QString eff = buildFormattedAddress(pa);
            if (!eff.isEmpty())
            {
                pa.formatted = eff;
                detail.typedAddresses.append(pa);
                if (!detail.addresses.contains(eff))
                {
                    detail.addresses.append(eff);
                }
            }
        }

        const QJsonArray bios = person.value(QStringLiteral("biographies")).toArray();
        if (!bios.isEmpty() && bios.first().isObject())
        {
            detail.notes = bios.first().toObject().value(QStringLiteral("value")).toString().trimmed();
        }

        for (const QJsonValue& bdayVal : person.value(QStringLiteral("birthdays")).toArray())
        {
            if (!bdayVal.isObject()) continue;
            const QJsonObject dateObj = bdayVal.toObject().value(QStringLiteral("date")).toObject();
            const int month = dateObj.value(QStringLiteral("month")).toInt(0);
            const int day = dateObj.value(QStringLiteral("day")).toInt(0);
            const int year = dateObj.value(QStringLiteral("year")).toInt(0);
            if (month >= 1 && month <= 12 && day >= 1 && day <= 31)
            {
                detail.birthdayYear = year;
                detail.birthdayMonth = month;
                detail.birthdayDay = day;
                detail.birthday = formatBirthdayDate(year, month, day);
                break;
            }
        }

        for (const QJsonValue& memVal : person.value(QStringLiteral("memberships")).toArray())
        {
            const QString groupId = memVal.toObject()
                                        .value(QStringLiteral("contactGroupMembership"))
                                        .toObject()
                                        .value(QStringLiteral("contactGroupId"))
                                        .toString()
                                        .trimmed();
            if (!groupId.isEmpty() && !detail.groupIds.contains(groupId))
            {
                detail.groupIds.append(groupId);
            }
            if (groupId == QLatin1String("starred"))
            {
                detail.starred = true;
            }
        }

        for (const QJsonValue& photoVal : person.value(QStringLiteral("photos")).toArray())
        {
            const QJsonObject photo = photoVal.toObject();
            if (photo.value(QStringLiteral("default")).toBool(false))
            {
                continue;
            }
            const QString url = photo.value(QStringLiteral("url")).toString().trimmed();
            if (!url.isEmpty())
            {
                detail.photoUrl = url;
                break;
            }
        }

        detail.isCompany = detail.givenName.isEmpty() && detail.familyName.isEmpty() && !detail.organization.isEmpty();

        if (detail.name.isEmpty())
        {
            if (!detail.emails.isEmpty())
            {
                detail.name = detail.emails.first();
            }
            else if (!detail.phones.isEmpty())
            {
                detail.name = detail.phones.first();
            }
            else if (!detail.organization.isEmpty())
            {
                detail.name = detail.organization;
            }
            else
            {
                continue;
            }
        }

        detail.initials = initialsFor(detail.name);
        detail.color = colorForKey(detail.resourceId.isEmpty() ? detail.name : detail.resourceId);
        out.append(detail);
    }

    return out;
}

QString extractNextPageToken(const QByteArray& raw)
{
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return QString();
    }
    return doc.object().value(QStringLiteral("nextPageToken")).toString().trimmed();
}

QList<ContactGroup> parseContactGroupsJson(const QByteArray& raw)
{
    QList<ContactGroup> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }
    for (const QJsonValue& val : doc.object().value(QStringLiteral("contactGroups")).toArray())
    {
        const QJsonObject o = val.toObject();
        const QString gType = o.value(QStringLiteral("groupType")).toString();
        if (gType != QLatin1String("USER_CONTACT_GROUP"))
        {
            continue;
        }
        ContactGroup g;
        g.resourceName = o.value(QStringLiteral("resourceName")).toString().trimmed();
        g.groupId = g.resourceName.startsWith(QLatin1String("contactGroups/"))
                        ? g.resourceName.mid(14)
                        : g.resourceName;
        g.name = o.value(QStringLiteral("formattedName")).toString().trimmed();
        if (g.name.isEmpty())
        {
            g.name = o.value(QStringLiteral("name")).toString().trimmed();
        }
        g.groupType = gType;
        g.memberCount = o.value(QStringLiteral("memberCount")).toInt(0);
        g.etag = o.value(QStringLiteral("etag")).toString();
        if (!g.groupId.isEmpty() && !g.name.isEmpty())
        {
            out.append(g);
        }
    }
    std::sort(out.begin(), out.end(), [](const ContactGroup& a, const ContactGroup& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QByteArray buildPersonPayload(const ContactDetail& contact, bool includeEtag)
{
    QJsonObject obj;
    if (includeEtag && !contact.etag.isEmpty())
    {
        obj.insert(QStringLiteral("etag"), contact.etag);
    }

    if (!contact.givenName.isEmpty() || !contact.middleName.isEmpty() || !contact.familyName.isEmpty() ||
        !contact.honorificPrefix.isEmpty() || !contact.honorificSuffix.isEmpty() ||
        !contact.phoneticGivenName.isEmpty() || !contact.phoneticFamilyName.isEmpty())
    {
        QJsonObject n;
        if (!contact.givenName.isEmpty()) n.insert(QStringLiteral("givenName"), contact.givenName);
        if (!contact.middleName.isEmpty()) n.insert(QStringLiteral("middleName"), contact.middleName);
        if (!contact.familyName.isEmpty()) n.insert(QStringLiteral("familyName"), contact.familyName);
        if (!contact.honorificPrefix.isEmpty()) n.insert(QStringLiteral("honorificPrefix"), contact.honorificPrefix);
        if (!contact.honorificSuffix.isEmpty()) n.insert(QStringLiteral("honorificSuffix"), contact.honorificSuffix);
        if (!contact.phoneticGivenName.isEmpty()) n.insert(QStringLiteral("phoneticGivenName"), contact.phoneticGivenName);
        if (!contact.phoneticFamilyName.isEmpty()) n.insert(QStringLiteral("phoneticFamilyName"), contact.phoneticFamilyName);
        obj.insert(QStringLiteral("names"), QJsonArray{n});
    }

    if (!contact.nickname.isEmpty())
    {
        obj.insert(QStringLiteral("nicknames"), QJsonArray{QJsonObject{{QStringLiteral("value"), contact.nickname}}});
    }

    if (!contact.organization.isEmpty() || !contact.jobTitle.isEmpty() || !contact.department.isEmpty())
    {
        QJsonObject org;
        if (!contact.organization.isEmpty()) org.insert(QStringLiteral("name"), contact.organization);
        if (!contact.jobTitle.isEmpty()) org.insert(QStringLiteral("title"), contact.jobTitle);
        if (!contact.department.isEmpty()) org.insert(QStringLiteral("department"), contact.department);
        obj.insert(QStringLiteral("organizations"), QJsonArray{org});
    }

    QJsonArray phones;
    if (!contact.typedPhones.isEmpty())
    {
        for (const auto& lv : contact.typedPhones)
        {
            if (lv.value.trimmed().isEmpty()) continue;
            phones.append(QJsonObject{
                {QStringLiteral("type"), lv.label.isEmpty() ? QStringLiteral("mobile") : lv.label},
                {QStringLiteral("value"), lv.value.trimmed()},
            });
        }
    }
    else
    {
        for (const QString& p : contact.phones)
        {
            if (p.trimmed().isEmpty()) continue;
            phones.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("mobile")}, {QStringLiteral("value"), p.trimmed()}});
        }
    }
    if (!phones.isEmpty()) obj.insert(QStringLiteral("phoneNumbers"), phones);

    QJsonArray emails;
    if (!contact.typedEmails.isEmpty())
    {
        for (const auto& lv : contact.typedEmails)
        {
            if (lv.value.trimmed().isEmpty()) continue;
            emails.append(QJsonObject{
                {QStringLiteral("type"), lv.label.isEmpty() ? QStringLiteral("home") : lv.label},
                {QStringLiteral("value"), lv.value.trimmed()},
            });
        }
    }
    else
    {
        for (const QString& e : contact.emails)
        {
            if (e.trimmed().isEmpty()) continue;
            emails.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("home")}, {QStringLiteral("value"), e.trimmed()}});
        }
    }
    if (!emails.isEmpty()) obj.insert(QStringLiteral("emailAddresses"), emails);

    QJsonArray urls;
    for (const auto& lv : contact.urls)
    {
        if (lv.value.trimmed().isEmpty()) continue;
        urls.append(QJsonObject{
            {QStringLiteral("type"), lv.label.isEmpty() ? QStringLiteral("home") : lv.label},
            {QStringLiteral("value"), lv.value.trimmed()},
        });
    }
    if (!urls.isEmpty()) obj.insert(QStringLiteral("urls"), urls);

    QJsonArray rels;
    for (const auto& lv : contact.relatedNames)
    {
        if (lv.value.trimmed().isEmpty()) continue;
        rels.append(QJsonObject{
            {QStringLiteral("type"), lv.label.isEmpty() ? QStringLiteral("other") : lv.label},
            {QStringLiteral("person"), lv.value.trimmed()},
        });
    }
    if (!rels.isEmpty()) obj.insert(QStringLiteral("relations"), rels);

    QJsonArray ims;
    for (const auto& im : contact.imHandles)
    {
        if (im.username.trimmed().isEmpty()) continue;
        QJsonObject o{
            {QStringLiteral("type"), im.label.isEmpty() ? QStringLiteral("home") : im.label},
            {QStringLiteral("username"), im.username.trimmed()},
        };
        if (!im.protocol.trimmed().isEmpty())
        {
            o.insert(QStringLiteral("protocol"), im.protocol.trimmed());
        }
        ims.append(o);
    }
    if (!ims.isEmpty()) obj.insert(QStringLiteral("imClients"), ims);

    QJsonArray addrs;
    for (const auto& pa : contact.typedAddresses)
    {
        if (pa.street.isEmpty() && pa.city.isEmpty() && pa.region.isEmpty() &&
            pa.postalCode.isEmpty() && pa.country.isEmpty() && pa.formatted.isEmpty())
        {
            continue;
        }
        QJsonObject ao;
        ao.insert(QStringLiteral("type"), pa.label.isEmpty() ? QStringLiteral("home") : pa.label);
        if (!pa.street.isEmpty()) ao.insert(QStringLiteral("streetAddress"), pa.street);
        if (!pa.city.isEmpty()) ao.insert(QStringLiteral("city"), pa.city);
        if (!pa.region.isEmpty()) ao.insert(QStringLiteral("region"), pa.region);
        if (!pa.postalCode.isEmpty()) ao.insert(QStringLiteral("postalCode"), pa.postalCode);
        if (!pa.country.isEmpty()) ao.insert(QStringLiteral("country"), pa.country);
        addrs.append(ao);
    }
    if (!addrs.isEmpty()) obj.insert(QStringLiteral("addresses"), addrs);

    if (contact.birthdayMonth >= 1 && contact.birthdayMonth <= 12 &&
        contact.birthdayDay >= 1 && contact.birthdayDay <= 31)
    {
        QJsonObject d{
            {QStringLiteral("month"), contact.birthdayMonth},
            {QStringLiteral("day"), contact.birthdayDay},
        };
        if (contact.birthdayYear > 0)
        {
            d.insert(QStringLiteral("year"), contact.birthdayYear);
        }
        obj.insert(QStringLiteral("birthdays"), QJsonArray{QJsonObject{{QStringLiteral("date"), d}}});
    }

    if (!contact.notes.isEmpty())
    {
        obj.insert(QStringLiteral("biographies"),
                   QJsonArray{QJsonObject{{QStringLiteral("value"), contact.notes},
                                          {QStringLiteral("contentType"), QStringLiteral("TEXT_PLAIN")}}});
    }

    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QList<ContactDetail> filterContacts(const QList<ContactDetail>& contacts, const QString& query, bool starredOnly)
{
    const QString needle = query.trimmed().toLower();
    QList<ContactDetail> out;
    for (const ContactDetail& contact : contacts)
    {
        if (starredOnly && !contact.starred)
        {
            continue;
        }
        if (needle.isEmpty())
        {
            out.append(contact);
            continue;
        }
        const bool match = contact.name.toLower().contains(needle) ||
                           contact.organization.toLower().contains(needle) ||
                           contact.jobTitle.toLower().contains(needle) ||
                           contact.department.toLower().contains(needle) ||
                           contact.nickname.toLower().contains(needle) ||
                           contact.notes.toLower().contains(needle) ||
                           containsIgnoreCase(contact.emails, needle) ||
                           containsIgnoreCase(contact.phones, needle) ||
                           containsIgnoreCase(contact.addresses, needle);
        if (match)
        {
            out.append(contact);
        }
    }
    return out;
}

QString formatDisplayName(const ContactDetail& contact, bool firstBeforeLast)
{
    if (contact.isCompany && !contact.organization.isEmpty())
    {
        return contact.organization;
    }
    if (!firstBeforeLast && !contact.familyName.isEmpty())
    {
        if (!contact.givenName.isEmpty())
        {
            return QStringLiteral("%1, %2").arg(contact.familyName, contact.givenName);
        }
        return contact.familyName;
    }
    if (!contact.name.isEmpty())
    {
        return contact.name;
    }
    if (!contact.givenName.isEmpty() || !contact.familyName.isEmpty())
    {
        return (contact.givenName + QLatin1Char(' ') + contact.familyName).trimmed();
    }
    return contact.organization;
}

QString sortKey(const ContactDetail& contact, bool sortByLastName)
{
    if (contact.isCompany && !contact.organization.isEmpty())
    {
        return contact.organization.toLower();
    }
    if (sortByLastName && !contact.familyName.isEmpty())
    {
        return (contact.familyName + QLatin1Char(' ') + contact.givenName).trimmed().toLower();
    }
    if (!contact.givenName.isEmpty())
    {
        return (contact.givenName + QLatin1Char(' ') + contact.familyName).trimmed().toLower();
    }
    return contact.name.trimmed().toLower();
}

QString sectionLetter(const ContactDetail& contact, bool sortByLastName)
{
    const QString key = sortKey(contact, sortByLastName).trimmed();
    if (key.isEmpty())
    {
        return QStringLiteral("#");
    }
    const QChar first = key.at(0).toUpper();
    return first.isLetter() ? QString(first) : QStringLiteral("#");
}

} // namespace ContactsApiUtil

ContactsClient::ContactsClient(QObject* parent) : QObject(parent), m_tokenStore(this)
{
}

bool ContactsClient::ensureWriteAccess()
{
    m_tokenStore.reload();
    if (!m_tokenStore.contactsEnabled())
    {
        emit errorOccurred(QStringLiteral("Google Contacts is not connected."));
        return false;
    }
    if (!m_tokenStore.hasContactsWriteScope())
    {
        emit errorOccurred(QStringLiteral("Google Contacts is read-only. Reconnect Google in Internet Accounts."));
        return false;
    }
    return true;
}

void ContactsClient::refresh()
{
    m_tokenStore.reload();
    if (!m_tokenStore.contactsEnabled())
    {
        m_contacts.clear();
        m_groups.clear();
        emit dataChanged();
        emit errorOccurred(m_tokenStore.hasToken()
                               ? QStringLiteral("Google Contacts is turned off in Internet Accounts.")
                               : QStringLiteral("Google account is not connected."));
        return;
    }

    emit loadingChanged(true);
    emit statusChanged(QStringLiteral("Syncing contacts\u2026"));

    m_syncGeneration += 1;
    const int gen = m_syncGeneration;
    m_accumulatedContacts.clear();

    m_tokenStore.ensureValidToken(m_network, [this, gen](bool ok, const QString& accessToken, const QString& error) {
        if (gen != m_syncGeneration) return;
        if (!ok)
        {
            emit loadingChanged(false);
            emit errorOccurred(error);
            return;
        }
        fetchGroups(gen, accessToken);
        fetchConnectionsPage(gen, accessToken, QString(), 0);
    });
}

void ContactsClient::fetchGroups(int generation, const QString& accessToken)
{
    const QUrl url(QStringLiteral("%1/contactGroups?pageSize=200").arg(QLatin1String(kPeopleBaseUrl)));
    QNetworkReply* reply = m_network.get(authorizedPeopleRequest(url, accessToken));
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation]() {
        reply->deleteLater();
        if (generation != m_syncGeneration) return;
        if (reply->error() == QNetworkReply::NoError)
        {
            m_groups = ContactsApiUtil::parseContactGroupsJson(reply->readAll());
            emit dataChanged();
        }
    });
}

void ContactsClient::fetchConnectionsPage(int generation, const QString& accessToken,
                                          const QString& pageToken, int pageCount)
{
    QUrl url(QStringLiteral("%1/people/me/connections").arg(QLatin1String(kPeopleBaseUrl)));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("personFields"), QLatin1String(kPersonFields));
    q.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("500"));
    q.addQueryItem(QStringLiteral("sortOrder"), QStringLiteral("FIRST_NAME_ASCENDING"));
    if (!pageToken.isEmpty())
    {
        q.addQueryItem(QStringLiteral("pageToken"), pageToken);
    }
    url.setQuery(q);

    QNetworkReply* reply = m_network.get(authorizedPeopleRequest(url, accessToken));
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, accessToken, pageCount]() {
        reply->deleteLater();
        if (generation != m_syncGeneration) return;
        if (reply->error() != QNetworkReply::NoError)
        {
            emit loadingChanged(false);
            emit errorOccurred(QStringLiteral("Failed to load contacts: %1").arg(reply->errorString()));
            return;
        }
        const QByteArray raw = reply->readAll();
        m_accumulatedContacts.append(ContactsApiUtil::parseContactsJson(raw));
        const QString nextToken = ContactsApiUtil::extractNextPageToken(raw);
        if (!nextToken.isEmpty() && pageCount + 1 < kMaxPages)
        {
            fetchConnectionsPage(generation, accessToken, nextToken, pageCount + 1);
            return;
        }
        m_contacts = m_accumulatedContacts;
        emit loadingChanged(false);
        emit dataChanged();
        emit statusChanged(QStringLiteral("Loaded %1 contacts.").arg(m_contacts.size()));
    });
}

void ContactsClient::createContact(const ContactsApiUtil::ContactDetail& draft,
                                   std::function<void(const QString& newResourceId)> onCreated,
                                   bool refreshAfter)
{
    if (!ensureWriteAccess()) return;
    const QByteArray payload = ContactsApiUtil::buildPersonPayload(draft, false);
    m_tokenStore.ensureValidToken(
        m_network, [this, payload, onCreated = std::move(onCreated), refreshAfter](
                       bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/people:createContact").arg(QLatin1String(kPeopleBaseUrl)));
            QNetworkReply* reply = m_network.post(authorizedPeopleRequest(url, accessToken, true), payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply, onCreated, refreshAfter]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not create contact: %1").arg(reply->errorString()));
                    return;
                }
                const QString resName =
                    QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("resourceName")).toString();
                const QString resId = resName.startsWith(QLatin1String("people/")) ? resName.mid(7) : resName;
                if (onCreated && !resId.isEmpty()) onCreated(resId);
                if (!resId.isEmpty()) emit contactCreated(resId);
                emit statusChanged(QStringLiteral("Contact created."));
                if (refreshAfter) refresh();
            });
        });
}

void ContactsClient::updateContact(const ContactsApiUtil::ContactDetail& updated)
{
    if (updated.resourceId.isEmpty() || !ensureWriteAccess()) return;
    const QByteArray payload = ContactsApiUtil::buildPersonPayload(updated, true);
    m_tokenStore.ensureValidToken(
        m_network, [this, id = updated.resourceId, payload](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/people/%2:updateContact?updatePersonFields=%3")
                               .arg(QLatin1String(kPeopleBaseUrl), encodeSegment(id),
                                    QLatin1String(kUpdatePersonFields)));
            QNetworkReply* reply =
                m_network.sendCustomRequest(authorizedPeopleRequest(url, accessToken, true), "PATCH", payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not update contact: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Contact updated."));
                refresh();
            });
        });
}

void ContactsClient::deleteContact(const QString& resourceId)
{
    if (resourceId.isEmpty() || !ensureWriteAccess()) return;
    m_tokenStore.ensureValidToken(
        m_network, [this, resourceId](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/people/%2:deleteContact")
                               .arg(QLatin1String(kPeopleBaseUrl), encodeSegment(resourceId)));
            QNetworkReply* reply = m_network.deleteResource(authorizedPeopleRequest(url, accessToken));
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not delete contact: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Contact deleted."));
                refresh();
            });
        });
}

void ContactsClient::setContactStarred(const QString& resourceId, bool starred)
{
    modifyGroupMembership(QStringLiteral("starred"), resourceId, starred);
}

void ContactsClient::createGroup(const QString& name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || !ensureWriteAccess()) return;
    const QByteArray payload =
        QJsonDocument(QJsonObject{{QStringLiteral("contactGroup"), QJsonObject{{QStringLiteral("name"), trimmed}}}})
            .toJson(QJsonDocument::Compact);
    m_tokenStore.ensureValidToken(
        m_network, [this, payload](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/contactGroups").arg(QLatin1String(kPeopleBaseUrl)));
            QNetworkReply* reply = m_network.post(authorizedPeopleRequest(url, accessToken, true), payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not create list: %1").arg(reply->errorString()));
                    return;
                }
                const QString resName =
                    QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("resourceName")).toString();
                const QString gId = resName.startsWith(QLatin1String("contactGroups/")) ? resName.mid(14) : resName;
                if (!gId.isEmpty()) emit groupCreated(gId);
                emit statusChanged(QStringLiteral("List created."));
                refresh();
            });
        });
}

void ContactsClient::renameGroup(const QString& groupId, const QString& newName, const QString& etag)
{
    const QString trimmed = newName.trimmed();
    if (groupId.isEmpty() || trimmed.isEmpty() || !ensureWriteAccess()) return;
    QJsonObject grp{{QStringLiteral("name"), trimmed}};
    if (!etag.isEmpty()) grp.insert(QStringLiteral("etag"), etag);
    const QByteArray payload =
        QJsonDocument(QJsonObject{{QStringLiteral("contactGroup"), grp}}).toJson(QJsonDocument::Compact);
    m_tokenStore.ensureValidToken(
        m_network, [this, groupId, payload](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/contactGroups/%2")
                               .arg(QLatin1String(kPeopleBaseUrl), encodeSegment(groupId)));
            QNetworkReply* reply = m_network.put(authorizedPeopleRequest(url, accessToken, true), payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not rename list: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("List renamed."));
                refresh();
            });
        });
}

void ContactsClient::deleteGroup(const QString& groupId)
{
    if (groupId.isEmpty() || !ensureWriteAccess()) return;
    m_tokenStore.ensureValidToken(
        m_network, [this, groupId](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/contactGroups/%2?deleteContacts=false")
                               .arg(QLatin1String(kPeopleBaseUrl), encodeSegment(groupId)));
            QNetworkReply* reply = m_network.deleteResource(authorizedPeopleRequest(url, accessToken));
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not delete list: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("List deleted."));
                refresh();
            });
        });
}

void ContactsClient::modifyGroupMembership(const QString& groupId, const QString& resourceId, bool add)
{
    if (groupId.isEmpty() || resourceId.isEmpty() || !ensureWriteAccess()) return;
    const QString field = add ? QStringLiteral("resourceNamesToAdd") : QStringLiteral("resourceNamesToRemove");
    const QByteArray payload =
        QJsonDocument(QJsonObject{{field, QJsonArray{QStringLiteral("people/%1").arg(resourceId)}}})
            .toJson(QJsonDocument::Compact);
    m_tokenStore.ensureValidToken(
        m_network, [this, groupId, payload, add](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/contactGroups/%2/members:modify")
                               .arg(QLatin1String(kPeopleBaseUrl), encodeSegment(groupId)));
            QNetworkReply* reply = m_network.post(authorizedPeopleRequest(url, accessToken, true), payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply, add]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not update list membership: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(add ? QStringLiteral("Added to list.") : QStringLiteral("Removed from list."));
                refresh();
            });
        });
}

void ContactsClient::updateContactPhoto(const QString& resourceId, const QByteArray& imageBytes)
{
    if (resourceId.isEmpty() || imageBytes.isEmpty() || !ensureWriteAccess()) return;
    if (imageBytes.size() > kMaxPhotoBytes)
    {
        emit errorOccurred(QStringLiteral("Photo exceeds 4 MB limit."));
        return;
    }
    const QByteArray payload =
        QJsonDocument(QJsonObject{{QStringLiteral("photoBytes"), QString::fromLatin1(imageBytes.toBase64())}})
            .toJson(QJsonDocument::Compact);
    m_tokenStore.ensureValidToken(
        m_network, [this, resourceId, payload](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/people/%2:updateContactPhoto")
                               .arg(QLatin1String(kPeopleBaseUrl), encodeSegment(resourceId)));
            QNetworkReply* reply =
                m_network.sendCustomRequest(authorizedPeopleRequest(url, accessToken, true), "PATCH", payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not update photo: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Photo updated."));
                refresh();
            });
        });
}

void ContactsClient::deleteContactPhoto(const QString& resourceId)
{
    if (resourceId.isEmpty() || !ensureWriteAccess()) return;
    m_tokenStore.ensureValidToken(
        m_network, [this, resourceId](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QUrl url(QStringLiteral("%1/people/%2:deleteContactPhoto")
                               .arg(QLatin1String(kPeopleBaseUrl), encodeSegment(resourceId)));
            QNetworkReply* reply = m_network.deleteResource(authorizedPeopleRequest(url, accessToken));
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not remove photo: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Photo removed."));
                refresh();
            });
        });
}

void ContactsClient::fetchPhoto(const QString& url, std::function<void(const QPixmap& pixmap)> done)
{
    const QUrl parsed(url);
    if (url.isEmpty() || !isSafeHttpsUrl(parsed))
    {
        done(QPixmap());
        return;
    }
    if (m_photoCache.contains(url))
    {
        done(m_photoCache.value(url));
        return;
    }
    QNetworkRequest req{parsed};
    req.setTransferTimeout(10000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply* reply = m_network.get(req);
    auto buf = std::make_shared<QByteArray>();
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, this, [reply, buf, tooLarge]() {
        if (*tooLarge)
        {
            return;
        }
        const QVariant lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
        if (lenVar.isValid() && lenVar.toLongLong() > kMaxPhotoBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
            return;
        }
        buf->append(reply->readAll());
        if (buf->size() > kMaxPhotoBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, buf, tooLarge, done = std::move(done)]() {
        if (!*tooLarge)
        {
            buf->append(reply->readAll());
            if (buf->size() > kMaxPhotoBytes)
            {
                *tooLarge = true;
                buf->clear();
            }
        }
        const bool ok = !*tooLarge && reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        QPixmap pix;
        if (ok)
        {
            pix.loadFromData(*buf);
            if (!pix.isNull())
            {
                m_photoCache.insert(url, pix);
            }
        }
        done(pix);
    });
}

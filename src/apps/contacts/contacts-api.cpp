#include "contacts-api.hpp"
#include "google-token.hpp"
#include "oauth-common.hpp"

#include <QBuffer>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <cstring>
#include <memory>

namespace
{

constexpr qint64 kMaxPhotoBytes = 4 * 1024 * 1024;
constexpr qint64 kMaxApiResponseBytes = 10 * 1024 * 1024;
constexpr int kMaxPages = 10;

bool isAllowedGooglePhotoUrl(const QUrl& u)
{
    if (!u.isValid() || u.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0 ||
        !u.userInfo().isEmpty() || (u.port() != -1 && u.port() != 443))
    {
        return false;
    }
    const QString host = u.host().toLower();
    return host == QLatin1String("googleusercontent.com") ||
           host.endsWith(QLatin1String(".googleusercontent.com")) ||
           host == QLatin1String("ggpht.com") ||
           host.endsWith(QLatin1String(".ggpht.com"));
}

bool isAllowedMicrosoftPhotoUrl(const QUrl& u)
{
    if (!u.isValid() || u.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0 ||
        !u.userInfo().isEmpty() || (u.port() != -1 && u.port() != 443))
    {
        return false;
    }
    return u.host().compare(QLatin1String("graph.microsoft.com"), Qt::CaseInsensitive) == 0 &&
           u.path().startsWith(QLatin1String("/v1.0/me/contacts/"), Qt::CaseInsensitive) &&
           u.path().endsWith(QLatin1String("/photo/$value"), Qt::CaseInsensitive);
}

const char* const kPeopleBaseUrl = "https://people.googleapis.com/v1";
const char* const kGraphContactsBaseUrl = "https://graph.microsoft.com/v1.0/me";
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
    if (!url.isValid() || url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0)
    {
        return QNetworkRequest();
    }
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

QString extractGraphError(const QByteArray& body, const QString& fallback)
{
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject())
    {
        const QString msg = doc.object().value(QStringLiteral("error")).toObject()
                                .value(QStringLiteral("message")).toString().trimmed();
        if (!msg.isEmpty())
        {
            return msg;
        }
    }
    return fallback;
}

QByteArray detectImageContentType(const QByteArray& bytes)
{
    if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
    {
        return "image/png";
    }
    if (bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a"))
    {
        return "image/gif";
    }
    return "image/jpeg";
}

QJsonObject buildGraphAddress(const ContactsApiUtil::PostalAddress& pa)
{
    QJsonObject o;
    if (!pa.street.trimmed().isEmpty()) o.insert(QStringLiteral("street"), pa.street.trimmed());
    if (!pa.city.trimmed().isEmpty()) o.insert(QStringLiteral("city"), pa.city.trimmed());
    if (!pa.region.trimmed().isEmpty()) o.insert(QStringLiteral("state"), pa.region.trimmed());
    if (!pa.postalCode.trimmed().isEmpty()) o.insert(QStringLiteral("postalCode"), pa.postalCode.trimmed());
    if (!pa.country.trimmed().isEmpty()) o.insert(QStringLiteral("countryOrRegion"), pa.country.trimmed());
    return o;
}

} // namespace

namespace ContactsApiUtil
{

bool isLocalId(const QString& id)
{
    return id.startsWith(QLatin1String(kLocalIdPrefix));
}

QString makeLocalId(const QString& rawId)
{
    if (rawId.isEmpty()) return {};
    return isLocalId(rawId) ? rawId : (QLatin1String(kLocalIdPrefix) + rawId);
}

QString stripLocalIdPrefix(const QString& id)
{
    return isLocalId(id) ? id.mid(static_cast<qsizetype>(std::strlen(kLocalIdPrefix))) : id;
}

bool isMicrosoftId(const QString& id)
{
    return id.startsWith(QLatin1String(kMicrosoftIdPrefix));
}

QString makeMicrosoftId(const QString& rawId)
{
    if (rawId.isEmpty())
    {
        return {};
    }
    return isMicrosoftId(rawId) ? rawId : (QLatin1String(kMicrosoftIdPrefix) + rawId);
}

QString stripMicrosoftIdPrefix(const QString& id)
{
    return isMicrosoftId(id) ? id.mid(static_cast<qsizetype>(std::strlen(kMicrosoftIdPrefix))) : id;
}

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

QList<ContactDetail> parseMicrosoftContactsJson(const QByteArray& raw)
{
    QList<ContactDetail> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }

    const QJsonArray items = doc.object().value(QStringLiteral("value")).toArray();
    for (const QJsonValue& val : items)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString rawId = obj.value(QStringLiteral("id")).toString().trimmed();
        if (rawId.isEmpty())
        {
            continue;
        }

        ContactDetail d;
        d.provider = ContactProvider::Microsoft;
        d.resourceId = makeMicrosoftId(rawId);
        d.etag = obj.value(QStringLiteral("changeKey")).toString();
        d.webUrl = QStringLiteral("https://outlook.live.com/people/");
        d.photoUrl = QStringLiteral("%1/contacts/%2/photo/$value")
                         .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId));

        d.name = obj.value(QStringLiteral("displayName")).toString().trimmed();
        d.givenName = obj.value(QStringLiteral("givenName")).toString().trimmed();
        d.middleName = obj.value(QStringLiteral("middleName")).toString().trimmed();
        d.familyName = obj.value(QStringLiteral("surname")).toString().trimmed();
        d.honorificPrefix = obj.value(QStringLiteral("title")).toString().trimmed();
        d.honorificSuffix = obj.value(QStringLiteral("generation")).toString().trimmed();
        d.phoneticGivenName = obj.value(QStringLiteral("yomiGivenName")).toString().trimmed();
        d.phoneticFamilyName = obj.value(QStringLiteral("yomiSurname")).toString().trimmed();
        d.nickname = obj.value(QStringLiteral("nickName")).toString().trimmed();
        d.organization = obj.value(QStringLiteral("companyName")).toString().trimmed();
        d.jobTitle = obj.value(QStringLiteral("jobTitle")).toString().trimmed();
        d.department = obj.value(QStringLiteral("department")).toString().trimmed();
        d.notes = obj.value(QStringLiteral("personalNotes")).toString().trimmed();

        for (const QJsonValue& ev : obj.value(QStringLiteral("emailAddresses")).toArray())
        {
            const QJsonObject eo = ev.toObject();
            const QString addr = eo.value(QStringLiteral("address")).toString().trimmed();
            if (!addr.isEmpty())
            {
                if (!d.emails.contains(addr)) d.emails.append(addr);
                d.typedEmails.append({QStringLiteral("other"), addr});
            }
        }

        const QString mobile = obj.value(QStringLiteral("mobilePhone")).toString().trimmed();
        if (!mobile.isEmpty())
        {
            d.phones.append(mobile);
            d.typedPhones.append({QStringLiteral("mobile"), mobile});
        }
        for (const QJsonValue& pv : obj.value(QStringLiteral("homePhones")).toArray())
        {
            const QString phone = pv.toString().trimmed();
            if (!phone.isEmpty())
            {
                if (!d.phones.contains(phone)) d.phones.append(phone);
                d.typedPhones.append({QStringLiteral("home"), phone});
            }
        }
        for (const QJsonValue& pv : obj.value(QStringLiteral("businessPhones")).toArray())
        {
            const QString phone = pv.toString().trimmed();
            if (!phone.isEmpty())
            {
                if (!d.phones.contains(phone)) d.phones.append(phone);
                d.typedPhones.append({QStringLiteral("work"), phone});
            }
        }

        auto addAddr = [&](const char* key, const QString& label) {
            const QJsonObject ao = obj.value(QLatin1String(key)).toObject();
            if (ao.isEmpty()) return;
            PostalAddress pa;
            pa.label = label;
            pa.street = ao.value(QStringLiteral("street")).toString().trimmed();
            pa.city = ao.value(QStringLiteral("city")).toString().trimmed();
            pa.region = ao.value(QStringLiteral("state")).toString().trimmed();
            pa.postalCode = ao.value(QStringLiteral("postalCode")).toString().trimmed();
            pa.country = ao.value(QStringLiteral("countryOrRegion")).toString().trimmed();
            const QString eff = buildFormattedAddress(pa);
            if (!eff.isEmpty())
            {
                pa.formatted = eff;
                d.typedAddresses.append(pa);
                if (!d.addresses.contains(eff)) d.addresses.append(eff);
            }
        };
        addAddr("homeAddress", QStringLiteral("home"));
        addAddr("businessAddress", QStringLiteral("work"));
        addAddr("otherAddress", QStringLiteral("other"));

        const QString web = obj.value(QStringLiteral("businessHomePage")).toString().trimmed();
        if (!web.isEmpty())
        {
            d.urls.append({QStringLiteral("work"), web});
        }

        for (const QJsonValue& imv : obj.value(QStringLiteral("imAddresses")).toArray())
        {
            const QString u = imv.toString().trimmed();
            if (!u.isEmpty())
            {
                d.imHandles.append({QStringLiteral("other"), QString(), u});
            }
        }

        const QString bdayRaw = obj.value(QStringLiteral("birthday")).toString().trimmed().left(10);
        if (!bdayRaw.isEmpty())
        {
            const QDate bd = QDate::fromString(bdayRaw, QStringLiteral("yyyy-MM-dd"));
            if (bd.isValid())
            {
                d.birthdayYear = (bd.year() == 1604) ? 0 : bd.year();
                d.birthdayMonth = bd.month();
                d.birthdayDay = bd.day();
                d.birthday = formatBirthdayDate(d.birthdayYear, d.birthdayMonth, d.birthdayDay);
            }
        }

        for (const QJsonValue& cv : obj.value(QStringLiteral("categories")).toArray())
        {
            const QString cat = cv.toString().trimmed();
            if (!cat.isEmpty() && !d.categories.contains(cat))
            {
                d.categories.append(cat);
            }
            if (cat.compare(QLatin1String("Starred"), Qt::CaseInsensitive) == 0 ||
                cat.compare(QLatin1String("Favorites"), Qt::CaseInsensitive) == 0)
            {
                d.starred = true;
            }
        }

        const QString parentFolder = obj.value(QStringLiteral("parentFolderId")).toString().trimmed();
        if (!parentFolder.isEmpty())
        {
            d.groupIds.append(makeMicrosoftId(parentFolder));
        }

        d.isCompany = d.givenName.isEmpty() && d.familyName.isEmpty() && !d.organization.isEmpty();
        if (d.name.isEmpty())
        {
            const QString joined = (d.givenName + QLatin1Char(' ') + d.familyName).trimmed();
            if (!joined.isEmpty()) d.name = joined;
            else if (!d.emails.isEmpty()) d.name = d.emails.first();
            else if (!d.phones.isEmpty()) d.name = d.phones.first();
            else if (!d.organization.isEmpty()) d.name = d.organization;
            else continue;
        }
        d.initials = initialsFor(d.name);
        d.color = colorForKey(d.resourceId);
        out.append(d);
    }
    return out;
}

QString extractMicrosoftNextLink(const QByteArray& raw)
{
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return QString();
    }
    const QString next = doc.object().value(QStringLiteral("@odata.nextLink")).toString().trimmed();
    if (next.isEmpty())
    {
        return QString();
    }
    const QUrl u(next);
    if (!isSafeHttpsUrl(u) || !u.userInfo().isEmpty() || (u.port() != -1 && u.port() != 443) ||
        u.host().compare(QLatin1String("graph.microsoft.com"), Qt::CaseInsensitive) != 0 ||
        !u.path().startsWith(QLatin1String("/v1.0/me/contacts"), Qt::CaseInsensitive))
    {
        return QString();
    }
    return next;
}

QList<ContactGroup> parseMicrosoftContactFoldersJson(const QByteArray& raw)
{
    QList<ContactGroup> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }
    for (const QJsonValue& val : doc.object().value(QStringLiteral("value")).toArray())
    {
        const QJsonObject o = val.toObject();
        const QString rawId = o.value(QStringLiteral("id")).toString().trimmed();
        const QString name = o.value(QStringLiteral("displayName")).toString().trimmed();
        if (rawId.isEmpty() || name.isEmpty())
        {
            continue;
        }
        ContactGroup g;
        g.provider = ContactProvider::Microsoft;
        g.resourceName = QStringLiteral("contactFolders/%1").arg(rawId);
        g.groupId = makeMicrosoftId(rawId);
        g.name = name;
        g.groupType = QStringLiteral("MICROSOFT_CONTACT_FOLDER");
        out.append(g);
    }
    std::sort(out.begin(), out.end(), [](const ContactGroup& a, const ContactGroup& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QByteArray buildMicrosoftContactPayload(const ContactDetail& contact)
{
    QJsonObject obj;
    if (!contact.givenName.isEmpty()) obj.insert(QStringLiteral("givenName"), contact.givenName);
    if (!contact.middleName.isEmpty()) obj.insert(QStringLiteral("middleName"), contact.middleName);
    if (!contact.familyName.isEmpty()) obj.insert(QStringLiteral("surname"), contact.familyName);
    if (!contact.honorificPrefix.isEmpty()) obj.insert(QStringLiteral("title"), contact.honorificPrefix);
    if (!contact.honorificSuffix.isEmpty()) obj.insert(QStringLiteral("generation"), contact.honorificSuffix);
    if (!contact.phoneticGivenName.isEmpty()) obj.insert(QStringLiteral("yomiGivenName"), contact.phoneticGivenName);
    if (!contact.phoneticFamilyName.isEmpty()) obj.insert(QStringLiteral("yomiSurname"), contact.phoneticFamilyName);
    if (!contact.nickname.isEmpty()) obj.insert(QStringLiteral("nickName"), contact.nickname);

    QString display = contact.name.trimmed();
    if (display.isEmpty())
    {
        display = (contact.givenName + QLatin1Char(' ') + contact.familyName).trimmed();
    }
    if (display.isEmpty())
    {
        display = contact.organization.trimmed();
    }
    if (!display.isEmpty()) obj.insert(QStringLiteral("displayName"), display);

    if (!contact.organization.isEmpty()) obj.insert(QStringLiteral("companyName"), contact.organization);
    if (!contact.jobTitle.isEmpty()) obj.insert(QStringLiteral("jobTitle"), contact.jobTitle);
    if (!contact.department.isEmpty()) obj.insert(QStringLiteral("department"), contact.department);
    if (!contact.notes.isEmpty()) obj.insert(QStringLiteral("personalNotes"), contact.notes);

    QJsonArray emails;
    if (!contact.typedEmails.isEmpty())
    {
        for (const auto& lv : contact.typedEmails)
        {
            if (lv.value.trimmed().isEmpty()) continue;
            emails.append(QJsonObject{
                {QStringLiteral("address"), lv.value.trimmed()},
                {QStringLiteral("name"), display.isEmpty() ? lv.value.trimmed() : display},
            });
        }
    }
    else
    {
        for (const QString& e : contact.emails)
        {
            if (e.trimmed().isEmpty()) continue;
            emails.append(QJsonObject{
                {QStringLiteral("address"), e.trimmed()},
                {QStringLiteral("name"), display.isEmpty() ? e.trimmed() : display},
            });
        }
    }
    obj.insert(QStringLiteral("emailAddresses"), emails);

    QString mobilePhone;
    QJsonArray homePhones;
    QJsonArray businessPhones;
    auto pushPhone = [&](const QString& label, const QString& rawVal) {
        const QString p = rawVal.trimmed();
        if (p.isEmpty()) return;
        const QString lbl = label.trimmed().toLower();
        if (lbl == QLatin1String("home"))
        {
            if (homePhones.size() < 2) homePhones.append(p);
        }
        else if (lbl == QLatin1String("work") || lbl == QLatin1String("business"))
        {
            if (businessPhones.size() < 2) businessPhones.append(p);
        }
        else if (mobilePhone.isEmpty())
        {
            mobilePhone = p;
        }
        else if (businessPhones.size() < 2)
        {
            businessPhones.append(p);
        }
    };
    if (!contact.typedPhones.isEmpty())
    {
        for (const auto& lv : contact.typedPhones) pushPhone(lv.label, lv.value);
    }
    else
    {
        for (const QString& p : contact.phones) pushPhone(QStringLiteral("mobile"), p);
    }
    if (!mobilePhone.isEmpty()) obj.insert(QStringLiteral("mobilePhone"), mobilePhone);
    obj.insert(QStringLiteral("homePhones"), homePhones);
    obj.insert(QStringLiteral("businessPhones"), businessPhones);

    for (const auto& pa : contact.typedAddresses)
    {
        const QJsonObject ao = buildGraphAddress(pa);
        if (ao.isEmpty()) continue;
        const QString lbl = pa.label.trimmed().toLower();
        if (lbl == QLatin1String("work") || lbl == QLatin1String("business"))
            obj.insert(QStringLiteral("businessAddress"), ao);
        else if (lbl == QLatin1String("other"))
            obj.insert(QStringLiteral("otherAddress"), ao);
        else
            obj.insert(QStringLiteral("homeAddress"), ao);
    }

    if (!contact.urls.isEmpty() && !contact.urls.first().value.trimmed().isEmpty())
    {
        obj.insert(QStringLiteral("businessHomePage"), contact.urls.first().value.trimmed());
    }

    if (!contact.imHandles.isEmpty())
    {
        QJsonArray ims;
        for (const auto& im : contact.imHandles)
        {
            if (!im.username.trimmed().isEmpty()) ims.append(im.username.trimmed());
        }
        if (!ims.isEmpty()) obj.insert(QStringLiteral("imAddresses"), ims);
    }

    if (contact.birthdayMonth >= 1 && contact.birthdayMonth <= 12 &&
        contact.birthdayDay >= 1 && contact.birthdayDay <= 31)
    {
        const int yr = contact.birthdayYear > 0 ? contact.birthdayYear : 1604;
        const QDate bd(yr, contact.birthdayMonth, contact.birthdayDay);
        if (bd.isValid())
        {
            obj.insert(QStringLiteral("birthday"), bd.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00Z"));
        }
    }

    QStringList cats;
    for (const QString& c : contact.categories)
    {
        if (c.compare(QLatin1String("Starred"), Qt::CaseInsensitive) != 0)
        {
            cats.append(c);
        }
    }
    if (contact.starred)
    {
        cats.append(QStringLiteral("Starred"));
    }
    if (!cats.isEmpty() || !contact.categories.isEmpty())
    {
        obj.insert(QStringLiteral("categories"), QJsonArray::fromStringList(cats));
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

ContactsClient::ContactsClient(QObject* parent) : QObject(parent), m_tokenStore(this), m_msTokenStore(this)
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    m_localStorePath = QDir(dataDir).filePath(QStringLiteral("mavernix/contacts-local.json"));
    m_localPhotosDir = QDir(dataDir).filePath(QStringLiteral("mavernix/contact-photos"));
    loadLocalStore();
    mergeLocalIntoCurrent();

    connect(&m_tokenStore, &GoogleTokenStore::accountChanged, this, &ContactsClient::refresh);
    connect(&m_msTokenStore, &MicrosoftTokenStore::accountChanged, this, &ContactsClient::refresh);
}

void ContactsClient::setLocalStorePath(const QString& path)
{
    m_localStorePath = path;
    m_localPhotosDir = QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral("contact-photos"));
    loadLocalStore();
    mergeLocalIntoCurrent();
    emit dataChanged();
}

namespace
{

QJsonObject contactToJson(const ContactsApiUtil::ContactDetail& c)
{
    QJsonArray emails, phones, addrs, urls, rels, groups;
    for (const auto& lv : c.typedEmails) emails.append(QJsonObject{{QStringLiteral("l"), lv.label}, {QStringLiteral("v"), lv.value}});
    for (const auto& lv : c.typedPhones) phones.append(QJsonObject{{QStringLiteral("l"), lv.label}, {QStringLiteral("v"), lv.value}});
    for (const auto& lv : c.urls) urls.append(QJsonObject{{QStringLiteral("l"), lv.label}, {QStringLiteral("v"), lv.value}});
    for (const auto& lv : c.relatedNames) rels.append(QJsonObject{{QStringLiteral("l"), lv.label}, {QStringLiteral("v"), lv.value}});
    for (const auto& a : c.typedAddresses)
    {
        addrs.append(QJsonObject{
            {QStringLiteral("l"), a.label},
            {QStringLiteral("street"), a.street},
            {QStringLiteral("city"), a.city},
            {QStringLiteral("region"), a.region},
            {QStringLiteral("postal"), a.postalCode},
            {QStringLiteral("country"), a.country},
            {QStringLiteral("formatted"), a.formatted},
        });
    }
    for (const QString& g : c.groupIds) groups.append(g);

    return QJsonObject{
        {QStringLiteral("resourceId"), c.resourceId},
        {QStringLiteral("name"), c.name},
        {QStringLiteral("givenName"), c.givenName},
        {QStringLiteral("middleName"), c.middleName},
        {QStringLiteral("familyName"), c.familyName},
        {QStringLiteral("nickname"), c.nickname},
        {QStringLiteral("organization"), c.organization},
        {QStringLiteral("jobTitle"), c.jobTitle},
        {QStringLiteral("department"), c.department},
        {QStringLiteral("isCompany"), c.isCompany},
        {QStringLiteral("notes"), c.notes},
        {QStringLiteral("starred"), c.starred},
        {QStringLiteral("birthdayYear"), c.birthdayYear},
        {QStringLiteral("birthdayMonth"), c.birthdayMonth},
        {QStringLiteral("birthdayDay"), c.birthdayDay},
        {QStringLiteral("photoUrl"), c.photoUrl},
        {QStringLiteral("typedEmails"), emails},
        {QStringLiteral("typedPhones"), phones},
        {QStringLiteral("urls"), urls},
        {QStringLiteral("relatedNames"), rels},
        {QStringLiteral("typedAddresses"), addrs},
        {QStringLiteral("groupIds"), groups},
    };
}

ContactsApiUtil::ContactDetail contactFromJson(const QJsonObject& o)
{
    ContactsApiUtil::ContactDetail c;
    c.resourceId = ContactsApiUtil::makeLocalId(o.value(QStringLiteral("resourceId")).toString());
    c.provider = ContactsApiUtil::ContactProvider::Local;
    c.givenName = o.value(QStringLiteral("givenName")).toString();
    c.middleName = o.value(QStringLiteral("middleName")).toString();
    c.familyName = o.value(QStringLiteral("familyName")).toString();
    c.nickname = o.value(QStringLiteral("nickname")).toString();
    c.organization = o.value(QStringLiteral("organization")).toString();
    c.jobTitle = o.value(QStringLiteral("jobTitle")).toString();
    c.department = o.value(QStringLiteral("department")).toString();
    c.isCompany = o.value(QStringLiteral("isCompany")).toBool(false);
    c.name = o.value(QStringLiteral("name")).toString();
    if (c.name.isEmpty())
    {
        QStringList parts;
        if (!c.givenName.isEmpty()) parts << c.givenName;
        if (!c.familyName.isEmpty()) parts << c.familyName;
        c.name = parts.isEmpty() ? c.organization : parts.join(QLatin1Char(' '));
    }
    if (c.name.isEmpty()) c.name = QStringLiteral("Unnamed Contact");
    c.initials = initialsFor(c.name);
    c.color = colorForKey(c.resourceId);
    c.notes = o.value(QStringLiteral("notes")).toString();
    c.starred = o.value(QStringLiteral("starred")).toBool(false);
    c.birthdayYear = o.value(QStringLiteral("birthdayYear")).toInt(0);
    c.birthdayMonth = o.value(QStringLiteral("birthdayMonth")).toInt(0);
    c.birthdayDay = o.value(QStringLiteral("birthdayDay")).toInt(0);
    c.birthday = formatBirthdayDate(c.birthdayYear, c.birthdayMonth, c.birthdayDay);
    c.photoUrl = o.value(QStringLiteral("photoUrl")).toString();

    for (const auto& ev : o.value(QStringLiteral("typedEmails")).toArray())
    {
        const QJsonObject e = ev.toObject();
        const QString val = e.value(QStringLiteral("v")).toString();
        if (!val.isEmpty()) { c.typedEmails.append({e.value(QStringLiteral("l")).toString(), val}); c.emails.append(val); }
    }
    for (const auto& pv : o.value(QStringLiteral("typedPhones")).toArray())
    {
        const QJsonObject p = pv.toObject();
        const QString val = p.value(QStringLiteral("v")).toString();
        if (!val.isEmpty()) { c.typedPhones.append({p.value(QStringLiteral("l")).toString(), val}); c.phones.append(val); }
    }
    for (const auto& uv : o.value(QStringLiteral("urls")).toArray())
    {
        const QJsonObject u = uv.toObject();
        const QString val = u.value(QStringLiteral("v")).toString();
        if (!val.isEmpty()) c.urls.append({u.value(QStringLiteral("l")).toString(), val});
    }
    for (const auto& rv : o.value(QStringLiteral("relatedNames")).toArray())
    {
        const QJsonObject r = rv.toObject();
        const QString val = r.value(QStringLiteral("v")).toString();
        if (!val.isEmpty()) c.relatedNames.append({r.value(QStringLiteral("l")).toString(), val});
    }
    for (const auto& av : o.value(QStringLiteral("typedAddresses")).toArray())
    {
        const QJsonObject a = av.toObject();
        ContactsApiUtil::PostalAddress pa;
        pa.label = a.value(QStringLiteral("l")).toString();
        pa.street = a.value(QStringLiteral("street")).toString();
        pa.city = a.value(QStringLiteral("city")).toString();
        pa.region = a.value(QStringLiteral("region")).toString();
        pa.postalCode = a.value(QStringLiteral("postal")).toString();
        pa.country = a.value(QStringLiteral("country")).toString();
        pa.formatted = a.value(QStringLiteral("formatted")).toString();
        c.typedAddresses.append(pa);
        if (!pa.formatted.isEmpty()) c.addresses.append(pa.formatted);
    }
    for (const auto& gv : o.value(QStringLiteral("groupIds")).toArray())
    {
        const QString g = gv.toString();
        if (!g.isEmpty()) c.groupIds.append(g);
    }
    return c;
}

} // namespace

void ContactsClient::loadLocalStore()
{
    m_localContacts.clear();
    m_localGroups.clear();
    QFile f(m_localStorePath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    for (const auto& gv : root.value(QStringLiteral("groups")).toArray())
    {
        const QJsonObject o = gv.toObject();
        ContactsApiUtil::ContactGroup g;
        g.groupId = ContactsApiUtil::makeLocalId(o.value(QStringLiteral("groupId")).toString());
        g.resourceName = g.groupId;
        g.name = o.value(QStringLiteral("name")).toString();
        g.provider = ContactsApiUtil::ContactProvider::Local;
        if (!g.groupId.isEmpty() && !g.name.isEmpty()) m_localGroups.append(g);
    }
    for (const auto& cv : root.value(QStringLiteral("contacts")).toArray())
    {
        const auto c = contactFromJson(cv.toObject());
        if (!c.resourceId.isEmpty()) m_localContacts.append(c);
    }
}

bool ContactsClient::saveLocalStore() const
{
    if (m_localStorePath.isEmpty()) return false;
    QDir().mkpath(QFileInfo(m_localStorePath).absolutePath());
    QJsonArray groups, contacts;
    for (const auto& g : m_localGroups)
    {
        groups.append(QJsonObject{{QStringLiteral("groupId"), g.groupId}, {QStringLiteral("name"), g.name}});
    }
    for (const auto& c : m_localContacts)
    {
        contacts.append(contactToJson(c));
    }
    QSaveFile f(m_localStorePath);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("groups"), groups}, {QStringLiteral("contacts"), contacts}}).toJson(QJsonDocument::Indented));
    return f.commit();
}

void ContactsClient::mergeLocalIntoCurrent()
{
    m_contacts.erase(std::remove_if(m_contacts.begin(), m_contacts.end(),
                                    [](const auto& c) { return c.provider == ContactsApiUtil::ContactProvider::Local; }),
                     m_contacts.end());
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
                                  [](const auto& g) { return g.provider == ContactsApiUtil::ContactProvider::Local; }),
                   m_groups.end());
    for (auto& g : m_localGroups)
    {
        int cnt = 0;
        for (const auto& c : m_localContacts) if (c.groupIds.contains(g.groupId)) ++cnt;
        g.memberCount = cnt;
    }
    m_contacts = m_localContacts + m_contacts;
    m_groups = m_localGroups + m_groups;
}

QString ContactsClient::accountEmail() const
{
    const QString g = m_tokenStore.accountEmail();
    const QString m = m_msTokenStore.accountEmail();
    if (!g.isEmpty() && !m.isEmpty())
    {
        return QStringLiteral("%1 \u00B7 %2").arg(g, m);
    }
    return !g.isEmpty() ? g : m;
}

bool ContactsClient::canWriteContact(const QString& resourceId) const
{
    if (ContactsApiUtil::isLocalId(resourceId))
    {
        return true;
    }
    if (ContactsApiUtil::isMicrosoftId(resourceId))
    {
        return m_msTokenStore.contactsEnabled();
    }
    return m_tokenStore.contactsEnabled() && m_tokenStore.hasContactsWriteScope();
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

bool ContactsClient::ensureMicrosoftAccess()
{
    m_msTokenStore.reload();
    if (!m_msTokenStore.contactsEnabled())
    {
        emit errorOccurred(QStringLiteral("Microsoft Contacts is not connected."));
        return false;
    }
    return true;
}

void ContactsClient::refresh()
{
    m_tokenStore.reload();
    m_msTokenStore.reload();
    const bool useGoogle = m_tokenStore.contactsEnabled();
    const bool useMs = m_msTokenStore.contactsEnabled();

    if (!useGoogle && !useMs)
    {
        m_contacts = m_localContacts;
        m_groups = m_localGroups;
        emit loadingChanged(false);
        emit dataChanged();
        emit statusChanged(QStringLiteral("%1 local contacts.").arg(m_contacts.size()));
        return;
    }

    emit loadingChanged(true);
    emit statusChanged(QStringLiteral("Syncing contacts\u2026"));

    m_syncGeneration += 1;
    const int gen = m_syncGeneration;
    m_accumulatedContacts = m_localContacts;
    m_accumulatedGroups = m_localGroups;
    m_syncErrors.clear();
    m_pendingSyncParts = (useGoogle ? 2 : 0) + (useMs ? 2 : 0);

    if (useGoogle)
    {
        m_tokenStore.ensureValidToken(m_network, [this, gen](bool ok, const QString& accessToken, const QString& error) {
            if (gen != m_syncGeneration) return;
            if (!ok)
            {
                m_syncErrors.append(error);
                finishSyncPart(gen);
                finishSyncPart(gen);
                return;
            }
            fetchGroups(gen, accessToken);
            fetchConnectionsPage(gen, accessToken, QString(), 0);
        });
    }

    if (useMs)
    {
        m_msTokenStore.ensureValidToken(m_network, [this, gen](bool ok, const QString& accessToken, const QString& error) {
            if (gen != m_syncGeneration) return;
            if (!ok)
            {
                m_syncErrors.append(error);
                finishSyncPart(gen);
                finishSyncPart(gen);
                return;
            }
            fetchMicrosoftFolders(gen, accessToken);
            fetchMicrosoftContactsPage(gen, accessToken,
                                       QUrl(QStringLiteral("%1/contacts?$top=200").arg(QLatin1String(kGraphContactsBaseUrl))),
                                       0);
        });
    }
}

void ContactsClient::finishSyncPart(int generation)
{
    if (generation != m_syncGeneration) return;
    m_pendingSyncParts -= 1;
    if (m_pendingSyncParts > 0) return;

    // Populate member counts for Microsoft folders from fetched contacts.
    for (auto& g : m_accumulatedGroups)
    {
        if (g.provider == ContactsApiUtil::ContactProvider::Microsoft)
        {
            int cnt = 0;
            for (const auto& c : m_accumulatedContacts)
            {
                if (c.groupIds.contains(g.groupId)) ++cnt;
            }
            g.memberCount = cnt;
        }
    }
    std::sort(m_accumulatedGroups.begin(), m_accumulatedGroups.end(),
              [](const ContactsApiUtil::ContactGroup& a, const ContactsApiUtil::ContactGroup& b) {
                  if (a.provider != b.provider)
                  {
                      return static_cast<int>(a.provider) < static_cast<int>(b.provider);
                  }
                  return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
              });

    m_contacts = m_accumulatedContacts;
    m_groups = m_accumulatedGroups;
    emit loadingChanged(false);
    emit dataChanged();

    if (m_contacts.isEmpty() && !m_syncErrors.isEmpty())
    {
        emit errorOccurred(m_syncErrors.join(QStringLiteral(" \u00B7 ")));
        return;
    }

    QString status = QStringLiteral("Loaded %1 contacts.").arg(m_contacts.size());
    if (!m_syncErrors.isEmpty())
    {
        status += QStringLiteral(" (%1)").arg(m_syncErrors.join(QStringLiteral("; ")));
    }
    emit statusChanged(status);
}

void ContactsClient::fetchGroups(int generation, const QString& accessToken)
{
    const QUrl url(QStringLiteral("%1/contactGroups?pageSize=200").arg(QLatin1String(kPeopleBaseUrl)));
    QNetworkReply* reply = m_network.get(authorizedPeopleRequest(url, accessToken));
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation]() {
        reply->deleteLater();
        if (generation != m_syncGeneration) return;
        if (reply->error() == QNetworkReply::NoError)
        {
            m_accumulatedGroups.append(ContactsApiUtil::parseContactGroupsJson(reply->readAll()));
        }
        finishSyncPart(generation);
    });
}

void ContactsClient::fetchMicrosoftFolders(int generation, const QString& accessToken)
{
    const QUrl url(QStringLiteral("%1/contactFolders?$top=100").arg(QLatin1String(kGraphContactsBaseUrl)));
    QNetworkReply* reply = m_network.get(authorizedPeopleRequest(url, accessToken));
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation]() {
        reply->deleteLater();
        if (generation != m_syncGeneration) return;
        if (reply->error() == QNetworkReply::NoError)
        {
            m_accumulatedGroups.append(ContactsApiUtil::parseMicrosoftContactFoldersJson(reply->readAll()));
        }
        finishSyncPart(generation);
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
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, accessToken, pageCount]() {
        reply->deleteLater();
        if (generation != m_syncGeneration) return;
        if (reply->error() != QNetworkReply::NoError)
        {
            m_syncErrors.append(QStringLiteral("Google Contacts: %1").arg(reply->errorString()));
            finishSyncPart(generation);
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
        finishSyncPart(generation);
    });
}

void ContactsClient::fetchMicrosoftContactsPage(int generation, const QString& accessToken,
                                                const QUrl& url, int pageCount)
{
    QNetworkReply* reply = m_network.get(authorizedPeopleRequest(url, accessToken));
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, accessToken, pageCount]() {
        const QByteArray raw = reply->readAll();
        reply->deleteLater();
        if (generation != m_syncGeneration) return;
        if (reply->error() != QNetworkReply::NoError)
        {
            m_syncErrors.append(QStringLiteral("Microsoft Contacts: %1")
                                    .arg(extractGraphError(raw, reply->errorString())));
            finishSyncPart(generation);
            return;
        }
        m_accumulatedContacts.append(ContactsApiUtil::parseMicrosoftContactsJson(raw));
        const QString nextLink = ContactsApiUtil::extractMicrosoftNextLink(raw);
        if (!nextLink.isEmpty() && pageCount + 1 < kMaxPages)
        {
            fetchMicrosoftContactsPage(generation, accessToken, QUrl(nextLink), pageCount + 1);
            return;
        }
        finishSyncPart(generation);
    });
}

void ContactsClient::createContact(const ContactsApiUtil::ContactDetail& draft,
                                   std::function<void(const QString& newResourceId)> onCreated,
                                   bool refreshAfter)
{
    const bool useLocal = (draft.provider == ContactsApiUtil::ContactProvider::Local) ||
                          (!isGoogleEnabled() && !isMicrosoftEnabled()) ||
                          (draft.provider == ContactsApiUtil::ContactProvider::Google && !m_tokenStore.hasContactsWriteScope() && !isMicrosoftEnabled());
    if (useLocal)
    {
        ContactsApiUtil::ContactDetail c = draft;
        c.resourceId = ContactsApiUtil::makeLocalId(QUuid::createUuid().toString(QUuid::Id128));
        c.provider = ContactsApiUtil::ContactProvider::Local;
        if (c.name.trimmed().isEmpty())
        {
            QStringList parts;
            if (!c.givenName.trimmed().isEmpty()) parts << c.givenName.trimmed();
            if (!c.familyName.trimmed().isEmpty()) parts << c.familyName.trimmed();
            c.name = parts.isEmpty() ? c.organization.trimmed() : parts.join(QLatin1Char(' '));
        }
        if (c.name.isEmpty()) c.name = QStringLiteral("Unnamed Contact");
        c.initials = initialsFor(c.name);
        c.color = colorForKey(c.resourceId);
        c.emails.clear();
        for (const auto& e : c.typedEmails) if (!e.value.isEmpty()) c.emails.append(e.value);
        c.phones.clear();
        for (const auto& p : c.typedPhones) if (!p.value.isEmpty()) c.phones.append(p.value);
        c.birthday = formatBirthdayDate(c.birthdayYear, c.birthdayMonth, c.birthdayDay);
        m_localContacts.append(c);
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit contactCreated(c.resourceId);
        emit statusChanged(QStringLiteral("Contact created."));
        emit dataChanged();
        if (onCreated) onCreated(c.resourceId);
        Q_UNUSED(refreshAfter);
        return;
    }
    const bool useMs = (draft.provider == ContactsApiUtil::ContactProvider::Microsoft) ||
                       (!isGoogleEnabled() && isMicrosoftEnabled());
    if (useMs)
    {
        if (!ensureMicrosoftAccess()) return;
        const QByteArray payload = ContactsApiUtil::buildMicrosoftContactPayload(draft);
        QString targetFolderRaw;
        for (const QString& gId : draft.groupIds)
        {
            if (ContactsApiUtil::isMicrosoftId(gId))
            {
                targetFolderRaw = ContactsApiUtil::stripMicrosoftIdPrefix(gId);
                break;
            }
        }
        m_msTokenStore.ensureValidToken(
            m_network, [this, payload, targetFolderRaw, onCreated = std::move(onCreated), refreshAfter](
                           bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url = targetFolderRaw.isEmpty()
                                     ? QUrl(QStringLiteral("%1/contacts").arg(QLatin1String(kGraphContactsBaseUrl)))
                                     : QUrl(QStringLiteral("%1/contactFolders/%2/contacts")
                                                .arg(QLatin1String(kGraphContactsBaseUrl),
                                                     encodeSegment(targetFolderRaw)));
                QNetworkReply* reply = m_network.post(authorizedPeopleRequest(url, accessToken, true), payload);
                OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
                connect(reply, &QNetworkReply::finished, this, [this, reply, onCreated, refreshAfter]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not create Microsoft contact: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    const QString rawId =
                        QJsonDocument::fromJson(body).object().value(QStringLiteral("id")).toString();
                    const QString resId = ContactsApiUtil::makeMicrosoftId(rawId);
                    if (onCreated && !resId.isEmpty()) onCreated(resId);
                    if (!resId.isEmpty()) emit contactCreated(resId);
                    emit statusChanged(QStringLiteral("Contact created."));
                    if (refreshAfter) refresh();
                });
            });
        return;
    }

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
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
    if (updated.resourceId.isEmpty()) return;
    if (ContactsApiUtil::isLocalId(updated.resourceId))
    {
        for (auto& c : m_localContacts)
        {
            if (c.resourceId == updated.resourceId)
            {
                const QString oldPhoto = c.photoUrl;
                c = updated;
                c.provider = ContactsApiUtil::ContactProvider::Local;
                if (c.photoUrl.isEmpty()) c.photoUrl = oldPhoto;
                if (c.name.trimmed().isEmpty())
                {
                    QStringList parts;
                    if (!c.givenName.trimmed().isEmpty()) parts << c.givenName.trimmed();
                    if (!c.familyName.trimmed().isEmpty()) parts << c.familyName.trimmed();
                    c.name = parts.isEmpty() ? c.organization.trimmed() : parts.join(QLatin1Char(' '));
                }
                if (c.name.isEmpty()) c.name = QStringLiteral("Unnamed Contact");
                c.initials = initialsFor(c.name);
                c.color = colorForKey(c.resourceId);
                c.emails.clear();
                for (const auto& e : c.typedEmails) if (!e.value.isEmpty()) c.emails.append(e.value);
                c.phones.clear();
                for (const auto& p : c.typedPhones) if (!p.value.isEmpty()) c.phones.append(p.value);
                c.birthday = formatBirthdayDate(c.birthdayYear, c.birthdayMonth, c.birthdayDay);
                saveLocalStore();
                mergeLocalIntoCurrent();
                emit statusChanged(QStringLiteral("Contact updated."));
                emit dataChanged();
                return;
            }
        }
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(updated.resourceId))
    {
        if (!ensureMicrosoftAccess()) return;
        const QString rawId = ContactsApiUtil::stripMicrosoftIdPrefix(updated.resourceId);
        const QByteArray payload = ContactsApiUtil::buildMicrosoftContactPayload(updated);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawId, payload](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/contacts/%2")
                                   .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId)));
                QNetworkReply* reply =
                    m_network.sendCustomRequest(authorizedPeopleRequest(url, accessToken, true), "PATCH", payload);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not update Microsoft contact: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("Contact updated."));
                    refresh();
                });
            });
        return;
    }

    if (!ensureWriteAccess()) return;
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
    if (resourceId.isEmpty()) return;
    if (ContactsApiUtil::isLocalId(resourceId))
    {
        m_localContacts.erase(std::remove_if(m_localContacts.begin(), m_localContacts.end(),
                                             [&resourceId](const auto& c) { return c.resourceId == resourceId; }),
                              m_localContacts.end());
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Contact deleted."));
        emit dataChanged();
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(resourceId))
    {
        if (!ensureMicrosoftAccess()) return;
        const QString rawId = ContactsApiUtil::stripMicrosoftIdPrefix(resourceId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawId](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/contacts/%2")
                                   .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId)));
                QNetworkReply* reply = m_network.deleteResource(authorizedPeopleRequest(url, accessToken));
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not delete Microsoft contact: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("Contact deleted."));
                    refresh();
                });
            });
        return;
    }

    if (!ensureWriteAccess()) return;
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
    if (ContactsApiUtil::isLocalId(resourceId))
    {
        for (auto& c : m_localContacts)
        {
            if (c.resourceId == resourceId) { c.starred = starred; break; }
        }
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(starred ? QStringLiteral("Starred.") : QStringLiteral("Unstarred."));
        emit dataChanged();
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(resourceId))
    {
        if (!ensureMicrosoftAccess()) return;
        QStringList cats;
        for (const auto& c : m_contacts)
        {
            if (c.resourceId == resourceId)
            {
                for (const QString& existing : c.categories)
                {
                    if (existing.compare(QLatin1String("Starred"), Qt::CaseInsensitive) != 0)
                    {
                        cats.append(existing);
                    }
                }
                break;
            }
        }
        if (starred) cats.append(QStringLiteral("Starred"));
        const QByteArray payload =
            QJsonDocument(QJsonObject{{QStringLiteral("categories"), QJsonArray::fromStringList(cats)}})
                .toJson(QJsonDocument::Compact);
        const QString rawId = ContactsApiUtil::stripMicrosoftIdPrefix(resourceId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawId, payload, starred](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/contacts/%2")
                                   .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId)));
                QNetworkReply* reply =
                    m_network.sendCustomRequest(authorizedPeopleRequest(url, accessToken, true), "PATCH", payload);
                connect(reply, &QNetworkReply::finished, this, [this, reply, starred]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not update Starred status: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    emit statusChanged(starred ? QStringLiteral("Starred.") : QStringLiteral("Unstarred."));
                    refresh();
                });
            });
        return;
    }

    modifyGroupMembership(QStringLiteral("starred"), resourceId, starred);
}

void ContactsClient::createGroup(const QString& name)
{
    const auto provider = (m_tokenStore.contactsEnabled() && m_tokenStore.hasContactsWriteScope())
                              ? ContactsApiUtil::ContactProvider::Google
                              : (m_msTokenStore.contactsEnabled()
                                     ? ContactsApiUtil::ContactProvider::Microsoft
                                     : ContactsApiUtil::ContactProvider::Local);
    createGroup(name, provider);
}

void ContactsClient::createGroup(const QString& name, ContactsApiUtil::ContactProvider provider)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return;
    if (provider == ContactsApiUtil::ContactProvider::Local)
    {
        ContactsApiUtil::ContactGroup g;
        g.groupId = ContactsApiUtil::makeLocalId(QUuid::createUuid().toString(QUuid::Id128));
        g.resourceName = g.groupId;
        g.name = trimmed;
        g.provider = ContactsApiUtil::ContactProvider::Local;
        m_localGroups.append(g);
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit groupCreated(g.groupId);
        emit statusChanged(QStringLiteral("List created."));
        emit dataChanged();
        return;
    }
    if (provider == ContactsApiUtil::ContactProvider::Microsoft)
    {
        if (!ensureMicrosoftAccess()) return;
        const QByteArray payload =
            QJsonDocument(QJsonObject{{QStringLiteral("displayName"), trimmed}}).toJson(QJsonDocument::Compact);
        m_msTokenStore.ensureValidToken(
            m_network, [this, payload](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/contactFolders").arg(QLatin1String(kGraphContactsBaseUrl)));
                QNetworkReply* reply = m_network.post(authorizedPeopleRequest(url, accessToken, true), payload);
                OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not create Microsoft folder: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    const QString rawId =
                        QJsonDocument::fromJson(body).object().value(QStringLiteral("id")).toString();
                    if (!rawId.isEmpty()) emit groupCreated(ContactsApiUtil::makeMicrosoftId(rawId));
                    emit statusChanged(QStringLiteral("List created."));
                    refresh();
                });
            });
        return;
    }

    if (!ensureWriteAccess()) return;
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
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
    if (groupId.isEmpty() || trimmed.isEmpty()) return;
    if (ContactsApiUtil::isLocalId(groupId))
    {
        for (auto& g : m_localGroups)
        {
            if (g.groupId == groupId) { g.name = trimmed; break; }
        }
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("List renamed."));
        emit dataChanged();
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(groupId))
    {
        if (!ensureMicrosoftAccess()) return;
        const QString rawId = ContactsApiUtil::stripMicrosoftIdPrefix(groupId);
        const QByteArray payload =
            QJsonDocument(QJsonObject{{QStringLiteral("displayName"), trimmed}}).toJson(QJsonDocument::Compact);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawId, payload](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/contactFolders/%2")
                                   .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId)));
                QNetworkReply* reply =
                    m_network.sendCustomRequest(authorizedPeopleRequest(url, accessToken, true), "PATCH", payload);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not rename Microsoft folder: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("List renamed."));
                    refresh();
                });
            });
        return;
    }

    if (!ensureWriteAccess()) return;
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
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
    if (groupId.isEmpty()) return;
    if (ContactsApiUtil::isLocalId(groupId))
    {
        m_localGroups.erase(std::remove_if(m_localGroups.begin(), m_localGroups.end(),
                                           [&groupId](const auto& g) { return g.groupId == groupId; }),
                            m_localGroups.end());
        for (auto& c : m_localContacts) c.groupIds.removeAll(groupId);
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("List deleted."));
        emit dataChanged();
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(groupId))
    {
        if (!ensureMicrosoftAccess()) return;
        const QString rawId = ContactsApiUtil::stripMicrosoftIdPrefix(groupId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawId](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/contactFolders/%2")
                                   .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId)));
                QNetworkReply* reply = m_network.deleteResource(authorizedPeopleRequest(url, accessToken));
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not delete Microsoft folder: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("List deleted."));
                    refresh();
                });
            });
        return;
    }

    if (!ensureWriteAccess()) return;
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
    if (groupId.isEmpty() || resourceId.isEmpty()) return;
    if (ContactsApiUtil::isLocalId(groupId) && ContactsApiUtil::isLocalId(resourceId))
    {
        for (auto& c : m_localContacts)
        {
            if (c.resourceId == resourceId)
            {
                if (add && !c.groupIds.contains(groupId)) c.groupIds.append(groupId);
                else if (!add) c.groupIds.removeAll(groupId);
                break;
            }
        }
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(add ? QStringLiteral("Added to list.") : QStringLiteral("Removed from list."));
        emit dataChanged();
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(groupId) || ContactsApiUtil::isMicrosoftId(resourceId))
    {
        if (ContactsApiUtil::isMicrosoftId(groupId) && ContactsApiUtil::isMicrosoftId(resourceId) && add)
        {
            return; // Microsoft folder assigned during createContact.
        }
        emit statusChanged(QStringLiteral("Microsoft contact folders use one folder per contact."));
        return;
    }
    if (!ensureWriteAccess()) return;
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
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
    if (resourceId.isEmpty() || imageBytes.isEmpty()) return;
    if (ContactsApiUtil::isLocalId(resourceId))
    {
        if (imageBytes.size() > kMaxPhotoBytes)
        {
            emit errorOccurred(QStringLiteral("Photo exceeds 4 MB limit."));
            return;
        }
        QDir().mkpath(m_localPhotosDir);
        const QString filePath = QDir(m_localPhotosDir).filePath(
            ContactsApiUtil::stripLocalIdPrefix(resourceId) + QStringLiteral(".img"));
        QSaveFile f(filePath);
        if (!f.open(QIODevice::WriteOnly) || f.write(imageBytes) != imageBytes.size() || !f.commit())
        {
            emit errorOccurred(QStringLiteral("Could not save contact photo."));
            return;
        }
        const QString fileUrl = QUrl::fromLocalFile(filePath).toString();
        for (auto& c : m_localContacts)
        {
            if (c.resourceId == resourceId) { c.photoUrl = fileUrl; break; }
        }
        m_photoCache.remove(fileUrl);
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Photo updated."));
        emit dataChanged();
        return;
    }
    if (imageBytes.size() > kMaxPhotoBytes)
    {
        emit errorOccurred(QStringLiteral("Photo exceeds 4 MB limit."));
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(resourceId))
    {
        if (!ensureMicrosoftAccess()) return;
        const QString rawId = ContactsApiUtil::stripMicrosoftIdPrefix(resourceId);
        const QString photoUrlStr = QStringLiteral("%1/contacts/%2/photo/$value")
                                        .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId));
        m_msTokenStore.ensureValidToken(
            m_network, [this, photoUrlStr, imageBytes](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                QNetworkRequest req{QUrl(photoUrlStr)};
                req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
                req.setHeader(QNetworkRequest::ContentTypeHeader, detectImageContentType(imageBytes));
                req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
                req.setTransferTimeout(15000);
                QNetworkReply* reply = m_network.put(req, imageBytes);
                OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
                connect(reply, &QNetworkReply::finished, this, [this, reply, photoUrlStr]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not update Microsoft photo: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    m_photoCache.remove(photoUrlStr);
                    emit statusChanged(QStringLiteral("Photo updated."));
                    refresh();
                });
            });
        return;
    }

    if (!ensureWriteAccess()) return;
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
    if (resourceId.isEmpty()) return;
    if (ContactsApiUtil::isLocalId(resourceId))
    {
        for (auto& c : m_localContacts)
        {
            if (c.resourceId == resourceId)
            {
                if (c.photoUrl.startsWith(QLatin1String("file://")))
                {
                    const QString localPath = QUrl(c.photoUrl).toLocalFile();
                    QFile::remove(localPath);
                    m_photoCache.remove(c.photoUrl);
                }
                c.photoUrl.clear();
                break;
            }
        }
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Photo removed."));
        emit dataChanged();
        return;
    }
    if (ContactsApiUtil::isMicrosoftId(resourceId))
    {
        if (!ensureMicrosoftAccess()) return;
        const QString rawId = ContactsApiUtil::stripMicrosoftIdPrefix(resourceId);
        const QString photoUrlStr = QStringLiteral("%1/contacts/%2/photo/$value")
                                        .arg(QLatin1String(kGraphContactsBaseUrl), encodeSegment(rawId));
        m_msTokenStore.ensureValidToken(
            m_network, [this, photoUrlStr](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                QNetworkReply* reply = m_network.deleteResource(authorizedPeopleRequest(QUrl(photoUrlStr), accessToken));
                connect(reply, &QNetworkReply::finished, this, [this, reply, photoUrlStr]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not remove Microsoft photo: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    m_photoCache.remove(photoUrlStr);
                    emit statusChanged(QStringLiteral("Photo removed."));
                    refresh();
                });
            });
        return;
    }

    if (!ensureWriteAccess()) return;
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

void ContactsClient::fetchPhoto(const QString& url, ContactsApiUtil::ContactProvider provider,
                                std::function<void(const QPixmap& pixmap)> done)
{
    if (!done) return;
    const QUrl parsed(url);
    if (provider == ContactsApiUtil::ContactProvider::Local && parsed.isLocalFile())
    {
        QPixmap pix(parsed.toLocalFile());
        done(pix);
        return;
    }
    const bool isMs = (provider == ContactsApiUtil::ContactProvider::Microsoft);
    const bool allowed = isMs ? isAllowedMicrosoftPhotoUrl(parsed) : isAllowedGooglePhotoUrl(parsed);
    if (url.isEmpty() || !allowed)
    {
        done(QPixmap());
        return;
    }
    if (m_photoCache.contains(url))
    {
        done(m_photoCache.value(url));
        return;
    }

    auto decodeBoundedImage = [](const QByteArray& data) -> QPixmap {
        QByteArray copy = data;
        QBuffer imgBuf(&copy);
        if (!imgBuf.open(QIODevice::ReadOnly))
        {
            return QPixmap();
        }
        QImageReader reader(&imgBuf);
        const QByteArray fmt = reader.format().toLower();
        const QSize sz = reader.size();
        if ((fmt != "png" && fmt != "jpeg" && fmt != "jpg" && fmt != "webp") ||
            !sz.isValid() || sz.width() <= 0 || sz.height() <= 0 ||
            sz.width() > 4096 || sz.height() > 4096)
        {
            return QPixmap();
        }
        const QImage img = reader.read();
        return img.isNull() ? QPixmap() : QPixmap::fromImage(img);
    };

    auto donePtr = std::make_shared<std::function<void(const QPixmap&)>>(std::move(done));
    auto fetchHop = std::make_shared<std::function<void(const QUrl&, const QString&, int)>>();
    *fetchHop = [this, url, isMs, decodeBoundedImage, donePtr, fetchHop](
                    const QUrl& target, const QString& bearerToken, int hopsLeft) {
        if (isMs ? !isAllowedMicrosoftPhotoUrl(target) : !isAllowedGooglePhotoUrl(target))
        {
            (*donePtr)(QPixmap());
            return;
        }
        QNetworkRequest req{target};
        if (isMs && !bearerToken.isEmpty())
        {
            req.setRawHeader("Authorization", "Bearer " + bearerToken.toUtf8());
        }
        req.setTransferTimeout(10000);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        QNetworkReply* reply = m_network.get(req);
        auto buf = std::make_shared<QByteArray>();
        auto tooLarge = std::make_shared<bool>(false);
        connect(reply, &QNetworkReply::readyRead, this, [reply, buf, tooLarge]() {
            if (*tooLarge) return;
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
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, url, isMs, target, bearerToken, hopsLeft, buf, tooLarge,
                 decodeBoundedImage, donePtr, fetchHop]() {
            const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QVariant redirVar = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
            if (!isMs && statusCode >= 300 && statusCode < 400 && redirVar.isValid() && hopsLeft > 0)
            {
                const QUrl next = target.resolved(redirVar.toUrl());
                reply->deleteLater();
                if (isAllowedGooglePhotoUrl(next))
                {
                    (*fetchHop)(next, QString(), hopsLeft - 1);
                }
                else
                {
                    (*donePtr)(QPixmap());
                }
                return;
            }
            if (!*tooLarge)
            {
                buf->append(reply->readAll());
                if (buf->size() > kMaxPhotoBytes)
                {
                    *tooLarge = true;
                    buf->clear();
                }
            }
            const bool ok = !*tooLarge && reply->error() == QNetworkReply::NoError && !buf->isEmpty();
            reply->deleteLater();
            QPixmap pix;
            if (ok)
            {
                pix = decodeBoundedImage(*buf);
                if (!pix.isNull())
                {
                    m_photoCache.insert(url, pix);
                }
            }
            else if (statusCode == 404)
            {
                m_photoCache.insert(url, QPixmap());
            }
            (*donePtr)(pix);
        });
    };

    if (isMs)
    {
        m_msTokenStore.ensureValidToken(
            m_network, [parsed, donePtr, fetchHop](bool ok, const QString& tok, const QString&) {
                if (!ok || tok.isEmpty())
                {
                    (*donePtr)(QPixmap());
                    return;
                }
                (*fetchHop)(parsed, tok, 0);
            });
        return;
    }

    (*fetchHop)(parsed, QString(), 2);
}

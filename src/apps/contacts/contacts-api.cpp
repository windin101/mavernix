#include "contacts-api.hpp"
#include "google-token.hpp"

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include <memory>

namespace
{

constexpr qint64 kMaxPhotoBytes = 4 * 1024 * 1024;

const char* const kPeopleConnectionsUrl =
    "https://people.googleapis.com/v1/people/me/connections"
    "?personFields=names,emailAddresses,phoneNumbers,organizations,addresses,biographies,birthdays,memberships,photos"
    "&pageSize=500&sortOrder=FIRST_NAME_ASCENDING";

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

QString formatBirthday(const QJsonArray& birthdays)
{
    for (const QJsonValue& val : birthdays)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject dateObj = val.toObject().value(QStringLiteral("date")).toObject();
        const int month = dateObj.value(QStringLiteral("month")).toInt(0);
        const int day = dateObj.value(QStringLiteral("day")).toInt(0);
        const int year = dateObj.value(QStringLiteral("year")).toInt(0);
        if (month >= 1 && month <= 12 && day >= 1 && day <= 31)
        {
            if (year > 0)
            {
                const QDate d(year, month, day);
                if (d.isValid())
                {
                    return d.toString(QStringLiteral("MMM d, yyyy"));
                }
            }
            const QDate d(2000, month, day);
            if (d.isValid())
            {
                return d.toString(QStringLiteral("MMM d"));
            }
        }
    }
    return QString();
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
        if (!detail.resourceId.isEmpty())
        {
            detail.webUrl = QStringLiteral("https://contacts.google.com/person/%1")
                                .arg(QString::fromLatin1(QUrl::toPercentEncoding(detail.resourceId)));
        }

        const QJsonArray names = person.value(QStringLiteral("names")).toArray();
        if (!names.isEmpty() && names.first().isObject())
        {
            detail.name = names.first().toObject().value(QStringLiteral("displayName")).toString().trimmed();
        }

        for (const QJsonValue& emailVal : person.value(QStringLiteral("emailAddresses")).toArray())
        {
            const QString email = emailVal.toObject().value(QStringLiteral("value")).toString().trimmed();
            if (!email.isEmpty() && !detail.emails.contains(email))
            {
                detail.emails.append(email);
            }
        }

        for (const QJsonValue& phoneVal : person.value(QStringLiteral("phoneNumbers")).toArray())
        {
            const QString phone = phoneVal.toObject().value(QStringLiteral("value")).toString().trimmed();
            if (!phone.isEmpty() && !detail.phones.contains(phone))
            {
                detail.phones.append(phone);
            }
        }

        const QJsonArray orgs = person.value(QStringLiteral("organizations")).toArray();
        if (!orgs.isEmpty() && orgs.first().isObject())
        {
            const QJsonObject org = orgs.first().toObject();
            detail.organization = org.value(QStringLiteral("name")).toString().trimmed();
            detail.jobTitle = org.value(QStringLiteral("title")).toString().trimmed();
        }

        for (const QJsonValue& addrVal : person.value(QStringLiteral("addresses")).toArray())
        {
            const QString addr = addrVal.toObject().value(QStringLiteral("formattedValue")).toString().trimmed();
            if (!addr.isEmpty() && !detail.addresses.contains(addr))
            {
                detail.addresses.append(addr);
            }
        }

        const QJsonArray bios = person.value(QStringLiteral("biographies")).toArray();
        if (!bios.isEmpty() && bios.first().isObject())
        {
            detail.notes = bios.first().toObject().value(QStringLiteral("value")).toString().trimmed();
        }

        detail.birthday = formatBirthday(person.value(QStringLiteral("birthdays")).toArray());

        for (const QJsonValue& memVal : person.value(QStringLiteral("memberships")).toArray())
        {
            const QString groupId = memVal.toObject()
                                        .value(QStringLiteral("contactGroupMembership"))
                                        .toObject()
                                        .value(QStringLiteral("contactGroupId"))
                                        .toString();
            if (groupId == QLatin1String("starred"))
            {
                detail.starred = true;
                break;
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
                           contact.notes.toLower().contains(needle) ||
                           containsIgnoreCase(contact.emails, needle) ||
                           containsIgnoreCase(contact.phones, needle);
        if (match)
        {
            out.append(contact);
        }
    }
    return out;
}

} // namespace ContactsApiUtil

ContactsClient::ContactsClient(QObject* parent) : QObject(parent), m_tokenStore(this)
{
}

void ContactsClient::refresh()
{
    m_tokenStore.reload();
    if (!m_tokenStore.contactsEnabled())
    {
        m_contacts.clear();
        emit dataChanged();
        emit errorOccurred(m_tokenStore.hasToken()
                               ? QStringLiteral("Google Contacts is turned off in Internet Accounts.")
                               : QStringLiteral("Google account is not connected."));
        return;
    }

    emit loadingChanged(true);
    emit statusChanged(QStringLiteral("Syncing contacts…"));

    m_tokenStore.ensureValidToken(m_network, [this](bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit loadingChanged(false);
            emit errorOccurred(error);
            return;
        }

        QNetworkRequest req{QUrl(QLatin1String(kPeopleConnectionsUrl))};
        req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        req.setTransferTimeout(15000);
        QNetworkReply* reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            emit loadingChanged(false);
            if (reply->error() != QNetworkReply::NoError)
            {
                emit errorOccurred(QStringLiteral("Failed to load contacts: %1").arg(reply->errorString()));
                return;
            }
            m_contacts = ContactsApiUtil::parseContactsJson(reply->readAll());
            emit dataChanged();
            emit statusChanged(QStringLiteral("Loaded %1 contacts.").arg(m_contacts.size()));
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

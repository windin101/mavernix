#include "contacts-vcard.hpp"

#include <QDate>
#include <QStringList>

namespace
{

const char* const kAvatarColors[] = {
    "#0a84ff", "#30d158", "#ff9f0a", "#bf5af2", "#ff375f", "#64d2ff", "#5e5ce6", "#ffd60a",
};

QString initialsFor(const QString& name)
{
    const QStringList parts = name.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return QStringLiteral("?");
    if (parts.size() == 1) return parts[0].left(1).toUpper();
    return (parts[0].left(1) + parts[1].left(1)).toUpper();
}

QString colorForKey(const QString& key)
{
    quint32 h = 0;
    for (const QChar& ch : key) h = (h * 31u + ch.unicode());
    constexpr size_t count = sizeof(kAvatarColors) / sizeof(kAvatarColors[0]);
    return QLatin1String(kAvatarColors[h % count]);
}

QString escapeVCard(const QString& s)
{
    QString out;
    out.reserve(s.size() + 8);
    for (const QChar& ch : s)
    {
        if (ch == QLatin1Char('\\')) out += QStringLiteral("\\\\");
        else if (ch == QLatin1Char(';')) out += QStringLiteral("\\;");
        else if (ch == QLatin1Char(',')) out += QStringLiteral("\\,");
        else if (ch == QLatin1Char('\n')) out += QStringLiteral("\\n");
        else if (ch == QLatin1Char('\r')) continue;
        else out += ch;
    }
    return out;
}

QString unescapeVCard(const QString& s)
{
    QString out;
    out.reserve(s.size());
    for (int i = 0; i < s.size(); ++i)
    {
        if (s[i] == QLatin1Char('\\') && i + 1 < s.size())
        {
            const QChar next = s[++i];
            if (next == QLatin1Char('n') || next == QLatin1Char('N')) out += QLatin1Char('\n');
            else out += next;
        }
        else
        {
            out += s[i];
        }
    }
    return out;
}

QStringList splitUnescapedSemicolons(const QString& s)
{
    QStringList parts;
    QString cur;
    for (int i = 0; i < s.size(); ++i)
    {
        if (s[i] == QLatin1Char('\\') && i + 1 < s.size())
        {
            cur += s[i];
            cur += s[++i];
        }
        else if (s[i] == QLatin1Char(';'))
        {
            parts.append(unescapeVCard(cur));
            cur.clear();
        }
        else
        {
            cur += s[i];
        }
    }
    parts.append(unescapeVCard(cur));
    return parts;
}

QString formatBirthdayLabel(int year, int month, int day)
{
    if (month < 1 || month > 12 || day < 1 || day > 31) return QString();
    if (year > 0)
    {
        const QDate d(year, month, day);
        if (d.isValid()) return d.toString(QStringLiteral("MMM d, yyyy"));
    }
    const QDate d(2000, month, day);
    return d.isValid() ? d.toString(QStringLiteral("MMM d")) : QString();
}

QString extractTypeLabel(const QString& paramsUpper, const QString& fallback)
{
    const QStringList tokens = paramsUpper.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    QString best;
    for (const QString& tok : tokens)
    {
        QString candidate;
        if (tok.startsWith(QLatin1String("TYPE=")))
        {
            candidate = tok.mid(5);
        }
        else
        {
            candidate = tok;
        }
        for (const QString& sub : candidate.split(QLatin1Char(','), Qt::SkipEmptyParts))
        {
            const QString s = sub.trimmed().toLower();
            if (s.isEmpty() || s == QLatin1String("internet") || s == QLatin1String("voice") ||
                s == QLatin1String("pref") || s == QLatin1String("charset=utf-8") ||
                s.startsWith(QLatin1String("value=")))
            {
                continue;
            }
            if (s == QLatin1String("cell")) return QStringLiteral("mobile");
            if (s == QLatin1String("homepage")) return QStringLiteral("home page");
            if (best.isEmpty()) best = s;
        }
    }
    return best.isEmpty() ? fallback : best;
}

QString sanitizeVCardToken(const QString& raw, const QString& fallback)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw.trimmed())
    {
        if ((ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) ||
            (ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
            (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
            ch == QLatin1Char('-'))
        {
            out.append(ch);
        }
        else if (ch == QLatin1Char(' '))
        {
            out.append(QLatin1Char('-'));
        }
    }
    return out.isEmpty() ? fallback : out;
}

QString normalizeTypeParam(const QString& label)
{
    QString s = label.trimmed().toUpper();
    if (s == QLatin1String("MOBILE")) return QStringLiteral("CELL");
    if (s == QLatin1String("HOME PAGE")) return QStringLiteral("HOMEPAGE");
    return sanitizeVCardToken(s, QStringLiteral("OTHER"));
}

QString formatAddress(const ContactsApiUtil::PostalAddress& pa)
{
    QStringList lines;
    if (!pa.street.isEmpty()) lines.append(pa.street);
    QStringList crp;
    if (!pa.city.isEmpty()) crp.append(pa.city);
    if (!pa.region.isEmpty()) crp.append(pa.region);
    if (!pa.postalCode.isEmpty()) crp.append(pa.postalCode);
    if (!crp.isEmpty()) lines.append(crp.join(QLatin1Char(' ')));
    if (!pa.country.isEmpty()) lines.append(pa.country);
    return lines.join(QLatin1Char('\n'));
}

void parseBdayValue(const QString& rawVal, ContactsApiUtil::ContactDetail& c)
{
    const QString v = rawVal.trimmed();
    if (v.startsWith(QLatin1String("--")))
    {
        QString mmdd = v.mid(2);
        mmdd.remove(QLatin1Char('-'));
        if (mmdd.size() == 4)
        {
            const int m = mmdd.left(2).toInt();
            const int d = mmdd.mid(2, 2).toInt();
            if (m >= 1 && m <= 12 && d >= 1 && d <= 31)
            {
                c.birthdayYear = 0;
                c.birthdayMonth = m;
                c.birthdayDay = d;
                c.birthday = formatBirthdayLabel(0, m, d);
            }
        }
        return;
    }
    QString digits = v.left(10);
    digits.remove(QLatin1Char('-'));
    if (digits.size() >= 8)
    {
        const int y = digits.left(4).toInt();
        const int m = digits.mid(4, 2).toInt();
        const int d = digits.mid(6, 2).toInt();
        if (m >= 1 && m <= 12 && d >= 1 && d <= 31)
        {
            c.birthdayYear = y;
            c.birthdayMonth = m;
            c.birthdayDay = d;
            c.birthday = formatBirthdayLabel(y, m, d);
        }
    }
}

} // namespace

namespace ContactsVCardUtil
{

QByteArray serializeVCard(const ContactsApiUtil::ContactDetail& c)
{
    QStringList lines;
    lines.append(QStringLiteral("BEGIN:VCARD"));
    lines.append(QStringLiteral("VERSION:3.0"));

    const QString fn = !c.name.isEmpty() ? c.name
                                         : (c.isCompany ? c.organization
                                                        : (c.givenName + QLatin1Char(' ') + c.familyName).trimmed());
    if (!fn.isEmpty())
    {
        lines.append(QStringLiteral("FN:%1").arg(escapeVCard(fn)));
    }
    lines.append(QStringLiteral("N:%1;%2;%3;%4;%5")
                     .arg(escapeVCard(c.familyName), escapeVCard(c.givenName), escapeVCard(c.middleName),
                          escapeVCard(c.honorificPrefix), escapeVCard(c.honorificSuffix)));

    if (!c.nickname.isEmpty())
    {
        lines.append(QStringLiteral("NICKNAME:%1").arg(escapeVCard(c.nickname)));
    }
    if (!c.organization.isEmpty() || !c.department.isEmpty())
    {
        lines.append(QStringLiteral("ORG:%1;%2").arg(escapeVCard(c.organization), escapeVCard(c.department)));
    }
    if (!c.jobTitle.isEmpty())
    {
        lines.append(QStringLiteral("TITLE:%1").arg(escapeVCard(c.jobTitle)));
    }
    if (c.isCompany)
    {
        lines.append(QStringLiteral("X-ABShowAs:COMPANY"));
    }
    if (!c.phoneticGivenName.isEmpty())
    {
        lines.append(QStringLiteral("X-PHONETIC-FIRST-NAME:%1").arg(escapeVCard(c.phoneticGivenName)));
    }
    if (!c.phoneticFamilyName.isEmpty())
    {
        lines.append(QStringLiteral("X-PHONETIC-LAST-NAME:%1").arg(escapeVCard(c.phoneticFamilyName)));
    }

    if (!c.typedPhones.isEmpty())
    {
        for (const auto& lv : c.typedPhones)
        {
            if (lv.value.trimmed().isEmpty()) continue;
            lines.append(QStringLiteral("TEL;TYPE=%1:%2").arg(normalizeTypeParam(lv.label), escapeVCard(lv.value.trimmed())));
        }
    }
    else
    {
        for (const QString& p : c.phones)
        {
            if (!p.trimmed().isEmpty()) lines.append(QStringLiteral("TEL;TYPE=CELL:%1").arg(escapeVCard(p.trimmed())));
        }
    }

    if (!c.typedEmails.isEmpty())
    {
        for (const auto& lv : c.typedEmails)
        {
            if (lv.value.trimmed().isEmpty()) continue;
            lines.append(QStringLiteral("EMAIL;TYPE=%1:%2").arg(normalizeTypeParam(lv.label), escapeVCard(lv.value.trimmed())));
        }
    }
    else
    {
        for (const QString& e : c.emails)
        {
            if (!e.trimmed().isEmpty()) lines.append(QStringLiteral("EMAIL;TYPE=HOME:%1").arg(escapeVCard(e.trimmed())));
        }
    }

    for (const auto& lv : c.urls)
    {
        if (lv.value.trimmed().isEmpty()) continue;
        lines.append(QStringLiteral("URL;TYPE=%1:%2").arg(normalizeTypeParam(lv.label), escapeVCard(lv.value.trimmed())));
    }

    for (const auto& pa : c.typedAddresses)
    {
        if (pa.street.isEmpty() && pa.city.isEmpty() && pa.region.isEmpty() &&
            pa.postalCode.isEmpty() && pa.country.isEmpty())
        {
            continue;
        }
        lines.append(QStringLiteral("ADR;TYPE=%1:;;%2;%3;%4;%5;%6")
                         .arg(normalizeTypeParam(pa.label), escapeVCard(pa.street), escapeVCard(pa.city),
                              escapeVCard(pa.region), escapeVCard(pa.postalCode), escapeVCard(pa.country)));
    }

    if (c.birthdayMonth >= 1 && c.birthdayMonth <= 12 && c.birthdayDay >= 1 && c.birthdayDay <= 31)
    {
        if (c.birthdayYear > 0)
        {
            lines.append(QStringLiteral("BDAY:%1-%2-%3")
                             .arg(c.birthdayYear, 4, 10, QLatin1Char('0'))
                             .arg(c.birthdayMonth, 2, 10, QLatin1Char('0'))
                             .arg(c.birthdayDay, 2, 10, QLatin1Char('0')));
        }
        else
        {
            lines.append(QStringLiteral("BDAY:--%1%2")
                             .arg(c.birthdayMonth, 2, 10, QLatin1Char('0'))
                             .arg(c.birthdayDay, 2, 10, QLatin1Char('0')));
        }
    }

    for (const auto& lv : c.relatedNames)
    {
        if (lv.value.trimmed().isEmpty()) continue;
        lines.append(QStringLiteral("RELATED;TYPE=%1:%2").arg(normalizeTypeParam(lv.label), escapeVCard(lv.value.trimmed())));
    }

    for (const auto& im : c.imHandles)
    {
        if (im.username.trimmed().isEmpty()) continue;
        const QString proto = sanitizeVCardToken(im.protocol.toLower(), QStringLiteral("jabber")).toLower();
        lines.append(QStringLiteral("IMPP;TYPE=%1:%2:%3").arg(normalizeTypeParam(im.label), proto, escapeVCard(im.username.trimmed())));
    }

    if (!c.notes.isEmpty())
    {
        lines.append(QStringLiteral("NOTE:%1").arg(escapeVCard(c.notes)));
    }

    lines.append(QStringLiteral("END:VCARD"));
    return (lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8();
}

QByteArray serializeVCards(const QList<ContactsApiUtil::ContactDetail>& contacts)
{
    QByteArray out;
    for (const auto& c : contacts)
    {
        out += serializeVCard(c);
    }
    return out;
}

QList<ContactsApiUtil::ContactDetail> parseVCards(const QByteArray& raw)
{
    constexpr qsizetype kMaxVCardBytes = 8 * 1024 * 1024;
    constexpr int kMaxVCardCount = 1000;
    if (raw.isEmpty() || raw.size() > kMaxVCardBytes)
    {
        return {};
    }
    QString text = QString::fromUtf8(raw);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    // Unfold RFC continuation lines ("\n " or "\n\t")
    QStringList unfolded;
    for (const QString& line : text.split(QLatin1Char('\n')))
    {
        if (!unfolded.isEmpty() && !line.isEmpty() &&
            (line.at(0) == QLatin1Char(' ') || line.at(0) == QLatin1Char('\t')))
        {
            unfolded.last() += line.mid(1);
        }
        else
        {
            unfolded.append(line);
        }
    }

    QList<ContactsApiUtil::ContactDetail> out;
    bool inCard = false;
    ContactsApiUtil::ContactDetail c;

    for (const QString& line : unfolded)
    {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        if (trimmed.compare(QStringLiteral("BEGIN:VCARD"), Qt::CaseInsensitive) == 0)
        {
            if (out.size() >= kMaxVCardCount)
            {
                break;
            }
            inCard = true;
            c = ContactsApiUtil::ContactDetail{};
            continue;
        }
        if (trimmed.compare(QStringLiteral("END:VCARD"), Qt::CaseInsensitive) == 0)
        {
            if (inCard)
            {
                if (c.name.isEmpty())
                {
                    c.name = (c.givenName + QLatin1Char(' ') + c.familyName).trimmed();
                }
                if (c.name.isEmpty() && !c.organization.isEmpty()) c.name = c.organization;
                if (c.name.isEmpty() && !c.emails.isEmpty()) c.name = c.emails.first();
                if (c.name.isEmpty() && !c.phones.isEmpty()) c.name = c.phones.first();
                if (!c.name.isEmpty())
                {
                    c.initials = initialsFor(c.name);
                    c.color = colorForKey(c.name);
                    out.append(c);
                }
            }
            inCard = false;
            continue;
        }
        if (!inCard) continue;

        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0) continue;
        const QString head = line.left(colon);
        const QString val = line.mid(colon + 1);

        const int semi = head.indexOf(QLatin1Char(';'));
        QString prop = (semi >= 0 ? head.left(semi) : head).trimmed().toUpper();
        const QString params = (semi >= 0 ? head.mid(semi + 1) : QString()).toUpper();

        // Strip Apple/macOS group prefix like "item1.EMAIL"
        const int dot = prop.lastIndexOf(QLatin1Char('.'));
        if (dot >= 0) prop = prop.mid(dot + 1);

        if (prop == QLatin1String("FN"))
        {
            c.name = unescapeVCard(val).trimmed();
        }
        else if (prop == QLatin1String("N"))
        {
            const QStringList p = splitUnescapedSemicolons(val);
            if (p.size() > 0) c.familyName = p[0].trimmed();
            if (p.size() > 1) c.givenName = p[1].trimmed();
            if (p.size() > 2) c.middleName = p[2].trimmed();
            if (p.size() > 3) c.honorificPrefix = p[3].trimmed();
            if (p.size() > 4) c.honorificSuffix = p[4].trimmed();
        }
        else if (prop == QLatin1String("NICKNAME"))
        {
            c.nickname = unescapeVCard(val).trimmed();
        }
        else if (prop == QLatin1String("ORG"))
        {
            const QStringList p = splitUnescapedSemicolons(val);
            if (p.size() > 0) c.organization = p[0].trimmed();
            if (p.size() > 1) c.department = p[1].trimmed();
        }
        else if (prop == QLatin1String("TITLE"))
        {
            c.jobTitle = unescapeVCard(val).trimmed();
        }
        else if (prop == QLatin1String("X-ABSHOWAS"))
        {
            if (val.trimmed().compare(QStringLiteral("COMPANY"), Qt::CaseInsensitive) == 0)
            {
                c.isCompany = true;
            }
        }
        else if (prop == QLatin1String("X-PHONETIC-FIRST-NAME"))
        {
            c.phoneticGivenName = unescapeVCard(val).trimmed();
        }
        else if (prop == QLatin1String("X-PHONETIC-LAST-NAME"))
        {
            c.phoneticFamilyName = unescapeVCard(val).trimmed();
        }
        else if (prop == QLatin1String("TEL"))
        {
            const QString phone = unescapeVCard(val).trimmed();
            if (!phone.isEmpty())
            {
                c.typedPhones.append({extractTypeLabel(params, QStringLiteral("mobile")), phone});
                if (!c.phones.contains(phone)) c.phones.append(phone);
            }
        }
        else if (prop == QLatin1String("EMAIL"))
        {
            const QString email = unescapeVCard(val).trimmed();
            if (!email.isEmpty())
            {
                c.typedEmails.append({extractTypeLabel(params, QStringLiteral("home")), email});
                if (!c.emails.contains(email)) c.emails.append(email);
            }
        }
        else if (prop == QLatin1String("URL"))
        {
            const QString url = unescapeVCard(val).trimmed();
            if (!url.isEmpty())
            {
                c.urls.append({extractTypeLabel(params, QStringLiteral("home page")), url});
            }
        }
        else if (prop == QLatin1String("ADR"))
        {
            const QStringList p = splitUnescapedSemicolons(val);
            ContactsApiUtil::PostalAddress pa;
            pa.label = extractTypeLabel(params, QStringLiteral("home"));
            if (p.size() > 2) pa.street = p[2].trimmed();
            if (p.size() > 3) pa.city = p[3].trimmed();
            if (p.size() > 4) pa.region = p[4].trimmed();
            if (p.size() > 5) pa.postalCode = p[5].trimmed();
            if (p.size() > 6) pa.country = p[6].trimmed();
            pa.formatted = formatAddress(pa);
            if (!pa.formatted.isEmpty())
            {
                c.typedAddresses.append(pa);
                if (!c.addresses.contains(pa.formatted)) c.addresses.append(pa.formatted);
            }
        }
        else if (prop == QLatin1String("BDAY"))
        {
            parseBdayValue(val, c);
        }
        else if (prop == QLatin1String("RELATED"))
        {
            const QString person = unescapeVCard(val).trimmed();
            if (!person.isEmpty())
            {
                c.relatedNames.append({extractTypeLabel(params, QStringLiteral("other")), person});
            }
        }
        else if (prop == QLatin1String("IMPP"))
        {
            const QString rawIm = unescapeVCard(val).trimmed();
            const int schemeColon = rawIm.indexOf(QLatin1Char(':'));
            ContactsApiUtil::ImHandle im;
            im.label = extractTypeLabel(params, QStringLiteral("home"));
            if (schemeColon > 0)
            {
                im.protocol = rawIm.left(schemeColon).trimmed().toLower();
                im.username = rawIm.mid(schemeColon + 1).trimmed();
            }
            else
            {
                im.protocol = QStringLiteral("other");
                im.username = rawIm;
            }
            if (!im.username.isEmpty()) c.imHandles.append(im);
        }
        else if (prop == QLatin1String("NOTE"))
        {
            c.notes = unescapeVCard(val).trimmed();
        }
    }

    return out;
}

} // namespace ContactsVCardUtil

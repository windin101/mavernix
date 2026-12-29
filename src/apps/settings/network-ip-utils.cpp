#include "network-ip-utils.hpp"

#include <QAbstractSocket>
#include <QHostAddress>
#include <QRegularExpression>

#include <cstdint>

namespace NetworkIpUtils
{

QString prefixToSubnetMask(int prefix)
{
    if (prefix < 0 || prefix > 32)
    {
        return QString();
    }
    const quint32 mask = (prefix == 0) ? 0U : ((~quint32{0}) << (32 - prefix));
    return QHostAddress(mask).toString();
}

int subnetMaskToPrefix(const QString& input)
{
    QString trimmed = input.trimmed();
    if (trimmed.isEmpty())
    {
        return -1;
    }

    // CIDR prefix form: "24" or "/24".
    if (!trimmed.contains(QLatin1Char('.')))
    {
        if (trimmed.startsWith(QLatin1Char('/')))
        {
            trimmed.remove(0, 1);
        }
        if (trimmed.isEmpty())
        {
            return -1;
        }
        for (QChar ch : trimmed)
        {
            if (!ch.isDigit())
            {
                return -1;
            }
        }
        bool ok = false;
        const int prefix = trimmed.toInt(&ok);
        return (ok && prefix >= 0 && prefix <= 32) ? prefix : -1;
    }

    // Dotted decimal IPv4 mask.
    if (!isValidIpv4(trimmed))
    {
        return -1;
    }
    QHostAddress addr(trimmed);
    const quint32 v = addr.toIPv4Address();
    const std::uint64_t inv64 = static_cast<std::uint64_t>(~v) & 0xffffffffULL;
    if ((inv64 & (inv64 + 1ULL)) != 0ULL)
    {
        return -1;
    }

    int prefix = 0;
    for (int bit = 31; bit >= 0; --bit)
    {
        if (((v >> bit) & 1U) != 0U)
        {
            ++prefix;
        }
        else
        {
            break;
        }
    }
    return prefix;
}

bool isValidIpv4(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.count(QLatin1Char('.')) != 3)
    {
        return false;
    }
    const QStringList octets = trimmed.split(QLatin1Char('.'));
    if (octets.size() != 4)
    {
        return false;
    }
    for (const QString& octet : octets)
    {
        if (octet.isEmpty() || octet.size() > 3)
        {
            return false;
        }
        for (QChar ch : octet)
        {
            if (!ch.isDigit())
            {
                return false;
            }
        }
    }
    QHostAddress addr;
    return addr.setAddress(trimmed) && addr.protocol() == QAbstractSocket::IPv4Protocol;
}

bool isValidIpv6(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
    {
        return false;
    }
    QHostAddress addr;
    return addr.setAddress(trimmed) && addr.protocol() == QAbstractSocket::IPv6Protocol;
}

bool isValidIpv4Cidr(const QString& cidr)
{
    const QString trimmed = cidr.trimmed();
    const int slash = trimmed.indexOf(QLatin1Char('/'));
    if (slash <= 0 || trimmed.indexOf(QLatin1Char('/'), slash + 1) != -1)
    {
        return false;
    }
    const QString ip = trimmed.left(slash).trimmed();
    const QString prefix_str = trimmed.mid(slash + 1).trimmed();
    if (!isValidIpv4(ip) || prefix_str.isEmpty())
    {
        return false;
    }
    for (QChar ch : prefix_str)
    {
        if (!ch.isDigit())
        {
            return false;
        }
    }
    bool ok = false;
    const int prefix = prefix_str.toInt(&ok);
    return ok && prefix >= 0 && prefix <= 32;
}

bool isValidMacAddress(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
    {
        return true;
    }
    const QString lower = trimmed.toLower();
    if (lower == QLatin1String("permanent") || lower == QLatin1String("preserve") || lower == QLatin1String("random") ||
        lower == QLatin1String("stable"))
    {
        return true;
    }
    static const QRegularExpression mac_re(QStringLiteral("^[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}$"));
    return mac_re.match(trimmed).hasMatch();
}

QString unescapeNmcliValue(const QString& raw)
{
    QString out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i)
    {
        if (raw[i] == QLatin1Char('\\') && i + 1 < raw.size())
        {
            ++i;
            out.append(raw[i]);
        }
        else
        {
            out.append(raw[i]);
        }
    }
    return out;
}

QMap<QString, QStringList> parseNmcliTerseFields(const QString& output)
{
    QMap<QString, QStringList> result;
    static const QRegularExpression index_suffix(QStringLiteral("\\[\\d+\\]$"));

    const QStringList lines = output.split(QLatin1Char('\n'));
    for (QString line : lines)
    {
        if (line.endsWith(QLatin1Char('\r')))
        {
            line.chop(1);
        }
        if (line.isEmpty())
        {
            continue;
        }

        int split_pos = -1;
        int backslashes = 0;
        for (int i = 0; i < line.size(); ++i)
        {
            const QChar ch = line[i];
            if (ch == QLatin1Char('\\'))
            {
                ++backslashes;
                continue;
            }
            if (ch == QLatin1Char(':') && (backslashes % 2) == 0)
            {
                split_pos = i;
                break;
            }
            backslashes = 0;
        }
        if (split_pos <= 0)
        {
            continue;
        }

        QString key = line.left(split_pos);
        key.remove(index_suffix);
        const QString value = unescapeNmcliValue(line.mid(split_pos + 1)).trimmed();
        if (!value.isEmpty() && value != QLatin1String("--"))
        {
            result[key].append(value);
        }
    }
    return result;
}

static bool parseStructuredRouteBlock(const QString& block, StaticRoute& route)
{
    static const QRegularExpression ip_re(QStringLiteral("\\bip\\s*=\\s*([^,}\\s]+)"));
    static const QRegularExpression nh_re(QStringLiteral("\\bnh\\s*=\\s*([^,}\\s]+)"));
    static const QRegularExpression mt_re(QStringLiteral("\\bmt\\s*=\\s*([^,}\\s]+)"));
    const auto ip_match = ip_re.match(block);
    const auto nh_match = nh_re.match(block);
    if (!ip_match.hasMatch())
    {
        return false;
    }
    route.destination = ip_match.captured(1).trimmed();
    route.gateway = nh_match.hasMatch() ? nh_match.captured(1).trimmed() : QString();
    const auto mt_match = mt_re.match(block);
    route.metric = mt_match.hasMatch() ? mt_match.captured(1).trimmed() : QString();
    return true;
}

QList<StaticRoute> parseNmcliRoutes(const QStringList& rawEntries)
{
    QList<StaticRoute> routes;
    static const QRegularExpression block_re(QStringLiteral("\\{([^}]+)\\}"));
    static const QRegularExpression ws_re(QStringLiteral("\\s+"));

    for (const QString& raw : rawEntries)
    {
        const QString entry = raw.trimmed();
        if (entry.isEmpty() || entry == QLatin1String("--"))
        {
            continue;
        }

        if (entry.contains(QLatin1Char('{')) && entry.contains(QLatin1Char('}')))
        {
            auto it = block_re.globalMatch(entry);
            while (it.hasNext())
            {
                const QString block = it.next().captured(1);
                StaticRoute route;
                if (parseStructuredRouteBlock(block, route) && !route.destination.isEmpty())
                {
                    routes.append(route);
                }
            }
            continue;
        }

        // Terse form: may contain multiple comma-separated routes:
        // "10.0.0.0/8 192.168.0.1 100, 172.16.0.0/12 192.168.0.1"
        const QStringList parts = entry.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString& part : parts)
        {
            const QStringList tokens = part.trimmed().split(ws_re, Qt::SkipEmptyParts);
            if (tokens.size() >= 2 && isValidIpv4Cidr(tokens[0]))
            {
                StaticRoute route;
                route.destination = tokens[0];
                route.gateway = tokens[1];
                if (tokens.size() >= 3)
                {
                    route.metric = tokens[2];
                }
                routes.append(route);
            }
        }
    }
    return routes;
}

QString formatNmcliRoutesArg(const QList<StaticRoute>& routes)
{
    QStringList formatted;
    for (const StaticRoute& route : routes)
    {
        const QString dest = route.destination.trimmed();
        const QString gw = route.gateway.trimmed();
        const QString mt = route.metric.trimmed();
        if (dest.isEmpty() || gw.isEmpty())
        {
            continue;
        }
        if (!mt.isEmpty())
        {
            formatted.append(QStringLiteral("%1 %2 %3").arg(dest, gw, mt));
        }
        else
        {
            formatted.append(QStringLiteral("%1 %2").arg(dest, gw));
        }
    }
    return formatted.join(QStringLiteral(", "));
}

QString formatIpv4MethodLabel(const QString& method, bool hasManualAddress)
{
    if (method == QLatin1String("auto"))
    {
        return hasManualAddress ? QStringLiteral("Using DHCP with Manual Address") : QStringLiteral("Using DHCP");
    }
    if (method == QLatin1String("manual"))
    {
        return QStringLiteral("Manually");
    }
    if (method == QLatin1String("link-local"))
    {
        return QStringLiteral("Link-Local Only");
    }
    if (method == QLatin1String("disabled"))
    {
        return QStringLiteral("Off");
    }
    if (method == QLatin1String("shared"))
    {
        return QStringLiteral("Shared to Other Computers");
    }
    return method.isEmpty() ? QStringLiteral("Unknown") : method;
}

QStringList splitCsvTrimmed(const QString& value)
{
    QStringList out;
    const QStringList parts = value.split(QLatin1Char(','));
    for (const QString& raw : parts)
    {
        const QString trimmed = raw.trimmed();
        if (!trimmed.isEmpty() && trimmed != QLatin1String("--"))
        {
            out.append(trimmed);
        }
    }
    return out;
}

} // namespace NetworkIpUtils

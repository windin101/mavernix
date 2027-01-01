// Shared anti-SSRF URL validation and async DNS public-IP verification helpers.
// Header-only, Qt Core + Qt Network only (safe for libshellnative.so and apps).

#pragma once

#include <QHostAddress>
#include <QHostInfo>
#include <QObject>
#include <QString>
#include <QUrl>

#include <cstdint>
#include <functional>

namespace UrlSafety
{

inline bool isPublicIpv4(quint32 ip)
{
    const quint8 a = static_cast<quint8>((ip >> 24) & 0xffU);
    const quint8 b = static_cast<quint8>((ip >> 16) & 0xffU);
    const quint8 c = static_cast<quint8>((ip >> 8) & 0xffU);

    if (a == 0) return false;                              // 0.0.0.0/8 (this network / unspecified)
    if (a == 10) return false;                             // 10.0.0.0/8 (RFC1918)
    if (a == 100 && b >= 64 && b <= 127) return false;     // 100.64.0.0/10 (CGNAT)
    if (a == 127) return false;                            // 127.0.0.0/8 (loopback)
    if (a == 169 && b == 254) return false;                // 169.254.0.0/16 (link-local / metadata)
    if (a == 172 && b >= 16 && b <= 31) return false;      // 172.16.0.0/12 (RFC1918)
    if (a == 192 && b == 0 && c == 0) return false;        // 192.0.0.0/24 (IETF protocol assignments)
    if (a == 192 && b == 168) return false;                // 192.168.0.0/16 (RFC1918)
    if (a == 198 && (b == 18 || b == 19)) return false;    // 198.18.0.0/15 (benchmarking)
    if (a >= 224) return false;                            // 224.0.0.0/4 (multicast) & 240.0.0.0/4 (reserved)
    return true;
}

inline bool isPublicIpAddress(const QHostAddress& addr)
{
    if (addr.isNull() || addr.isLoopback() || addr.isMulticast() || addr.isBroadcast() || addr.isLinkLocal())
    {
        return false;
    }

    bool isV4 = false;
    const quint32 v4 = addr.toIPv4Address(&isV4);
    if (isV4)
    {
        return isPublicIpv4(v4);
    }

    if (addr.protocol() == QAbstractSocket::IPv6Protocol)
    {
        const Q_IPV6ADDR b = addr.toIPv6Address();
        bool allZero = true;
        for (int i = 0; i < 16; ++i)
        {
            if (b[i] != 0)
            {
                allZero = false;
                break;
            }
        }
        if (allZero) return false;                                     // ::
        if (b[0] == 0xfe && (b[1] & 0xc0) == 0x80) return false;       // fe80::/10 (link-local)
        if (b[0] == 0xfe && (b[1] & 0xc0) == 0xc0) return false;       // fec0::/10 (deprecated site-local)
        if ((b[0] & 0xfe) == 0xfc) return false;                       // fc00::/7 (ULA)
        if (b[0] == 0xff) return false;                                // ff00::/8 (multicast)
        return true;
    }

    return false;
}

inline QString normalizeHostForCheck(const QString& rawHost)
{
    QString host = rawHost.trimmed().toLower();
    while (host.endsWith(QLatin1Char('.')))
    {
        host.chop(1);
    }
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')) && host.size() > 2)
    {
        host = host.mid(1, host.size() - 2);
    }
    // Strip IPv6 zone ID if present (e.g. fe80::1%eth0).
    const int pct = host.indexOf(QLatin1Char('%'));
    if (pct >= 0)
    {
        host = host.left(pct);
    }
    return host;
}

inline bool isDisallowedHostName(const QString& normalizedHost)
{
    if (normalizedHost.isEmpty())
    {
        return true;
    }
    if (normalizedHost == QLatin1String("localhost") ||
        normalizedHost.endsWith(QLatin1String(".localhost")) ||
        normalizedHost.endsWith(QLatin1String(".local")) ||
        normalizedHost.endsWith(QLatin1String(".internal")) ||
        normalizedHost.endsWith(QLatin1String(".home.arpa")) ||
        normalizedHost.endsWith(QLatin1String(".lan")) ||
        normalizedHost.endsWith(QLatin1String(".localdomain")))
    {
        return true;
    }
    return false;
}

inline bool isSafePublicHttpUrl(const QString& raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
    {
        return false;
    }
    for (const QChar ch : trimmed)
    {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7f || ch.isSpace())
        {
            return false;
        }
    }

    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid())
    {
        return false;
    }
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
    {
        return false;
    }
    if (!url.userInfo().isEmpty())
    {
        return false;
    }

    const QString host = normalizeHostForCheck(url.host());
    if (isDisallowedHostName(host))
    {
        return false;
    }

    QHostAddress addr;
    if (addr.setAddress(host))
    {
        return isPublicIpAddress(addr);
    }

    // Reject single-label internal hostnames (e.g. "intranet", "router").
    if (!host.contains(QLatin1Char('.')))
    {
        return false;
    }
    return true;
}

inline void validateHostPublicAsync(const QString& rawHost, QObject* context,
                                    std::function<void(bool ok, const QString& err)> done)
{
    const QString host = normalizeHostForCheck(rawHost);
    if (isDisallowedHostName(host))
    {
        done(false, QStringLiteral("Blocked internal or localhost destination."));
        return;
    }

    QHostAddress addr;
    if (addr.setAddress(host))
    {
        if (isPublicIpAddress(addr))
        {
            done(true, QString());
        }
        else
        {
            done(false, QStringLiteral("Blocked non-public IP destination."));
        }
        return;
    }

    if (!host.contains(QLatin1Char('.')))
    {
        done(false, QStringLiteral("Blocked single-label internal hostname."));
        return;
    }

    QHostInfo::lookupHost(host, context, [done = std::move(done)](const QHostInfo& info) {
        if (info.error() != QHostInfo::NoError || info.addresses().isEmpty())
        {
            done(false, info.errorString().isEmpty() ? QStringLiteral("DNS lookup failed.") : info.errorString());
            return;
        }
        for (const QHostAddress& resolved : info.addresses())
        {
            if (!isPublicIpAddress(resolved))
            {
                done(false, QStringLiteral("Blocked host resolving to a non-public IP address."));
                return;
            }
        }
        done(true, QString());
    });
}

} // namespace UrlSafety

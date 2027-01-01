#include "news-store.hpp"

#include "../common/url-safety.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDBusInterface>
#include <QDBusPendingCall>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>
#include <memory>

namespace NewsBackend
{

namespace
{

constexpr int kMaxHistory = 200;
constexpr int kMaxThumbConcurrent = 6;
constexpr int kMaxOgDiscoveryPerRefresh = 12;
constexpr int kMaxOgConcurrent = 3;
constexpr int kNetworkTimeoutMs = 15000;
constexpr int kHardWallTimeoutMs = 25000;
constexpr int kMaxRedirects = 5;
constexpr qint64 kMaxOgBytes = 128 * 1024;
constexpr qint64 kMaxFeedBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxArticleBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxThumbBytes = 5 * 1024 * 1024;
constexpr qint64 kMaxOpmlBytes = 2 * 1024 * 1024;
constexpr int kMaxCustomChannels = 200;
constexpr int kMaxThumbMemoryCount = 120;
constexpr int kMaxThumbDiskFiles = 500;
constexpr qint64 kMaxThumbDiskBytes = 100LL * 1024 * 1024;
constexpr int kMaxThumbDim = 4096;

QString decodeHtmlEntities(const QString& input)
{
    QString out = input;
    out.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
    out.replace(QLatin1String("&amp;"), QLatin1String("&"));
    out.replace(QLatin1String("&lt;"), QLatin1String("<"));
    out.replace(QLatin1String("&gt;"), QLatin1String(">"));
    out.replace(QLatin1String("&quot;"), QLatin1String("\""));
    out.replace(QLatin1String("&#39;"), QLatin1String("'"));
    out.replace(QLatin1String("&apos;"), QLatin1String("'"));
    out.replace(QLatin1String("&rsquo;"), QStringLiteral("\u2019"));
    out.replace(QLatin1String("&lsquo;"), QStringLiteral("\u2018"));
    out.replace(QLatin1String("&rdquo;"), QStringLiteral("\u201D"));
    out.replace(QLatin1String("&ldquo;"), QStringLiteral("\u201C"));
    out.replace(QLatin1String("&mdash;"), QStringLiteral("\u2014"));
    out.replace(QLatin1String("&ndash;"), QStringLiteral("\u2013"));
    out.replace(QLatin1String("&hellip;"), QStringLiteral("\u2026"));

    static const QRegularExpression numericDec(QStringLiteral("&#(\\d+);"));
    QRegularExpressionMatchIterator it = numericDec.globalMatch(out);
    QVector<std::pair<QString, QString>> replacements;
    while (it.hasNext())
    {
        const QRegularExpressionMatch m = it.next();
        bool ok = false;
        const uint cp = m.captured(1).toUInt(&ok);
        if (ok && cp > 0 && cp <= 0x10FFFF)
        {
            replacements.append({m.captured(0), QString::fromUcs4(reinterpret_cast<const char32_t*>(&cp), 1)});
        }
    }
    for (const auto& r : replacements)
    {
        out.replace(r.first, r.second);
    }

    static const QRegularExpression numericHex(QStringLiteral("&#[xX]([0-9a-fA-F]+);"));
    QRegularExpressionMatchIterator hit = numericHex.globalMatch(out);
    replacements.clear();
    while (hit.hasNext())
    {
        const QRegularExpressionMatch m = hit.next();
        bool ok = false;
        const uint cp = m.captured(1).toUInt(&ok, 16);
        if (ok && cp > 0 && cp <= 0x10FFFF)
        {
            replacements.append({m.captured(0), QString::fromUcs4(reinterpret_cast<const char32_t*>(&cp), 1)});
        }
    }
    for (const auto& r : replacements)
    {
        out.replace(r.first, r.second);
    }
    return out;
}

QString escapeHtmlText(const QString& text)
{
    QString out = text;
    out.replace(QLatin1Char('&'), QLatin1String("&amp;"));
    out.replace(QLatin1Char('<'), QLatin1String("&lt;"));
    out.replace(QLatin1Char('>'), QLatin1String("&gt;"));
    out.replace(QLatin1Char('"'), QLatin1String("&quot;"));
    return out;
}

qint64 parseFeedDate(const QString& raw)
{
    const QString s = raw.trimmed();
    if (s.isEmpty())
    {
        return 0;
    }
    QDateTime dt = QDateTime::fromString(s, Qt::RFC2822Date);
    if (!dt.isValid())
    {
        dt = QDateTime::fromString(s, Qt::ISODateWithMs);
    }
    if (!dt.isValid())
    {
        dt = QDateTime::fromString(s, Qt::ISODate);
    }
    if (!dt.isValid())
    {
        static const QStringList patterns = {
            QStringLiteral("ddd, d MMM yyyy HH:mm:ss t"),
            QStringLiteral("ddd, dd MMM yyyy HH:mm:ss t"),
            QStringLiteral("yyyy-MM-dd HH:mm:ss"),
            QStringLiteral("yyyy-MM-dd"),
        };
        for (const QString& pat : patterns)
        {
            dt = QDateTime::fromString(s, pat);
            if (dt.isValid())
            {
                break;
            }
        }
    }
    return dt.isValid() ? dt.toSecsSinceEpoch() : 0;
}

QString extractFirstImgFromHtml(const QString& html)
{
    static const QRegularExpression imgRe(
        QStringLiteral("<img\\b[^>]*\\bsrc\\s*=\\s*[\"']([^\"']+)[\"'][^>]*>"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator it = imgRe.globalMatch(html);
    while (it.hasNext())
    {
        const QString url = decodeHtmlEntities(it.next().captured(1)).trimmed();
        if (isSafeHttpUrl(url))
        {
            return url;
        }
    }
    return {};
}

void considerImageCandidate(const QString& url, int width, QString& bestUrl, int& bestScore)
{
    const QString clean = decodeHtmlEntities(url).trimmed();
    if (!isSafeHttpUrl(clean))
    {
        return;
    }
    const QString lower = clean.toLower();
    if (lower.endsWith(QLatin1String(".svg")) || lower.contains(QLatin1String("1x1")) ||
        lower.contains(QLatin1String("pixel.")) || lower.contains(QLatin1String("tracking")))
    {
        return;
    }
    // Prefer high-resolution photos around 600-1400px over tiny 140px thumbnails.
    int score = 100;
    if (width > 0)
    {
        if (width <= 1600)
        {
            score = width;
        }
        else
        {
            score = 1550; // still usable, slightly prefer <=1600px to save bandwidth
        }
    }
    else if (bestUrl.isEmpty())
    {
        score = 100;
    }
    else
    {
        return;
    }

    if (score > bestScore)
    {
        bestScore = score;
        bestUrl = clean;
    }
}

QString extractAttrValue(const QString& tagAttrs, const QString& attrName)
{
    const QString pattern = QStringLiteral("(?:^|\\s)%1\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))")
                                .arg(QRegularExpression::escape(attrName));
    const QRegularExpression re(pattern, QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(tagAttrs);
    if (!m.hasMatch())
    {
        return {};
    }
    if (!m.captured(1).isNull()) return decodeHtmlEntities(m.captured(1)).trimmed();
    if (!m.captured(2).isNull()) return decodeHtmlEntities(m.captured(2)).trimmed();
    return decodeHtmlEntities(m.captured(3)).trimmed();
}

QString resolveAgainstBase(const QString& rawUrl, const QUrl& baseUrl)
{
    const QString trimmed = decodeHtmlEntities(rawUrl).trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }
    if (trimmed.startsWith(QLatin1String("javascript:"), Qt::CaseInsensitive) ||
        trimmed.startsWith(QLatin1String("data:"), Qt::CaseInsensitive) ||
        trimmed.startsWith(QLatin1String("vbscript:"), Qt::CaseInsensitive))
    {
        return {};
    }
    const QUrl parsed(trimmed);
    const QUrl resolved = parsed.isRelative() ? baseUrl.resolved(parsed) : parsed;
    const QString finalStr = resolved.toString(QUrl::FullyEncoded);
    return isSafeHttpUrl(finalStr) ? finalStr : QString();
}

void removeHtmlBlocks(QString& html, const QStringList& tagNames)
{
    QSet<QString> dropSet;
    for (const QString& t : tagNames)
    {
        dropSet.insert(t.toLower());
    }
    QString out;
    out.reserve(html.size());
    const qsizetype len = html.size();
    qsizetype pos = 0;
    while (pos < len)
    {
        const qsizetype lt = html.indexOf(QLatin1Char('<'), pos);
        if (lt < 0)
        {
            out.append(QStringView(html).mid(pos));
            break;
        }
        out.append(QStringView(html).mid(pos, lt - pos));
        // HTML comment
        if (lt + 3 < len && html.mid(lt, 4) == QLatin1String("<!--"))
        {
            const qsizetype endC = html.indexOf(QLatin1String("-->"), lt + 4);
            pos = (endC >= 0) ? (endC + 3) : len;
            continue;
        }
        qsizetype gt = html.indexOf(QLatin1Char('>'), lt + 1);
        if (gt < 0)
        {
            break;
        }
        qsizetype nameStart = lt + 1;
        if (nameStart < gt && html[nameStart] == QLatin1Char('/'))
        {
            out.append(QStringView(html).mid(lt, gt - lt + 1));
            pos = gt + 1;
            continue;
        }
        qsizetype nameEnd = nameStart;
        while (nameEnd < gt && (html[nameEnd].isLetterOrNumber() || html[nameEnd] == QLatin1Char('-')))
        {
            ++nameEnd;
        }
        const QString tag = html.mid(nameStart, nameEnd - nameStart).toLower();
        const bool selfClosing = (gt > lt && html[gt - 1] == QLatin1Char('/'));
        if (dropSet.contains(tag))
        {
            if (selfClosing)
            {
                pos = gt + 1;
                continue;
            }
            const QString closePat = QStringLiteral("</") + tag;
            qsizetype search = gt + 1;
            qsizetype closePos = -1;
            while (search < len)
            {
                const qsizetype candidate = html.indexOf(closePat, search, Qt::CaseInsensitive);
                if (candidate < 0)
                {
                    break;
                }
                const qsizetype after = candidate + closePat.size();
                if (after >= len || html[after] == QLatin1Char('>') || html[after].isSpace())
                {
                    const qsizetype closeGt = html.indexOf(QLatin1Char('>'), after);
                    closePos = (closeGt >= 0) ? (closeGt + 1) : len;
                    break;
                }
                search = after;
            }
            pos = (closePos >= 0) ? closePos : len;
            continue;
        }
        out.append(QStringView(html).mid(lt, gt - lt + 1));
        pos = gt + 1;
    }
    html = std::move(out);
}

QString sanitizeReaderBodyHtml(const QString& rawHtml, const QUrl& baseUrl)
{
    QString out;
    out.reserve(rawHtml.size());
    const qsizetype len = rawHtml.size();
    qsizetype pos = 0;
    while (pos < len)
    {
        const qsizetype lt = rawHtml.indexOf(QLatin1Char('<'), pos);
        if (lt < 0)
        {
            out += escapeHtmlText(decodeHtmlEntities(rawHtml.mid(pos)));
            break;
        }
        if (lt > pos)
        {
            out += escapeHtmlText(decodeHtmlEntities(rawHtml.mid(pos, lt - pos)));
        }
        if (lt + 3 < len && rawHtml.mid(lt, 4) == QLatin1String("<!--"))
        {
            const qsizetype endC = rawHtml.indexOf(QLatin1String("-->"), lt + 4);
            pos = (endC >= 0) ? (endC + 3) : len;
            continue;
        }
        const qsizetype gt = rawHtml.indexOf(QLatin1Char('>'), lt + 1);
        if (gt < 0)
        {
            break;
        }
        const QString tok = rawHtml.mid(lt, gt - lt + 1);
        pos = gt + 1;

        const bool closing = tok.startsWith(QLatin1String("</"));
        const QString inner = tok.mid(closing ? 2 : 1, tok.length() - (closing ? 3 : 2)).trimmed();
        qsizetype sp = 0;
        while (sp < inner.size() && !inner[sp].isSpace() && inner[sp] != QLatin1Char('/'))
        {
            ++sp;
        }
        const QString tag = inner.left(sp).toLower();
        const QString attrs = inner.mid(sp);

        if (tag == QLatin1String("p") || tag == QLatin1String("h2") || tag == QLatin1String("h3") ||
            tag == QLatin1String("h4") || tag == QLatin1String("blockquote") || tag == QLatin1String("ul") ||
            tag == QLatin1String("li") || tag == QLatin1String("strong") || tag == QLatin1String("em"))
        {
            out += closing ? QStringLiteral("</%1>").arg(tag) : QStringLiteral("<%1>").arg(tag);
        }
        else if (tag == QLatin1String("a"))
        {
            if (closing)
            {
                out += QLatin1String("</a>");
            }
            else
            {
                const QString href = resolveAgainstBase(extractAttrValue(attrs, QStringLiteral("href")), baseUrl);
                if (!href.isEmpty())
                {
                    out += QStringLiteral("<a href=\"%1\">").arg(escapeHtmlText(href));
                }
            }
        }
        else if (tag == QLatin1String("br") && !closing)
        {
            out += QLatin1String("<br/>");
        }
    }
    return out;
}

QString sanitizeInlineHtml(const QString& rawHtml, const QUrl& baseUrl)
{
    QString out;
    out.reserve(rawHtml.size());
    static const QRegularExpression tokenRe(QStringLiteral("(<!--[^>]*-->|<[^>]+>|[^<]+)"));
    QRegularExpressionMatchIterator it = tokenRe.globalMatch(rawHtml);
    while (it.hasNext())
    {
        const QString tok = it.next().captured(1);
        if (tok.startsWith(QLatin1String("<!--")))
        {
            continue;
        }
        if (!tok.startsWith(QLatin1Char('<')))
        {
            out += escapeHtmlText(decodeHtmlEntities(tok));
            continue;
        }
        const bool closing = tok.startsWith(QLatin1String("</"));
        const QString inner = tok.mid(closing ? 2 : 1, tok.length() - (closing ? 3 : 2)).trimmed();
        const int sp = inner.indexOf(QRegularExpression(QStringLiteral("[\\s/]")));
        const QString tag = (sp >= 0 ? inner.left(sp) : inner).toLower();
        const QString attrs = sp >= 0 ? inner.mid(sp) : QString();

        if (tag == QLatin1String("strong") || tag == QLatin1String("b"))
        {
            out += closing ? QLatin1String("</strong>") : QLatin1String("<strong>");
        }
        else if (tag == QLatin1String("em") || tag == QLatin1String("i"))
        {
            out += closing ? QLatin1String("</em>") : QLatin1String("<em>");
        }
        else if (tag == QLatin1String("a"))
        {
            if (closing)
            {
                out += QLatin1String("</a>");
            }
            else
            {
                const QString href = resolveAgainstBase(extractAttrValue(attrs, QStringLiteral("href")), baseUrl);
                if (!href.isEmpty())
                {
                    out += QStringLiteral("<a href=\"%1\">").arg(escapeHtmlText(href));
                }
            }
        }
        else if (tag == QLatin1String("br") && !closing)
        {
            out += QLatin1String("<br/>");
        }
    }
    return out;
}

bool isBoilerplateParagraph(const QString& plainText)
{
    const QString lower = plainText.trimmed().toLower();
    if (lower.isEmpty())
    {
        return true;
    }
    if (lower.length() < 18 &&
        (lower == QLatin1String("advertisement") || lower == QLatin1String("share") ||
            lower == QLatin1String("read more") || lower == QLatin1String("follow us") ||
            lower == QLatin1String("sponsored")))
    {
        return true;
    }
    static const QStringList noisePhrases = {
        QStringLiteral("accept all cookies"),
        QStringLiteral("we use cookies"),
        QStringLiteral("manage cookie preferences"),
        QStringLiteral("sign up to our newsletter"),
        QStringLiteral("sign up for our free newsletter"),
        QStringLiteral("subscribe to our newsletter"),
        QStringLiteral("skip to main content"),
        QStringLiteral("all rights reserved"),
        QStringLiteral("topics: "),
    };
    for (const QString& phrase : noisePhrases)
    {
        if (lower.contains(phrase) && lower.length() < 260)
        {
            return true;
        }
    }
    return false;
}

QNetworkRequest makeNewsRequest(const QUrl& url)
{
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "MavernixNews/1.0 (Linux; Qt6; Open RSS Reader)");
    req.setRawHeader("Accept", "application/rss+xml, application/atom+xml, application/xml, text/xml, text/html;q=0.9, */*;q=0.8");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(kNetworkTimeoutMs);
    return req;
}

QJsonObject articleToJson(const NewsArticle& a)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), a.id);
    o.insert(QStringLiteral("channelId"), a.channelId);
    o.insert(QStringLiteral("channelName"), a.channelName);
    o.insert(QStringLiteral("countryCode"), a.countryCode);
    o.insert(QStringLiteral("topic"), a.topic);
    o.insert(QStringLiteral("title"), a.title);
    o.insert(QStringLiteral("link"), a.link);
    o.insert(QStringLiteral("summary"), a.summary);
    o.insert(QStringLiteral("contentHtml"), a.contentHtml);
    o.insert(QStringLiteral("author"), a.author);
    o.insert(QStringLiteral("imageUrl"), a.imageUrl);
    o.insert(QStringLiteral("audioUrl"), a.audioUrl);
    o.insert(QStringLiteral("duration"), a.duration);
    o.insert(QStringLiteral("categories"), QJsonArray::fromStringList(a.categories));
    o.insert(QStringLiteral("timestamp"), static_cast<double>(a.timestamp));
    o.insert(QStringLiteral("isTopStory"), a.isTopStory);
    o.insert(QStringLiteral("brandColor"), a.brandColor.isValid() ? a.brandColor.name(QColor::HexRgb) : QString());
    return o;
}

NewsArticle articleFromJson(const QJsonObject& o)
{
    NewsArticle a;
    a.id = o.value(QStringLiteral("id")).toString();
    a.channelId = o.value(QStringLiteral("channelId")).toString();
    a.channelName = o.value(QStringLiteral("channelName")).toString();
    a.countryCode = o.value(QStringLiteral("countryCode")).toString();
    a.topic = o.value(QStringLiteral("topic")).toString();
    a.title = o.value(QStringLiteral("title")).toString();
    a.link = o.value(QStringLiteral("link")).toString();
    a.summary = o.value(QStringLiteral("summary")).toString();
    a.contentHtml = o.value(QStringLiteral("contentHtml")).toString();
    a.author = o.value(QStringLiteral("author")).toString();
    a.imageUrl = o.value(QStringLiteral("imageUrl")).toString();
    a.audioUrl = o.value(QStringLiteral("audioUrl")).toString();
    a.duration = o.value(QStringLiteral("duration")).toString();
    const QJsonArray cats = o.value(QStringLiteral("categories")).toArray();
    for (const QJsonValue& v : cats)
    {
        if (v.isString()) a.categories.append(v.toString());
    }
    a.timestamp = static_cast<qint64>(o.value(QStringLiteral("timestamp")).toDouble());
    a.isTopStory = o.value(QStringLiteral("isTopStory")).toBool();
    const QString col = o.value(QStringLiteral("brandColor")).toString();
    a.brandColor = col.isEmpty() ? QColor(0xfa, 0x2d, 0x48) : QColor(col);
    return a;
}

QJsonObject readerToJson(const NewsReaderContent& r)
{
    QJsonObject o;
    o.insert(QStringLiteral("articleId"), r.articleId);
    o.insert(QStringLiteral("title"), r.title);
    o.insert(QStringLiteral("standfirst"), r.standfirst);
    o.insert(QStringLiteral("author"), r.author);
    o.insert(QStringLiteral("heroImageUrl"), r.heroImageUrl);
    o.insert(QStringLiteral("bodyHtml"), r.bodyHtml);
    o.insert(QStringLiteral("sourceUrl"), r.sourceUrl);
    o.insert(QStringLiteral("likelyTruncatedOrGated"), r.likelyTruncatedOrGated);
    o.insert(QStringLiteral("notice"), r.notice);
    o.insert(QStringLiteral("cachedAt"), static_cast<double>(r.cachedAt));
    return o;
}

NewsReaderContent readerFromJson(const QJsonObject& o)
{
    NewsReaderContent r;
    r.articleId = o.value(QStringLiteral("articleId")).toString();
    r.title = stripHtml(o.value(QStringLiteral("title")).toString());
    r.standfirst = stripHtml(o.value(QStringLiteral("standfirst")).toString());
    r.author = stripHtml(o.value(QStringLiteral("author")).toString());
    const QString srcUrl = o.value(QStringLiteral("sourceUrl")).toString();
    r.sourceUrl = isSafeHttpUrl(srcUrl) ? srcUrl : QString();
    const QString heroUrl = o.value(QStringLiteral("heroImageUrl")).toString();
    r.heroImageUrl = isSafeHttpUrl(heroUrl) ? heroUrl : QString();
    r.bodyHtml = sanitizeReaderBodyHtml(o.value(QStringLiteral("bodyHtml")).toString(), QUrl(r.sourceUrl));
    r.likelyTruncatedOrGated = o.value(QStringLiteral("likelyTruncatedOrGated")).toBool();
    r.notice = stripHtml(o.value(QStringLiteral("notice")).toString());
    r.cachedAt = static_cast<qint64>(o.value(QStringLiteral("cachedAt")).toDouble());
    return r;
}

QJsonObject channelToJson(const NewsChannel& c)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), c.id);
    o.insert(QStringLiteral("name"), c.name);
    o.insert(QStringLiteral("feedUrl"), c.feedUrl);
    o.insert(QStringLiteral("siteUrl"), c.siteUrl);
    o.insert(QStringLiteral("countryCode"), c.countryCode);
    o.insert(QStringLiteral("topic"), c.topic);
    o.insert(QStringLiteral("brandColor"), c.brandColor.isValid() ? c.brandColor.name(QColor::HexRgb) : QString());
    o.insert(QStringLiteral("isSports"), c.isSports);
    o.insert(QStringLiteral("isAudio"), c.isAudio);
    return o;
}

NewsChannel channelFromJson(const QJsonObject& o)
{
    NewsChannel c;
    c.id = o.value(QStringLiteral("id")).toString();
    c.name = o.value(QStringLiteral("name")).toString();
    c.feedUrl = o.value(QStringLiteral("feedUrl")).toString();
    c.siteUrl = o.value(QStringLiteral("siteUrl")).toString();
    c.countryCode = o.value(QStringLiteral("countryCode")).toString(QStringLiteral("INTL"));
    c.topic = o.value(QStringLiteral("topic")).toString(QStringLiteral("World"));
    const QString col = o.value(QStringLiteral("brandColor")).toString();
    c.brandColor = col.isEmpty() ? QColor(0x0a, 0x84, 0xff) : QColor(col);
    c.builtIn = false;
    c.isSports = o.value(QStringLiteral("isSports")).toBool();
    c.isAudio = o.value(QStringLiteral("isAudio")).toBool();
    c.followed = true;
    return c;
}

} // namespace

class SafeAudioProxy : public QObject
{
  public:
    explicit SafeAudioProxy(QNetworkAccessManager& net, QObject* parent = nullptr)
        : QObject(parent), m_net(net)
    {
        connect(&m_server, &QTcpServer::newConnection, this, &SafeAudioProxy::handleNewConnection);
    }

    ~SafeAudioProxy() override
    {
        clearTarget();
        m_server.close();
    }

    QUrl registerTarget(const QUrl& remoteUrl)
    {
        if (!isSafeHttpUrl(remoteUrl.toString(QUrl::FullyEncoded)))
        {
            return {};
        }
        if (!m_server.isListening())
        {
            if (!m_server.listen(QHostAddress::LocalHost, 0))
            {
                return {};
            }
        }
        const quint64 r1 = QRandomGenerator::system()->generate64();
        const quint64 r2 = QRandomGenerator::system()->generate64();
        m_activeToken = QStringLiteral("%1%2").arg(r1, 16, 16, QLatin1Char('0')).arg(r2, 16, 16, QLatin1Char('0')).toLatin1();
        m_activeTargetUrl = remoteUrl;
        return QUrl(QStringLiteral("http://127.0.0.1:%1/stream/%2").arg(m_server.serverPort()).arg(QString::fromLatin1(m_activeToken)));
    }

    void clearTarget()
    {
        m_activeToken.clear();
        m_activeTargetUrl = QUrl();
        for (const QPointer<QNetworkReply>& r : m_activeReplies)
        {
            if (r) r->abort();
        }
        m_activeReplies.clear();
    }

  private:
    static constexpr int kMaxActiveSockets = 4;
    static constexpr qint64 kMaxHeaderBytes = 8 * 1024;
    static constexpr qint64 kMaxStreamBytes = 256LL * 1024 * 1024;
    static constexpr int kHeaderTimeoutMs = 5000;

    static bool constantTimeEq(const QByteArray& a, const QByteArray& b)
    {
        if (a.size() != b.size() || a.isEmpty())
        {
            return false;
        }
        unsigned char diff = 0;
        for (qsizetype i = 0; i < a.size(); ++i)
        {
            diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
        }
        return diff == 0;
    }

    static QByteArray sanitizeHeaderVal(QByteArray val)
    {
        val.replace('\r', ' ');
        val.replace('\n', ' ');
        return val.trimmed();
    }

    static void sendError(QTcpSocket* sock, int code, const char* reason)
    {
        if (!sock || sock->state() != QAbstractSocket::ConnectedState)
        {
            return;
        }
        const QByteArray resp =
            QByteArray("HTTP/1.1 ") + QByteArray::number(code) + " " + reason +
            "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        sock->write(resp);
        sock->disconnectFromHost();
    }

    void handleNewConnection()
    {
        while (m_server.hasPendingConnections())
        {
            QTcpSocket* sock = m_server.nextPendingConnection();
            if (!sock) continue;
            if (!sock->peerAddress().isLoopback() || m_activeSockets >= kMaxActiveSockets)
            {
                sock->disconnectFromHost();
                sock->deleteLater();
                continue;
            }
            ++m_activeSockets;
            auto reqBuf = std::make_shared<QByteArray>();
            auto handled = std::make_shared<bool>(false);
            auto* hdrTimer = new QTimer(sock);
            hdrTimer->setSingleShot(true);
            hdrTimer->setInterval(kHeaderTimeoutMs);

            connect(sock, &QTcpSocket::disconnected, this, [this, sock]() {
                --m_activeSockets;
                sock->deleteLater();
            });
            connect(hdrTimer, &QTimer::timeout, sock, [sock, handled]() {
                if (!*handled)
                {
                    *handled = true;
                    sendError(sock, 408, "Request Timeout");
                }
            });
            hdrTimer->start();

            connect(sock, &QTcpSocket::readyRead, this, [this, sock, reqBuf, handled, hdrTimer]() {
                if (*handled) return;
                reqBuf->append(sock->readAll());
                if (reqBuf->size() > kMaxHeaderBytes)
                {
                    *handled = true;
                    hdrTimer->stop();
                    sendError(sock, 431, "Request Header Fields Too Large");
                    return;
                }
                const int endIdx = reqBuf->indexOf("\r\n\r\n");
                if (endIdx < 0) return;

                *handled = true;
                hdrTimer->stop();
                processRequest(sock, reqBuf->left(endIdx));
            });
        }
    }

    void processRequest(QTcpSocket* sock, const QByteArray& rawHeaders)
    {
        const QList<QByteArray> lines = rawHeaders.split('\n');
        if (lines.isEmpty())
        {
            sendError(sock, 400, "Bad Request");
            return;
        }
        const QList<QByteArray> reqLine = lines.first().trimmed().split(' ');
        if (reqLine.size() < 2)
        {
            sendError(sock, 400, "Bad Request");
            return;
        }
        const QByteArray method = reqLine[0].toUpper();
        const QByteArray path = reqLine[1];
        if ((method != "GET" && method != "HEAD") || !path.startsWith("/stream/"))
        {
            sendError(sock, 403, "Forbidden");
            return;
        }
        const QByteArray token = path.mid(8);
        if (!constantTimeEq(token, m_activeToken) || !m_activeTargetUrl.isValid())
        {
            sendError(sock, 403, "Forbidden");
            return;
        }

        QByteArray rangeHdr;
        static const QRegularExpression rangeRe(QStringLiteral("^bytes=\\d*-\\d*$"));
        for (int i = 1; i < lines.size(); ++i)
        {
            const QByteArray line = lines[i].trimmed();
            const int colon = line.indexOf(':');
            if (colon > 0 && line.left(colon).trimmed().toLower() == "range")
            {
                const QByteArray cand = line.mid(colon + 1).trimmed();
                if (rangeRe.match(QString::fromLatin1(cand)).hasMatch())
                {
                    rangeHdr = cand;
                }
            }
        }

        forwardStream(QPointer<QTcpSocket>(sock), m_activeTargetUrl, method == "HEAD", rangeHdr, kMaxRedirects);
    }

    void forwardStream(QPointer<QTcpSocket> sock, const QUrl& url, bool isHead,
                       const QByteArray& rangeHdr, int redirectsLeft)
    {
        if (!sock || sock->state() != QAbstractSocket::ConnectedState)
        {
            return;
        }
        if (!isSafeHttpUrl(url.toString(QUrl::FullyEncoded)))
        {
            sendError(sock.data(), 502, "Bad Gateway");
            return;
        }
        UrlSafety::validateHostPublicAsync(
            url.host(), this,
            [this, sock, url, isHead, rangeHdr, redirectsLeft](bool ok, const QString&) {
                if (!sock || sock->state() != QAbstractSocket::ConnectedState)
                {
                    return;
                }
                if (!ok)
                {
                    sendError(sock.data(), 502, "Bad Gateway");
                    return;
                }
                QNetworkRequest req = makeNewsRequest(url);
                req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
                req.setTransferTimeout(kNetworkTimeoutMs);
                if (!rangeHdr.isEmpty())
                {
                    req.setRawHeader("Range", rangeHdr);
                }
                QNetworkReply* reply = isHead ? m_net.head(req) : m_net.get(req);
                m_activeReplies.append(reply);

                connect(sock.data(), &QTcpSocket::disconnected, reply, [reply]() {
                    reply->abort();
                });

                auto headersSent = std::make_shared<bool>(false);
                auto isRedirect = std::make_shared<bool>(false);
                auto bytesSent = std::make_shared<qint64>(0);

                auto sendUpstreamHeaders = [sock, reply, headersSent, isRedirect]() {
                    if (*headersSent || *isRedirect || !sock || sock->state() != QAbstractSocket::ConnectedState)
                    {
                        return;
                    }
                    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    if (status == 0)
                    {
                        return;
                    }
                    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
                    {
                        *isRedirect = true;
                        return;
                    }
                    *headersSent = true;
                    const char* reason = (status == 206) ? "Partial Content"
                                       : (status == 200) ? "OK"
                                                         : "Status";
                    QByteArray hdr = QByteArray("HTTP/1.1 ") + QByteArray::number(status) + " " + reason + "\r\n";
                    const QByteArray ctype = sanitizeHeaderVal(reply->rawHeader("Content-Type"));
                    if (!ctype.isEmpty())
                    {
                        hdr += "Content-Type: " + ctype + "\r\n";
                    }
                    const QByteArray clen = sanitizeHeaderVal(reply->rawHeader("Content-Length"));
                    if (!clen.isEmpty())
                    {
                        bool lenOk = false;
                        const qint64 n = clen.toLongLong(&lenOk);
                        if (lenOk && n >= 0 && n <= kMaxStreamBytes)
                        {
                            hdr += "Content-Length: " + QByteArray::number(n) + "\r\n";
                        }
                    }
                    if (status == 206)
                    {
                        const QByteArray cr = sanitizeHeaderVal(reply->rawHeader("Content-Range"));
                        if (!cr.isEmpty())
                        {
                            hdr += "Content-Range: " + cr + "\r\n";
                        }
                    }
                    hdr += "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n";
                    sock->write(hdr);
                };

                connect(reply, &QNetworkReply::metaDataChanged, this, sendUpstreamHeaders);
                connect(reply, &QNetworkReply::readyRead, this,
                        [sock, reply, sendUpstreamHeaders, isRedirect, bytesSent]() {
                            sendUpstreamHeaders();
                            if (*isRedirect || !sock || sock->state() != QAbstractSocket::ConnectedState)
                            {
                                return;
                            }
                            const QByteArray chunk = reply->readAll();
                            *bytesSent += chunk.size();
                            if (*bytesSent > kMaxStreamBytes)
                            {
                                reply->abort();
                                sock->disconnectFromHost();
                                return;
                            }
                            sock->write(chunk);
                        });
                connect(reply, &QNetworkReply::finished, this,
                        [this, sock, reply, url, isHead, rangeHdr, redirectsLeft, sendUpstreamHeaders,
                         headersSent, isRedirect, bytesSent]() {
                            m_activeReplies.removeAll(QPointer<QNetworkReply>(reply));
                            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                            const QVariant locVar = reply->header(QNetworkRequest::LocationHeader);
                            const bool isRedir = (status == 301 || status == 302 || status == 303 ||
                                                  status == 307 || status == 308) && locVar.isValid();
                            if (isRedir)
                            {
                                *isRedirect = true;
                                reply->deleteLater();
                                if (redirectsLeft <= 0 || !sock || sock->state() != QAbstractSocket::ConnectedState)
                                {
                                    sendError(sock.data(), 502, "Bad Gateway");
                                    return;
                                }
                                const QUrl next = url.resolved(locVar.toUrl());
                                forwardStream(sock, next, isHead, rangeHdr, redirectsLeft - 1);
                                return;
                            }
                            if (!*headersSent && sock && sock->state() == QAbstractSocket::ConnectedState)
                            {
                                if (status == 0)
                                {
                                    reply->deleteLater();
                                    sendError(sock.data(), 502, "Bad Gateway");
                                    return;
                                }
                                sendUpstreamHeaders();
                            }
                            if (!*isRedirect && sock && sock->state() == QAbstractSocket::ConnectedState && !isHead)
                            {
                                const QByteArray tail = reply->readAll();
                                *bytesSent += tail.size();
                                if (*bytesSent <= kMaxStreamBytes && !tail.isEmpty())
                                {
                                    sock->write(tail);
                                }
                            }
                            reply->deleteLater();
                            if (sock && sock->state() == QAbstractSocket::ConnectedState)
                            {
                                sock->disconnectFromHost();
                            }
                        });
            });
    }

    QNetworkAccessManager& m_net;
    QTcpServer m_server;
    QByteArray m_activeToken;
    QUrl m_activeTargetUrl;
    QList<QPointer<QNetworkReply>> m_activeReplies;
    int m_activeSockets = 0;
};

QVector<NewsCountry> builtInCountries()
{
    return {
        {QStringLiteral("NZ"), QStringLiteral("New Zealand"), QStringLiteral("NZ"), true},
        {QStringLiteral("AU"), QStringLiteral("Australia"), QStringLiteral("AU"), false},
        {QStringLiteral("CA"), QStringLiteral("Canada"), QStringLiteral("CA"), false},
        {QStringLiteral("UK"), QStringLiteral("United Kingdom"), QStringLiteral("UK"), false},
        {QStringLiteral("IE"), QStringLiteral("Ireland"), QStringLiteral("IE"), false},
        {QStringLiteral("INTL"), QStringLiteral("International"), QStringLiteral("World"), true},
    };
}

QString countryDisplayName(const QString& code)
{
    const QString upper = code.trimmed().toUpper();
    for (const NewsCountry& c : builtInCountries())
    {
        if (c.code == upper) return c.name;
    }
    return upper.isEmpty() ? QStringLiteral("International") : upper;
}

QString countryShortLabel(const QString& code)
{
    const QString upper = code.trimmed().toUpper();
    for (const NewsCountry& c : builtInCountries())
    {
        if (c.code == upper) return c.shortLabel;
    }
    return upper.isEmpty() ? QStringLiteral("World") : upper;
}

QStringList standardTopics()
{
    return {
        QStringLiteral("World"),
        QStringLiteral("Technology"),
        QStringLiteral("Business"),
        QStringLiteral("Science"),
        QStringLiteral("Sports"),
    };
}

QStringList standardSportsLeagues()
{
    return {
        QStringLiteral("Rugby"),
        QStringLiteral("Cricket"),
        QStringLiteral("Football"),
        QStringLiteral("F1"),
        QStringLiteral("Tennis"),
        QStringLiteral("NBA"),
        QStringLiteral("NHL"),
        QStringLiteral("AFL"),
        QStringLiteral("NRL"),
        QStringLiteral("GAA"),
    };
}

bool matchesSportsLeague(const NewsArticle& article, const QString& league)
{
    const QString key = league.trimmed().toLower();
    if (key.isEmpty())
    {
        return true;
    }
    const QString hay = (QStringLiteral(" ") + article.title + QStringLiteral(" ") +
                         article.summary + QStringLiteral(" ") +
                         article.categories.join(QLatin1Char(' ')) + QStringLiteral(" "))
                            .toLower();

    QStringList terms;
    if (key == QLatin1String("rugby"))
    {
        terms = {QStringLiteral("rugby union"), QStringLiteral("all blacks"), QStringLiteral("super rugby"),
            QStringLiteral("six nations"), QStringLiteral("wallabies"), QStringLiteral("springboks"),
            QStringLiteral("black ferns"), QStringLiteral(" rugby ")};
        if (hay.contains(QLatin1String("rugby league")) && !hay.contains(QLatin1String("rugby union")) &&
            !hay.contains(QLatin1String("all blacks")))
        {
            return false;
        }
    }
    else if (key == QLatin1String("cricket"))
    {
        terms = {QStringLiteral("cricket"), QStringLiteral("black caps"), QStringLiteral("blackcaps"),
            QStringLiteral("ashes"), QStringLiteral(" ipl "), QStringLiteral("test match"),
            QStringLiteral(" t20 "), QStringLiteral(" odi ")};
    }
    else if (key == QLatin1String("football"))
    {
        terms = {QStringLiteral("football"), QStringLiteral("premier league"), QStringLiteral("champions league"),
            QStringLiteral("fifa"), QStringLiteral("soccer"), QStringLiteral("fa cup"),
            QStringLiteral("world cup"), QStringLiteral("a-league")};
    }
    else if (key == QLatin1String("f1"))
    {
        terms = {QStringLiteral("formula 1"), QStringLiteral("formula one"), QStringLiteral(" f1 "),
            QStringLiteral("grand prix"), QStringLiteral("verstappen"), QStringLiteral("hamilton"),
            QStringLiteral("ferrari"), QStringLiteral("mclaren")};
    }
    else if (key == QLatin1String("tennis"))
    {
        terms = {QStringLiteral("tennis"), QStringLiteral("wimbledon"), QStringLiteral("australian open"),
            QStringLiteral("us open"), QStringLiteral("roland garros"), QStringLiteral(" atp "),
            QStringLiteral(" wta ")};
    }
    else if (key == QLatin1String("nba"))
    {
        terms = {QStringLiteral(" nba "), QStringLiteral("basketball"), QStringLiteral("nba playoffs")};
    }
    else if (key == QLatin1String("nhl"))
    {
        terms = {QStringLiteral(" nhl "), QStringLiteral("ice hockey"), QStringLiteral("hockey"),
            QStringLiteral("stanley cup"), QStringLiteral("maple leafs"), QStringLiteral("canadiens"),
            QStringLiteral("oilers")};
    }
    else if (key == QLatin1String("afl"))
    {
        terms = {QStringLiteral(" afl "), QStringLiteral("aussie rules"), QStringLiteral("australian rules")};
    }
    else if (key == QLatin1String("nrl"))
    {
        terms = {QStringLiteral(" nrl "), QStringLiteral("warriors"), QStringLiteral("state of origin"),
            QStringLiteral("rugby league")};
    }
    else if (key == QLatin1String("gaa"))
    {
        terms = {QStringLiteral(" gaa "), QStringLiteral("gaelic"), QStringLiteral("hurling"),
            QStringLiteral("all-ireland")};
    }
    else
    {
        terms = {key};
    }

    for (const QString& term : terms)
    {
        if (hay.contains(term))
        {
            return true;
        }
    }
    return false;
}

QVector<NewsNotificationItem> collectNewNotifications(const QVector<NewsArticle>& articles,
    QSet<QString>& notifiedIds, const QSet<QString>& notifyChannelIds,
    bool seedOnly, int maxPerBatch)
{
    QVector<NewsArticle> sorted = articles;
    std::sort(sorted.begin(), sorted.end(), [](const NewsArticle& a, const NewsArticle& b) {
        return a.timestamp > b.timestamp;
    });

    QVector<NewsNotificationItem> out;
    for (const NewsArticle& a : sorted)
    {
        if (a.id.isEmpty() || !notifyChannelIds.contains(a.channelId))
        {
            continue;
        }
        if (notifiedIds.contains(a.id))
        {
            continue;
        }
        notifiedIds.insert(a.id);
        if (!seedOnly && out.size() < maxPerBatch)
        {
            out.append({a.id, a.channelName, a.title, a.summary, a.link});
        }
    }

    if (notifiedIds.size() > 1000)
    {
        // Keep the set bounded so state.json never grows unboundedly.
        QStringList keep = notifiedIds.values();
        while (keep.size() > 800)
        {
            keep.removeFirst();
        }
        notifiedIds = QSet<QString>(keep.begin(), keep.end());
    }
    return out;
}

bool sendDesktopNotification(const QString& title, const QString& body)
{
    QDBusInterface iface(QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"));
    if (!iface.isValid())
    {
        return false;
    }
    QString cleanTitle = title;
    cleanTitle.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    iface.asyncCall(QStringLiteral("Notify"), QStringLiteral("News"), static_cast<uint>(0),
        QStringLiteral("mavernix-news"), cleanTitle, body.toHtmlEscaped(), QStringList(), QVariantMap(), 8000);
    return true;
}

QVector<NewsChannel> builtInChannels()
{
    return {
        // New Zealand (NZ)
        {QStringLiteral("nz-stuff"), QStringLiteral("Stuff NZ"),
            QStringLiteral("https://www.stuff.co.nz/rss"),
            QStringLiteral("https://www.stuff.co.nz"),
            QStringLiteral("NZ"), QStringLiteral("Top Stories"), QColor(0x00, 0x57, 0xb8), true, false, false, true},
        {QStringLiteral("nz-rnz-national"), QStringLiteral("RNZ National"),
            QStringLiteral("https://www.rnz.co.nz/rss/national.xml"),
            QStringLiteral("https://www.rnz.co.nz/news/national"),
            QStringLiteral("NZ"), QStringLiteral("Top Stories"), QColor(0xdc, 0x26, 0x26), true, false, false, true},
        {QStringLiteral("nz-rnz-sport"), QStringLiteral("RNZ Sport"),
            QStringLiteral("https://www.rnz.co.nz/rss/sport.xml"),
            QStringLiteral("https://www.rnz.co.nz/news/sport"),
            QStringLiteral("NZ"), QStringLiteral("Sports"), QColor(0xb9, 0x1c, 0x1c), true, true, false, true},
        {QStringLiteral("nz-rnz-checkpoint"), QStringLiteral("RNZ Checkpoint"),
            QStringLiteral("https://www.rnz.co.nz/podcasts/checkpoint.rss"),
            QStringLiteral("https://www.rnz.co.nz/national/programmes/checkpoint"),
            QStringLiteral("NZ"), QStringLiteral("Audio"), QColor(0xef, 0x44, 0x44), true, false, true, true},

        // Australia (AU)
        {QStringLiteral("au-abc-top"), QStringLiteral("ABC News Australia"),
            QStringLiteral("https://www.abc.net.au/news/feed/2942460/rss.xml"),
            QStringLiteral("https://www.abc.net.au/news"),
            QStringLiteral("AU"), QStringLiteral("Top Stories"), QColor(0x00, 0x00, 0x00), true, false, false, true},
        {QStringLiteral("au-abc-justin"), QStringLiteral("ABC News Just In"),
            QStringLiteral("https://www.abc.net.au/news/feed/51120/rss.xml"),
            QStringLiteral("https://www.abc.net.au/news/justin"),
            QStringLiteral("AU"), QStringLiteral("Top Stories"), QColor(0x1f, 0x29, 0x37), true, false, false, true},
        {QStringLiteral("au-guardian"), QStringLiteral("The Guardian Australia"),
            QStringLiteral("https://www.theguardian.com/au/rss"),
            QStringLiteral("https://www.theguardian.com/au"),
            QStringLiteral("AU"), QStringLiteral("Top Stories"), QColor(0x05, 0x29, 0x62), true, false, false, true},

        // Canada (CA)
        {QStringLiteral("ca-cbc-top"), QStringLiteral("CBC Top Stories"),
            QStringLiteral("https://www.cbc.ca/webfeed/rss/rss-topstories"),
            QStringLiteral("https://www.cbc.ca/news"),
            QStringLiteral("CA"), QStringLiteral("Top Stories"), QColor(0xe1, 0x1d, 0x48), true, false, false, true},
        {QStringLiteral("ca-cbc-canada"), QStringLiteral("CBC Canada"),
            QStringLiteral("https://www.cbc.ca/webfeed/rss/rss-canada"),
            QStringLiteral("https://www.cbc.ca/news/canada"),
            QStringLiteral("CA"), QStringLiteral("Top Stories"), QColor(0xbe, 0x12, 0x3c), true, false, false, true},
        {QStringLiteral("ca-cbc-tech"), QStringLiteral("CBC Technology"),
            QStringLiteral("https://www.cbc.ca/webfeed/rss/rss-technology"),
            QStringLiteral("https://www.cbc.ca/news/science"),
            QStringLiteral("CA"), QStringLiteral("Technology"), QColor(0xf4, 0x3f, 0x5e), true, false, false, true},
        {QStringLiteral("ca-cbc-sports"), QStringLiteral("CBC Sports"),
            QStringLiteral("https://www.cbc.ca/webfeed/rss/rss-sports"),
            QStringLiteral("https://www.cbc.ca/sports"),
            QStringLiteral("CA"), QStringLiteral("Sports"), QColor(0x9f, 0x12, 0x39), true, true, false, true},
        {QStringLiteral("ca-globalnews"), QStringLiteral("Global News Canada"),
            QStringLiteral("https://globalnews.ca/feed/"),
            QStringLiteral("https://globalnews.ca"),
            QStringLiteral("CA"), QStringLiteral("Top Stories"), QColor(0x02, 0x84, 0xc7), true, false, false, true},

        // United Kingdom (UK)
        {QStringLiteral("uk-bbc"), QStringLiteral("BBC News UK"),
            QStringLiteral("https://feeds.bbci.co.uk/news/uk/rss.xml"),
            QStringLiteral("https://www.bbc.co.uk/news/uk"),
            QStringLiteral("UK"), QStringLiteral("Top Stories"), QColor(0xbb, 0x19, 0x19), true, false, false, true},
        {QStringLiteral("uk-guardian"), QStringLiteral("The Guardian UK"),
            QStringLiteral("https://www.theguardian.com/uk-news/rss"),
            QStringLiteral("https://www.theguardian.com/uk-news"),
            QStringLiteral("UK"), QStringLiteral("Top Stories"), QColor(0x05, 0x29, 0x62), true, false, false, true},
        {QStringLiteral("uk-sky"), QStringLiteral("Sky News UK"),
            QStringLiteral("https://feeds.skynews.com/feeds/rss/uk.xml"),
            QStringLiteral("https://news.sky.com/uk"),
            QStringLiteral("UK"), QStringLiteral("Top Stories"), QColor(0x00, 0x44, 0xaa), true, false, false, true},
        {QStringLiteral("uk-bbc-sport"), QStringLiteral("BBC Sport"),
            QStringLiteral("https://feeds.bbci.co.uk/sport/rss.xml"),
            QStringLiteral("https://www.bbc.co.uk/sport"),
            QStringLiteral("UK"), QStringLiteral("Sports"), QColor(0xca, 0x8a, 0x04), true, true, false, true},
        {QStringLiteral("uk-bbc-global-audio"), QStringLiteral("BBC Global News"),
            QStringLiteral("https://podcasts.files.bbci.co.uk/p02nq0gn.rss"),
            QStringLiteral("https://www.bbc.co.uk/programmes/p02nq0gn"),
            QStringLiteral("UK"), QStringLiteral("Audio"), QColor(0xbb, 0x19, 0x19), true, false, true, true},

        // Ireland (IE)
        {QStringLiteral("ie-journal"), QStringLiteral("TheJournal.ie"),
            QStringLiteral("https://www.thejournal.ie/feed/"),
            QStringLiteral("https://www.thejournal.ie"),
            QStringLiteral("IE"), QStringLiteral("Top Stories"), QColor(0x16, 0xa3, 0x4a), true, false, false, true},
        {QStringLiteral("ie-irishtimes"), QStringLiteral("The Irish Times"),
            QStringLiteral("https://www.irishtimes.com/cmlink/news-1.1319192"),
            QStringLiteral("https://www.irishtimes.com"),
            QStringLiteral("IE"), QStringLiteral("Top Stories"), QColor(0x0f, 0x76, 0x6e), true, false, false, true},

        // International (INTL)
        {QStringLiteral("intl-bbc-world"), QStringLiteral("BBC World"),
            QStringLiteral("https://feeds.bbci.co.uk/news/world/rss.xml"),
            QStringLiteral("https://www.bbc.com/news/world"),
            QStringLiteral("INTL"), QStringLiteral("World"), QColor(0xbb, 0x19, 0x19), true, false, false, true},
        {QStringLiteral("intl-guardian-world"), QStringLiteral("The Guardian World"),
            QStringLiteral("https://www.theguardian.com/world/rss"),
            QStringLiteral("https://www.theguardian.com/world"),
            QStringLiteral("INTL"), QStringLiteral("World"), QColor(0x05, 0x29, 0x62), true, false, false, true},
        {QStringLiteral("intl-guardian-business"), QStringLiteral("The Guardian Business"),
            QStringLiteral("https://www.theguardian.com/business/rss"),
            QStringLiteral("https://www.theguardian.com/business"),
            QStringLiteral("INTL"), QStringLiteral("Business"), QColor(0x03, 0x69, 0xa1), true, false, false, true},
        {QStringLiteral("intl-guardian-science"), QStringLiteral("The Guardian Science"),
            QStringLiteral("https://www.theguardian.com/science/rss"),
            QStringLiteral("https://www.theguardian.com/science"),
            QStringLiteral("INTL"), QStringLiteral("Science"), QColor(0x7c, 0x3a, 0xed), true, false, false, true},
        {QStringLiteral("intl-guardian-sport"), QStringLiteral("The Guardian Sport"),
            QStringLiteral("https://www.theguardian.com/sport/rss"),
            QStringLiteral("https://www.theguardian.com/sport"),
            QStringLiteral("INTL"), QStringLiteral("Sports"), QColor(0x15, 0x80, 0x3d), true, true, false, true},
        {QStringLiteral("intl-bbc-tech"), QStringLiteral("BBC Technology"),
            QStringLiteral("https://feeds.bbci.co.uk/news/technology/rss.xml"),
            QStringLiteral("https://www.bbc.com/news/technology"),
            QStringLiteral("INTL"), QStringLiteral("Technology"), QColor(0x99, 0x1b, 0x1b), true, false, false, true},
        {QStringLiteral("intl-ars"), QStringLiteral("Ars Technica"),
            QStringLiteral("https://feeds.arstechnica.com/arstechnica/index"),
            QStringLiteral("https://arstechnica.com"),
            QStringLiteral("INTL"), QStringLiteral("Technology"), QColor(0xea, 0x58, 0x0c), true, false, false, true},
        {QStringLiteral("intl-verge"), QStringLiteral("The Verge"),
            QStringLiteral("https://www.theverge.com/rss/index.xml"),
            QStringLiteral("https://www.theverge.com"),
            QStringLiteral("INTL"), QStringLiteral("Technology"), QColor(0x93, 0x33, 0xea), true, false, false, true},
        {QStringLiteral("intl-npr"), QStringLiteral("NPR News"),
            QStringLiteral("https://feeds.npr.org/1001/rss.xml"),
            QStringLiteral("https://www.npr.org"),
            QStringLiteral("INTL"), QStringLiteral("World"), QColor(0x25, 0x63, 0xeb), true, false, false, true},
        {QStringLiteral("intl-npr-audio"), QStringLiteral("NPR News Now"),
            QStringLiteral("https://feeds.npr.org/500005/podcast.xml"),
            QStringLiteral("https://www.npr.org/podcasts/500005/npr-news-now"),
            QStringLiteral("INTL"), QStringLiteral("Audio"), QColor(0x1d, 0x4e, 0xd8), true, false, true, true},
    };
}

NewsState defaultState()
{
    NewsState s;
    for (const NewsCountry& c : builtInCountries())
    {
        if (c.defaultEnabled)
        {
            s.enabledCountries.insert(c.code);
        }
    }
    return s;
}

bool isSafeHttpUrl(const QString& raw)
{
    return UrlSafety::isSafePublicHttpUrl(raw);
}

QString stripHtml(const QString& raw)
{
    QString text = raw;
    removeHtmlBlocks(text, {QStringLiteral("script"), QStringLiteral("style")});
    static const QRegularExpression tagRe(QStringLiteral("<[^>]*>"));
    // Decode entities before stripping tags (twice) so encoded/double-encoded markup cannot survive.
    for (int pass = 0; pass < 2; ++pass)
    {
        text = decodeHtmlEntities(text);
        text.remove(tagRe);
    }
    text.remove(QLatin1Char('<'));
    text.remove(QLatin1Char('>'));
    static const QRegularExpression wsRe(QStringLiteral("\\s+"));
    text.replace(wsRe, QStringLiteral(" "));
    return text.trimmed();
}

QString formatAge(qint64 timestampSecs, qint64 nowSecs)
{
    if (timestampSecs <= 0)
    {
        return {};
    }
    const qint64 diff = nowSecs - timestampSecs;
    if (diff < 60) return QStringLiteral("Just now");
    if (diff < 3600) return QStringLiteral("%1m ago").arg(diff / 60);
    if (diff < 86400) return QStringLiteral("%1h ago").arg(diff / 3600);
    if (diff < 7 * 86400) return QStringLiteral("%1d ago").arg(diff / 86400);
    return QDateTime::fromSecsSinceEpoch(timestampSecs).toString(QStringLiteral("MMM d"));
}

QString normalizeArticleLink(const QString& raw)
{
    const QUrl u(raw.trimmed());
    if (!u.isValid() || u.host().isEmpty())
    {
        return raw.trimmed().toLower();
    }
    QUrl clean = u;
    clean.setFragment(QString());
    // Strip common tracking params for deduplication.
    const QString q = clean.query();
    if (!q.isEmpty())
    {
        QStringList kept;
        for (const QString& part : q.split(QLatin1Char('&'), Qt::SkipEmptyParts))
        {
            const QString key = part.section(QLatin1Char('='), 0, 0).toLower();
            if (!key.startsWith(QLatin1String("utm_")) && key != QLatin1String("fbclid") &&
                key != QLatin1String("gclid") && key != QLatin1String("ocid") &&
                key != QLatin1String("ref"))
            {
                kept.append(part);
            }
        }
        clean.setQuery(kept.join(QLatin1Char('&')));
    }
    QString s = clean.toString(QUrl::RemoveUserInfo).toLower();
    if (s.endsWith(QLatin1Char('/')))
    {
        s.chop(1);
    }
    return s;
}

QString stableArticleId(const QString& channelId, const QString& link, const QString& title)
{
    const QString basis = !link.trimmed().isEmpty()
                              ? normalizeArticleLink(link)
                              : (channelId + QLatin1Char('|') + title.trimmed().toLower());
    const QByteArray hash = QCryptographicHash::hash(basis.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QString::fromLatin1(hash.left(20));
}

QVector<NewsArticle> parseFeedXml(const QByteArray& xml, const NewsChannel& channel, int maxItems)
{
    QVector<NewsArticle> out;
    if (xml.trimmed().isEmpty() || maxItems <= 0)
    {
        return out;
    }

    QXmlStreamReader r(xml);
    bool inItem = false;
    bool isAtom = false;
    bool inAuthor = false;
    bool inChannelImage = false;
    int itemIndex = 0;

    NewsArticle cur;
    QString channelImageUrl;
    QString bestImgUrl;
    int bestImgScore = -1;
    QString rawDesc;
    QString rawContent;
    QString currentText;

    auto resetItem = [&]() {
        cur = NewsArticle();
        cur.channelId = channel.id;
        cur.channelName = channel.name;
        cur.countryCode = channel.countryCode;
        cur.topic = channel.topic;
        cur.brandColor = channel.brandColor.isValid() ? channel.brandColor : QColor(0xfa, 0x2d, 0x48);
        cur.isTopStory = (channel.topic == QLatin1String("Top Stories") && itemIndex < 4);
        bestImgUrl.clear();
        bestImgScore = -1;
        rawDesc.clear();
        rawContent.clear();
        inAuthor = false;
    };

    while (!r.atEnd() && out.size() < maxItems)
    {
        const QXmlStreamReader::TokenType tok = r.readNext();
        if (tok == QXmlStreamReader::StartElement)
        {
            const QString name = r.name().toString().toLower();
            const QString qname = r.qualifiedName().toString().toLower();

            if (name == QLatin1String("feed"))
            {
                isAtom = true;
            }
            else if (name == QLatin1String("item") || (isAtom && name == QLatin1String("entry")) ||
                     name == QLatin1String("entry"))
            {
                inItem = true;
                resetItem();
                continue;
            }

            if (!inItem)
            {
                const QXmlStreamAttributes chAttrs = r.attributes();
                if (qname == QLatin1String("itunes:image"))
                {
                    const QString href = decodeHtmlEntities(chAttrs.value(QLatin1String("href")).toString()).trimmed();
                    if (channelImageUrl.isEmpty() && isSafeHttpUrl(href))
                    {
                        channelImageUrl = href;
                    }
                }
                else if (name == QLatin1String("image"))
                {
                    inChannelImage = true;
                }
                currentText.clear();
                continue;
            }

            currentText.clear();
            const QXmlStreamAttributes attrs = r.attributes();

            if (qname == QLatin1String("itunes:image"))
            {
                const QString href = attrs.value(QLatin1String("href")).toString().trimmed();
                considerImageCandidate(href, 1200, bestImgUrl, bestImgScore);
            }
            else if (name == QLatin1String("author"))
            {
                inAuthor = true;
            }
            else if (name == QLatin1String("link"))
            {
                const QString href = attrs.value(QLatin1String("href")).toString().trimmed();
                if (!href.isEmpty())
                {
                    const QString rel = attrs.value(QLatin1String("rel")).toString().toLower();
                    const QString type = attrs.value(QLatin1String("type")).toString().toLower();
                    if (rel == QLatin1String("enclosure"))
                    {
                        if (type.startsWith(QLatin1String("audio/")) && cur.audioUrl.isEmpty() && isSafeHttpUrl(href))
                        {
                            cur.audioUrl = href;
                        }
                        else if (type.startsWith(QLatin1String("image/")))
                        {
                            considerImageCandidate(href, attrs.value(QLatin1String("width")).toInt(),
                                bestImgUrl, bestImgScore);
                        }
                    }
                    else if (cur.link.isEmpty() || rel == QLatin1String("alternate"))
                    {
                        if (isSafeHttpUrl(href))
                        {
                            cur.link = href;
                        }
                    }
                }
            }
            else if (name == QLatin1String("enclosure"))
            {
                const QString encUrl = attrs.value(QLatin1String("url")).toString().trimmed();
                const QString encType = attrs.value(QLatin1String("type")).toString().toLower();
                if (encType.startsWith(QLatin1String("audio/")) ||
                    encUrl.endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive) ||
                    encUrl.endsWith(QLatin1String(".m4a"), Qt::CaseInsensitive))
                {
                    if (cur.audioUrl.isEmpty() && isSafeHttpUrl(encUrl))
                    {
                        cur.audioUrl = encUrl;
                    }
                }
                else if (encType.startsWith(QLatin1String("image/")) ||
                         encUrl.endsWith(QLatin1String(".jpg"), Qt::CaseInsensitive) ||
                         encUrl.endsWith(QLatin1String(".jpeg"), Qt::CaseInsensitive) ||
                         encUrl.endsWith(QLatin1String(".png"), Qt::CaseInsensitive) ||
                         encUrl.endsWith(QLatin1String(".webp"), Qt::CaseInsensitive))
                {
                    considerImageCandidate(encUrl, attrs.value(QLatin1String("width")).toInt(),
                        bestImgUrl, bestImgScore);
                }
            }
            else if (qname == QLatin1String("media:content") || qname == QLatin1String("media:thumbnail") ||
                     name == QLatin1String("thumbnail"))
            {
                const QString mUrl = attrs.value(QLatin1String("url")).toString().trimmed();
                const QString mType = attrs.value(QLatin1String("type")).toString().toLower();
                const QString medium = attrs.value(QLatin1String("medium")).toString().toLower();
                if (!mUrl.isEmpty() && (medium.isEmpty() || medium == QLatin1String("image")) &&
                    !mType.startsWith(QLatin1String("video/")) && !mType.startsWith(QLatin1String("audio/")))
                {
                    const int w = attrs.value(QLatin1String("width")).toInt();
                    considerImageCandidate(mUrl, w, bestImgUrl, bestImgScore);
                }
            }
            else if (name == QLatin1String("category"))
            {
                const QString term = attrs.value(QLatin1String("term")).toString().trimmed();
                if (!term.isEmpty() && !cur.categories.contains(term, Qt::CaseInsensitive))
                {
                    cur.categories.append(term);
                }
            }
        }
        else if (tok == QXmlStreamReader::Characters)
        {
            if (inItem || inChannelImage)
            {
                currentText += r.text().toString();
            }
        }
        else if (tok == QXmlStreamReader::EndElement)
        {
            const QString name = r.name().toString().toLower();
            const QString qname = r.qualifiedName().toString().toLower();

            if (!inItem)
            {
                if (inChannelImage && name == QLatin1String("url"))
                {
                    const QString imgUrl = decodeHtmlEntities(currentText.trimmed());
                    if (channelImageUrl.isEmpty() && isSafeHttpUrl(imgUrl))
                    {
                        channelImageUrl = imgUrl;
                    }
                }
                else if (name == QLatin1String("image"))
                {
                    inChannelImage = false;
                }
                currentText.clear();
                continue;
            }

            if (name == QLatin1String("item") || name == QLatin1String("entry"))
            {
                inItem = false;
                if (bestImgUrl.isEmpty())
                {
                    bestImgUrl = extractFirstImgFromHtml(rawContent);
                }
                if (bestImgUrl.isEmpty())
                {
                    bestImgUrl = extractFirstImgFromHtml(rawDesc);
                }
                if (bestImgUrl.isEmpty() && !channelImageUrl.isEmpty())
                {
                    bestImgUrl = channelImageUrl;
                }
                cur.imageUrl = bestImgUrl;
                cur.summary = stripHtml(!rawDesc.isEmpty() ? rawDesc : rawContent);
                if (cur.summary.length() > 360)
                {
                    cur.summary = cur.summary.left(357).trimmed() + QStringLiteral("\u2026");
                }
                cur.contentHtml = rawContent;
                if (!cur.title.isEmpty())
                {
                    cur.id = stableArticleId(cur.channelId, cur.link, cur.title);
                    out.append(cur);
                    ++itemIndex;
                }
                continue;
            }

            const QString val = currentText.trimmed();
            if (name == QLatin1String("title") && cur.title.isEmpty())
            {
                cur.title = stripHtml(val);
            }
            else if (name == QLatin1String("link") && cur.link.isEmpty() && isSafeHttpUrl(val))
            {
                cur.link = val;
            }
            else if (name == QLatin1String("description") || name == QLatin1String("summary"))
            {
                if (rawDesc.isEmpty())
                {
                    rawDesc = currentText;
                }
            }
            else if (qname == QLatin1String("content:encoded") || name == QLatin1String("content"))
            {
                if (currentText.length() > rawContent.length())
                {
                    rawContent = currentText;
                }
            }
            else if (qname == QLatin1String("dc:creator") || (inAuthor && name == QLatin1String("name")) ||
                     (name == QLatin1String("author") && !val.isEmpty() && cur.author.isEmpty()))
            {
                if (cur.author.isEmpty())
                {
                    cur.author = stripHtml(val);
                }
                if (name == QLatin1String("author"))
                {
                    inAuthor = false;
                }
            }
            else if (name == QLatin1String("author"))
            {
                inAuthor = false;
            }
            else if (name == QLatin1String("pubdate") || name == QLatin1String("published") ||
                     name == QLatin1String("updated") || qname == QLatin1String("dc:date"))
            {
                const qint64 ts = parseFeedDate(val);
                if (ts > 0 && cur.timestamp == 0)
                {
                    cur.timestamp = ts;
                }
            }
            else if (qname == QLatin1String("itunes:duration") && cur.duration.isEmpty())
            {
                cur.duration = val;
            }
            else if (name == QLatin1String("category") && !val.isEmpty())
            {
                const QString cat = stripHtml(val);
                if (!cat.isEmpty() && !cur.categories.contains(cat, Qt::CaseInsensitive))
                {
                    cur.categories.append(cat);
                }
            }
            currentText.clear();
        }
    }

    return out;
}

QString extractOgImageUrl(const QByteArray& html, const QUrl& baseUrl)
{
    const QString text = QString::fromUtf8(html);
    static const QRegularExpression metaRe(QStringLiteral("<meta\\b([^>]+)>"),
        QRegularExpression::CaseInsensitiveOption);

    QString fallbackTwitter;
    QRegularExpressionMatchIterator it = metaRe.globalMatch(text);
    while (it.hasNext())
    {
        const QString attrs = it.next().captured(1);
        const QString prop = extractAttrValue(attrs, QStringLiteral("property")).toLower();
        const QString name = extractAttrValue(attrs, QStringLiteral("name")).toLower();
        const QString content = extractAttrValue(attrs, QStringLiteral("content"));
        if (content.isEmpty())
        {
            continue;
        }
        if (prop == QLatin1String("og:image") || prop == QLatin1String("og:image:secure_url") ||
            name == QLatin1String("og:image"))
        {
            const QString resolved = resolveAgainstBase(content, baseUrl);
            if (!resolved.isEmpty())
            {
                return resolved;
            }
        }
        else if (fallbackTwitter.isEmpty() &&
                 (name == QLatin1String("twitter:image") || name == QLatin1String("twitter:image:src")))
        {
            fallbackTwitter = resolveAgainstBase(content, baseUrl);
        }
    }
    return fallbackTwitter;
}

NewsReaderContent extractReaderArticle(const QByteArray& html, const QUrl& baseUrl,
    const QString& articleId, const QString& fallbackTitle,
    const QString& fallbackSummary, const QString& fallbackImage)
{
    NewsReaderContent res;
    res.articleId = articleId;
    res.sourceUrl = isSafeHttpUrl(baseUrl.toString()) ? baseUrl.toString() : QString();
    res.title = fallbackTitle;
    res.standfirst = fallbackSummary;
    res.heroImageUrl = isSafeHttpUrl(fallbackImage) ? fallbackImage : QString();
    res.cachedAt = QDateTime::currentSecsSinceEpoch();

    QString doc = QString::fromUtf8(html);
    const QString lowerRaw = doc.toLower();

    // Extract metadata before stripping tags.
    static const QRegularExpression metaRe(QStringLiteral("<meta\\b([^>]+)>"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator mit = metaRe.globalMatch(doc);
    while (mit.hasNext())
    {
        const QString attrs = mit.next().captured(1);
        const QString prop = extractAttrValue(attrs, QStringLiteral("property")).toLower();
        const QString name = extractAttrValue(attrs, QStringLiteral("name")).toLower();
        const QString content = extractAttrValue(attrs, QStringLiteral("content")).trimmed();
        if (content.isEmpty())
        {
            continue;
        }
        if (prop == QLatin1String("og:title") && res.title.isEmpty())
        {
            res.title = stripHtml(content);
        }
        else if ((prop == QLatin1String("og:description") || name == QLatin1String("description")) &&
                 res.standfirst.isEmpty())
        {
            res.standfirst = stripHtml(content);
        }
        else if (res.heroImageUrl.isEmpty() &&
                 (prop == QLatin1String("og:image") || prop == QLatin1String("og:image:secure_url") ||
                     name == QLatin1String("twitter:image")))
        {
            res.heroImageUrl = resolveAgainstBase(content, baseUrl);
        }
        else if (res.author.isEmpty() &&
                 (name == QLatin1String("author") || prop == QLatin1String("article:author")))
        {
            if (!content.startsWith(QLatin1String("http"), Qt::CaseInsensitive))
            {
                res.author = stripHtml(content);
            }
        }
    }

    if (res.title.isEmpty())
    {
        static const QRegularExpression h1Re(QStringLiteral("<h1\\b[^>]*>([\\s\\S]*?)</h1>"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch h1 = h1Re.match(doc);
        if (h1.hasMatch())
        {
            res.title = stripHtml(h1.captured(1));
        }
    }
    if (res.title.isEmpty())
    {
        static const QRegularExpression titleRe(QStringLiteral("<title\\b[^>]*>([\\s\\S]*?)</title>"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch tm = titleRe.match(doc);
        if (tm.hasMatch())
        {
            res.title = stripHtml(tm.captured(1));
        }
    }

    // Remove comments and non-article chrome blocks.
    static const QRegularExpression commentRe(QStringLiteral("<!--[\\s\\S]*?-->"));
    doc.remove(commentRe);
    removeHtmlBlocks(doc, {
        QStringLiteral("script"),
        QStringLiteral("style"),
        QStringLiteral("noscript"),
        QStringLiteral("svg"),
        QStringLiteral("iframe"),
        QStringLiteral("nav"),
        QStringLiteral("header"),
        QStringLiteral("footer"),
        QStringLiteral("aside"),
        QStringLiteral("form"),
        QStringLiteral("button"),
    });

    // Prefer <article>...</article>, then <main>...</main>, else <body>...</body>.
    QString scope = doc;
    static const QRegularExpression articleRe(QStringLiteral("<article\\b[^>]*>([\\s\\S]*?)</article>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression mainRe(QStringLiteral("<main\\b[^>]*>([\\s\\S]*?)</main>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bodyRe(QStringLiteral("<body\\b[^>]*>([\\s\\S]*?)</body>"),
        QRegularExpression::CaseInsensitiveOption);

    QString bestArticle;
    QRegularExpressionMatchIterator ait = articleRe.globalMatch(doc);
    while (ait.hasNext())
    {
        const QString candidate = ait.next().captured(1);
        if (stripHtml(candidate).length() > stripHtml(bestArticle).length())
        {
            bestArticle = candidate;
        }
    }
    if (stripHtml(bestArticle).length() >= 180)
    {
        scope = bestArticle;
    }
    else
    {
        const QRegularExpressionMatch mm = mainRe.match(doc);
        if (mm.hasMatch() && stripHtml(mm.captured(1)).length() >= 180)
        {
            scope = mm.captured(1);
        }
        else
        {
            const QRegularExpressionMatch bm = bodyRe.match(doc);
            if (bm.hasMatch())
            {
                scope = bm.captured(1);
            }
        }
    }

    // Extract clean semantic blocks in document order using a linear-time scanner (no ReDoS).
    QString bodyHtml;
    int plainCharCount = 0;
    QSet<QString> seenImages;
    if (!res.heroImageUrl.isEmpty())
    {
        seenImages.insert(res.heroImageUrl);
    }

    auto isBlockTag = [](const QString& t) {
        return t == QLatin1String("p") || t == QLatin1String("h2") || t == QLatin1String("h3") ||
               t == QLatin1String("h4") || t == QLatin1String("blockquote") || t == QLatin1String("li");
    };

    const qsizetype scopeLen = scope.size();
    qsizetype scanPos = 0;
    while (scanPos < scopeLen)
    {
        const qsizetype lt = scope.indexOf(QLatin1Char('<'), scanPos);
        if (lt < 0)
        {
            break;
        }
        const qsizetype gt = scope.indexOf(QLatin1Char('>'), lt + 1);
        if (gt < 0)
        {
            break;
        }
        scanPos = gt + 1;

        qsizetype nameStart = lt + 1;
        if (nameStart >= gt || scope[nameStart] == QLatin1Char('/') || scope[nameStart] == QLatin1Char('!'))
        {
            continue;
        }
        qsizetype nameEnd = nameStart;
        while (nameEnd < gt && (scope[nameEnd].isLetterOrNumber() || scope[nameEnd] == QLatin1Char('-')))
        {
            ++nameEnd;
        }
        const QString tag = scope.mid(nameStart, nameEnd - nameStart).toLower();
        const QString attrs = scope.mid(nameEnd, gt - nameEnd);

        if (tag == QLatin1String("img"))
        {
            const QString src = resolveAgainstBase(extractAttrValue(attrs, QStringLiteral("src")), baseUrl);
            if (!src.isEmpty() && !seenImages.contains(src))
            {
                const QString lowerSrc = src.toLower();
                if (!lowerSrc.endsWith(QLatin1String(".svg")) && !lowerSrc.contains(QLatin1String("avatar")) &&
                    !lowerSrc.contains(QLatin1String("icon")) && !lowerSrc.contains(QLatin1String("logo")))
                {
                    seenImages.insert(src);
                    if (res.heroImageUrl.isEmpty())
                    {
                        res.heroImageUrl = src;
                    }
                }
            }
            continue;
        }

        if (!isBlockTag(tag))
        {
            continue;
        }

        const QString closePat = QStringLiteral("</") + tag;
        qsizetype closeStart = -1;
        qsizetype search = gt + 1;
        while (search < scopeLen)
        {
            const qsizetype cand = scope.indexOf(closePat, search, Qt::CaseInsensitive);
            if (cand < 0)
            {
                break;
            }
            const qsizetype after = cand + closePat.size();
            if (after >= scopeLen || scope[after] == QLatin1Char('>') || scope[after].isSpace())
            {
                closeStart = cand;
                break;
            }
            search = after;
        }
        if (closeStart < 0)
        {
            // Unclosed tag: skip without quadratic backtracking.
            continue;
        }
        const qsizetype closeGt = scope.indexOf(QLatin1Char('>'), closeStart + closePat.size());
        scanPos = (closeGt >= 0) ? (closeGt + 1) : scopeLen;

        const QString innerRaw = scope.mid(gt + 1, closeStart - (gt + 1));
        const QString plain = stripHtml(innerRaw);
        if (plain.isEmpty() || isBoilerplateParagraph(plain))
        {
            continue;
        }
        const QString cleanInner = sanitizeInlineHtml(innerRaw, baseUrl);
        if (tag == QLatin1String("p"))
        {
            bodyHtml += QStringLiteral("<p>%1</p>\n").arg(cleanInner);
            plainCharCount += plain.length();
        }
        else if (tag == QLatin1String("h2") || tag == QLatin1String("h3") || tag == QLatin1String("h4"))
        {
            bodyHtml += QStringLiteral("<%1>%2</%1>\n").arg(tag, escapeHtmlText(plain));
            plainCharCount += plain.length();
        }
        else if (tag == QLatin1String("blockquote"))
        {
            bodyHtml += QStringLiteral("<blockquote>%1</blockquote>\n").arg(cleanInner);
            plainCharCount += plain.length();
        }
        else if (tag == QLatin1String("li") && plain.length() >= 12)
        {
            bodyHtml += QStringLiteral("<p>&bull; %1</p>\n").arg(cleanInner);
            plainCharCount += plain.length();
        }
    }

    const bool gatedSignal =
        lowerRaw.contains(QLatin1String("enable javascript")) ||
        lowerRaw.contains(QLatin1String("please enable js")) ||
        lowerRaw.contains(QLatin1String("subscribe to continue reading")) ||
        lowerRaw.contains(QLatin1String("just a moment...")) ||
        lowerRaw.contains(QLatin1String("verify you are human"));

    if (plainCharCount < 220 || (gatedSignal && plainCharCount < 450))
    {
        res.likelyTruncatedOrGated = true;
        if (!res.standfirst.isEmpty() && (bodyHtml.trimmed().isEmpty() || gatedSignal || plainCharCount < 100))
        {
            bodyHtml = QStringLiteral("<p>%1</p>\n").arg(escapeHtmlText(res.standfirst));
        }
        res.notice = gatedSignal
                         ? QStringLiteral("This publisher requires JavaScript, a login, or a subscription to show the full page. Open it in your browser to read the complete article.")
                         : QStringLiteral("Full article text could not be extracted cleanly — open in your browser for the full page.");
    }

    res.bodyHtml = bodyHtml.trimmed();
    return res;
}

QVector<NewsArticle> rankArticlesForYou(const QVector<NewsArticle>& articles,
    const NewsState& state, qint64 nowSecs)
{
    QVector<NewsArticle> filtered;
    filtered.reserve(articles.size());
    QSet<QString> seenLinks;
    QSet<QString> seenTitles;

    for (const NewsArticle& a : articles)
    {
        if (state.blockedChannelIds.contains(a.channelId) ||
            state.blockedTopics.contains(a.topic))
        {
            continue;
        }
        const QString normLink = normalizeArticleLink(a.link);
        const QString normTitle = a.title.trimmed().toLower();
        if (!normLink.isEmpty() && seenLinks.contains(normLink))
        {
            continue;
        }
        if (!normTitle.isEmpty() && seenTitles.contains(normTitle))
        {
            continue;
        }
        if (!normLink.isEmpty()) seenLinks.insert(normLink);
        if (!normTitle.isEmpty()) seenTitles.insert(normTitle);
        filtered.append(a);
    }

    struct Scored
    {
        NewsArticle article;
        double baseScore = 0.0;
        bool picked = false;
    };

    QVector<Scored> pool;
    pool.reserve(filtered.size());
    for (const NewsArticle& a : filtered)
    {
        double ageHours = 24.0;
        if (a.timestamp > 0)
        {
            ageHours = qMax(0.0, static_cast<double>(nowSecs - a.timestamp) / 3600.0);
        }
        double score = 100.0 / (1.0 + ageHours / 6.0);
        score += static_cast<double>(state.channelAffinity.value(a.channelId, 0)) * 12.0;
        score += static_cast<double>(state.topicAffinity.value(a.topic, 0)) * 8.0;
        if (!a.imageUrl.isEmpty()) score += 10.0;
        if (a.isTopStory) score += 12.0;
        pool.append({a, score, false});
    }

    QVector<NewsArticle> ranked;
    ranked.reserve(pool.size());
    QHash<QString, int> placedByChannel;

    for (int step = 0; step < pool.size(); ++step)
    {
        int bestIdx = -1;
        double bestEffective = -1e9;
        for (int i = 0; i < pool.size(); ++i)
        {
            if (pool[i].picked) continue;
            const int prevCount = placedByChannel.value(pool[i].article.channelId, 0);
            const double effective = pool[i].baseScore - prevCount * 15.0;
            if (effective > bestEffective)
            {
                bestEffective = effective;
                bestIdx = i;
            }
        }
        if (bestIdx < 0) break;
        pool[bestIdx].picked = true;
        placedByChannel[pool[bestIdx].article.channelId] += 1;
        ranked.append(pool[bestIdx].article);
    }

    return ranked;
}

QVector<NewsChannel> importOpml(const QByteArray& xml)
{
    QVector<NewsChannel> out;
    if (xml.isEmpty() || xml.size() > kMaxOpmlBytes)
    {
        return out;
    }
    QXmlStreamReader r(xml);
    r.setEntityExpansionLimit(1024);
    QString currentCategory;
    int depth = 0;
    int catDepth = -1;

    while (!r.atEnd())
    {
        const QXmlStreamReader::TokenType tok = r.readNext();
        if (tok == QXmlStreamReader::StartElement && r.name().toString().toLower() == QLatin1String("outline"))
        {
            ++depth;
            const QXmlStreamAttributes attrs = r.attributes();
            const QString xmlUrl = attrs.value(QLatin1String("xmlUrl")).toString().trimmed();
            const QString title = attrs.value(QLatin1String("title")).toString().trimmed();
            const QString text = attrs.value(QLatin1String("text")).toString().trimmed();
            const QString label = !title.isEmpty() ? title : text;

            if (xmlUrl.isEmpty())
            {
                if (!label.isEmpty())
                {
                    currentCategory = label;
                    catDepth = depth;
                }
                continue;
            }
            if (!isSafeHttpUrl(xmlUrl))
            {
                continue;
            }

            NewsChannel ch;
            const QByteArray idHash = QCryptographicHash::hash(xmlUrl.toLower().toUtf8(), QCryptographicHash::Sha256).toHex();
            ch.id = QStringLiteral("custom-") + QString::fromLatin1(idHash.left(12));
            ch.name = !label.isEmpty() ? label : QUrl(xmlUrl).host();
            ch.feedUrl = xmlUrl;
            const QString htmlUrl = attrs.value(QLatin1String("htmlUrl")).toString().trimmed();
            ch.siteUrl = isSafeHttpUrl(htmlUrl) ? htmlUrl : QString();
            ch.countryCode = attrs.value(QLatin1String("country")).toString().trimmed().toUpper();
            if (ch.countryCode.isEmpty()) ch.countryCode = QStringLiteral("INTL");
            ch.topic = !currentCategory.isEmpty() ? currentCategory : QStringLiteral("World");
            ch.brandColor = QColor(0x0a, 0x84, 0xff);
            ch.builtIn = false;
            ch.followed = true;
            out.append(ch);
        }
        else if (tok == QXmlStreamReader::EndElement && r.name().toString().toLower() == QLatin1String("outline"))
        {
            if (depth == catDepth)
            {
                currentCategory.clear();
                catDepth = -1;
            }
            --depth;
        }
    }
    return out;
}

QByteArray exportOpml(const QVector<NewsChannel>& channels)
{
    QByteArray out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.writeStartDocument();
    w.writeStartElement(QStringLiteral("opml"));
    w.writeAttribute(QStringLiteral("version"), QStringLiteral("2.0"));

    w.writeStartElement(QStringLiteral("head"));
    w.writeTextElement(QStringLiteral("title"), QStringLiteral("Mavernix News Subscriptions"));
    w.writeTextElement(QStringLiteral("dateCreated"), QDateTime::currentDateTimeUtc().toString(Qt::RFC2822Date));
    w.writeEndElement();

    w.writeStartElement(QStringLiteral("body"));
    for (const NewsChannel& c : channels)
    {
        if (!isSafeHttpUrl(c.feedUrl))
        {
            continue;
        }
        w.writeEmptyElement(QStringLiteral("outline"));
        w.writeAttribute(QStringLiteral("type"), QStringLiteral("rss"));
        w.writeAttribute(QStringLiteral("text"), c.name);
        w.writeAttribute(QStringLiteral("title"), c.name);
        w.writeAttribute(QStringLiteral("xmlUrl"), c.feedUrl);
        if (isSafeHttpUrl(c.siteUrl))
        {
            w.writeAttribute(QStringLiteral("htmlUrl"), c.siteUrl);
        }
        w.writeAttribute(QStringLiteral("category"), c.topic);
        w.writeAttribute(QStringLiteral("country"), c.countryCode);
    }
    w.writeEndElement();
    w.writeEndElement();
    w.writeEndDocument();
    return out;
}

QString serializeErrorsReport(const QVector<NewsFetchError>& errors)
{
    QStringList lines;
    for (const NewsFetchError& e : errors)
    {
        QString line = QStringLiteral("[%1] %2").arg(e.channelName, e.url);
        if (e.httpStatus > 0)
        {
            line += QStringLiteral(" (HTTP %1)").arg(e.httpStatus);
        }
        line += QStringLiteral("\n  -> %1").arg(e.errorDetail);
        lines.append(line);
    }
    return lines.join(QStringLiteral("\n\n"));
}

NewsStore::NewsStore(const QString& dataDir, const QString& cacheDir, QObject* parent)
    : QObject(parent)
    , m_dataDir(dataDir.isEmpty()
                    ? (QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mavernix/news"))
                    : dataDir)
    , m_cacheDir(cacheDir.isEmpty()
                     ? (QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/mavernix/news/images"))
                     : cacheDir)
    , m_state(defaultState())
{
    qRegisterMetaType<NewsBackend::NewsFetchError>();
    qRegisterMetaType<NewsBackend::NewsReaderContent>();
    QDir().mkpath(m_dataDir);
    QDir().mkpath(m_cacheDir);
    loadState();
}

QString NewsStore::stateFilePath() const
{
    return m_dataDir + QStringLiteral("/state.json");
}

QVector<NewsChannel> NewsStore::allChannels() const
{
    QVector<NewsChannel> out = builtInChannels();
    for (NewsChannel& c : out)
    {
        c.followed = isChannelFollowed(c);
    }
    for (NewsChannel c : m_state.customChannels)
    {
        c.builtIn = false;
        c.followed = !m_state.unfollowedChannelIds.contains(c.id);
        out.append(c);
    }
    return out;
}

bool NewsStore::isChannelFollowed(const NewsChannel& channel) const
{
    if (m_state.blockedChannelIds.contains(channel.id))
    {
        return false;
    }
    if (!channel.builtIn)
    {
        return !m_state.unfollowedChannelIds.contains(channel.id);
    }
    if (m_state.extraFollowedChannelIds.contains(channel.id))
    {
        return true;
    }
    return m_state.enabledCountries.contains(channel.countryCode) &&
           !m_state.unfollowedChannelIds.contains(channel.id);
}

QVector<NewsChannel> NewsStore::activeNewsChannels() const
{
    QVector<NewsChannel> out;
    for (const NewsChannel& c : allChannels())
    {
        if (!c.isAudio && c.followed && !m_state.blockedChannelIds.contains(c.id))
        {
            out.append(c);
        }
    }
    return out;
}

QVector<NewsChannel> NewsStore::activeAudioChannels() const
{
    QVector<NewsChannel> out;
    for (const NewsChannel& c : allChannels())
    {
        if (c.isAudio && !m_state.blockedChannelIds.contains(c.id) &&
            !m_state.unfollowedChannelIds.contains(c.id))
        {
            out.append(c);
        }
    }
    return out;
}

QVector<NewsArticle> NewsStore::audioEpisodes() const
{
    QVector<NewsArticle> out = m_audioEpisodes;
    std::sort(out.begin(), out.end(), [](const NewsArticle& a, const NewsArticle& b) {
        return a.timestamp > b.timestamp;
    });
    return out;
}

QVector<NewsArticle> NewsStore::sportsArticles() const
{
    QSet<QString> sportsChannelIds;
    for (const NewsChannel& c : allChannels())
    {
        if (c.isSports || c.topic.compare(QStringLiteral("Sports"), Qt::CaseInsensitive) == 0)
        {
            sportsChannelIds.insert(c.id);
        }
    }
    QVector<NewsArticle> out;
    for (const NewsArticle& a : m_articles)
    {
        if (m_state.blockedChannelIds.contains(a.channelId))
        {
            continue;
        }
        if (sportsChannelIds.contains(a.channelId) ||
            a.topic.compare(QStringLiteral("Sports"), Qt::CaseInsensitive) == 0)
        {
            out.append(a);
        }
    }
    std::sort(out.begin(), out.end(), [](const NewsArticle& a, const NewsArticle& b) {
        return a.timestamp > b.timestamp;
    });
    return out;
}

bool NewsStore::isCountryEnabled(const QString& code) const
{
    return m_state.enabledCountries.contains(code.trimmed().toUpper());
}

QStringList NewsStore::enabledCountryCodesOrdered() const
{
    QStringList out;
    for (const NewsCountry& c : builtInCountries())
    {
        if (m_state.enabledCountries.contains(c.code))
        {
            out.append(c.code);
        }
    }
    return out;
}

bool NewsStore::loadState()
{
    QFile f(stateFilePath());
    if (!f.exists() || !f.open(QIODevice::ReadOnly))
    {
        m_state = defaultState();
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
    {
        m_state = defaultState();
        return false;
    }

    const QJsonObject root = doc.object();
    NewsState s;
    if (root.contains(QStringLiteral("enabledCountries")))
    {
        for (const QJsonValue& v : root.value(QStringLiteral("enabledCountries")).toArray())
        {
            const QString code = v.toString().trimmed().toUpper();
            if (!code.isEmpty()) s.enabledCountries.insert(code);
        }
    }
    else
    {
        s.enabledCountries = defaultState().enabledCountries;
    }

    for (const QJsonValue& v : root.value(QStringLiteral("unfollowedChannelIds")).toArray())
    {
        s.unfollowedChannelIds.insert(v.toString());
    }
    for (const QJsonValue& v : root.value(QStringLiteral("extraFollowedChannelIds")).toArray())
    {
        s.extraFollowedChannelIds.insert(v.toString());
    }
    for (const QJsonValue& v : root.value(QStringLiteral("customChannels")).toArray())
    {
        if (v.isObject())
        {
            const NewsChannel c = channelFromJson(v.toObject());
            if (isSafeHttpUrl(c.feedUrl))
            {
                s.customChannels.append(c);
            }
        }
    }
    for (const QJsonValue& v : root.value(QStringLiteral("blockedChannelIds")).toArray())
    {
        s.blockedChannelIds.insert(v.toString());
    }
    for (const QJsonValue& v : root.value(QStringLiteral("blockedTopics")).toArray())
    {
        s.blockedTopics.insert(v.toString());
    }
    for (const QJsonValue& v : root.value(QStringLiteral("notifyChannelIds")).toArray())
    {
        s.notifyChannelIds.insert(v.toString());
    }
    for (const QJsonValue& v : root.value(QStringLiteral("notifiedArticleIds")).toArray())
    {
        s.notifiedArticleIds.insert(v.toString());
    }
    for (const QJsonValue& v : root.value(QStringLiteral("followedSportsLeagues")).toArray())
    {
        s.followedSportsLeagues.insert(v.toString());
    }

    const QJsonObject chAff = root.value(QStringLiteral("channelAffinity")).toObject();
    for (auto it = chAff.cbegin(); it != chAff.cend(); ++it)
    {
        s.channelAffinity.insert(it.key(), qBound(-10, it.value().toInt(), 10));
    }
    const QJsonObject tAff = root.value(QStringLiteral("topicAffinity")).toObject();
    for (auto it = tAff.cbegin(); it != tAff.cend(); ++it)
    {
        s.topicAffinity.insert(it.key(), qBound(-10, it.value().toInt(), 10));
    }

    for (const QJsonValue& v : root.value(QStringLiteral("savedStories")).toArray())
    {
        if (v.isObject())
        {
            const QJsonObject o = v.toObject();
            SavedStoryRecord rec;
            rec.article = articleFromJson(o.value(QStringLiteral("article")).toObject());
            rec.offlineReader = readerFromJson(o.value(QStringLiteral("offlineReader")).toObject());
            rec.savedAt = static_cast<qint64>(o.value(QStringLiteral("savedAt")).toDouble());
            if (!rec.article.id.isEmpty())
            {
                s.savedStories.append(rec);
            }
        }
    }
    for (const QJsonValue& v : root.value(QStringLiteral("history")).toArray())
    {
        if (v.isObject())
        {
            const QJsonObject o = v.toObject();
            HistoryRecord rec;
            rec.article = articleFromJson(o.value(QStringLiteral("article")).toObject());
            rec.readAt = static_cast<qint64>(o.value(QStringLiteral("readAt")).toDouble());
            if (!rec.article.id.isEmpty())
            {
                s.history.append(rec);
            }
        }
    }

    s.readerFontSize = qBound(13, root.value(QStringLiteral("readerFontSize")).toInt(16), 24);
    s.readerSerif = root.value(QStringLiteral("readerSerif")).toBool(true);
    const QString rTheme = root.value(QStringLiteral("readerTheme")).toString(QStringLiteral("auto"));
    if (rTheme == QLatin1String("auto") || rTheme == QLatin1String("light") ||
        rTheme == QLatin1String("sepia") || rTheme == QLatin1String("dark"))
    {
        s.readerTheme = rTheme;
    }

    m_state = s;
    return true;
}

bool NewsStore::saveState() const
{
    QDir().mkpath(m_dataDir);

    auto setToArr = [](const QSet<QString>& set) {
        QStringList list = set.values();
        list.sort();
        return QJsonArray::fromStringList(list);
    };

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("enabledCountries"), setToArr(m_state.enabledCountries));
    root.insert(QStringLiteral("unfollowedChannelIds"), setToArr(m_state.unfollowedChannelIds));
    root.insert(QStringLiteral("extraFollowedChannelIds"), setToArr(m_state.extraFollowedChannelIds));
    root.insert(QStringLiteral("blockedChannelIds"), setToArr(m_state.blockedChannelIds));
    root.insert(QStringLiteral("blockedTopics"), setToArr(m_state.blockedTopics));
    root.insert(QStringLiteral("notifyChannelIds"), setToArr(m_state.notifyChannelIds));
    root.insert(QStringLiteral("notifiedArticleIds"), setToArr(m_state.notifiedArticleIds));
    root.insert(QStringLiteral("followedSportsLeagues"), setToArr(m_state.followedSportsLeagues));

    QJsonArray customArr;
    for (const NewsChannel& c : m_state.customChannels)
    {
        customArr.append(channelToJson(c));
    }
    root.insert(QStringLiteral("customChannels"), customArr);

    QJsonObject chAff;
    for (auto it = m_state.channelAffinity.cbegin(); it != m_state.channelAffinity.cend(); ++it)
    {
        chAff.insert(it.key(), it.value());
    }
    root.insert(QStringLiteral("channelAffinity"), chAff);

    QJsonObject tAff;
    for (auto it = m_state.topicAffinity.cbegin(); it != m_state.topicAffinity.cend(); ++it)
    {
        tAff.insert(it.key(), it.value());
    }
    root.insert(QStringLiteral("topicAffinity"), tAff);

    QJsonArray savedArr;
    for (const SavedStoryRecord& rec : m_state.savedStories)
    {
        QJsonObject o;
        o.insert(QStringLiteral("article"), articleToJson(rec.article));
        o.insert(QStringLiteral("offlineReader"), readerToJson(rec.offlineReader));
        o.insert(QStringLiteral("savedAt"), static_cast<double>(rec.savedAt));
        savedArr.append(o);
    }
    root.insert(QStringLiteral("savedStories"), savedArr);

    QJsonArray histArr;
    for (const HistoryRecord& rec : m_state.history)
    {
        QJsonObject o;
        o.insert(QStringLiteral("article"), articleToJson(rec.article));
        o.insert(QStringLiteral("readAt"), static_cast<double>(rec.readAt));
        histArr.append(o);
    }
    root.insert(QStringLiteral("history"), histArr);

    root.insert(QStringLiteral("readerFontSize"), m_state.readerFontSize);
    root.insert(QStringLiteral("readerSerif"), m_state.readerSerif);
    root.insert(QStringLiteral("readerTheme"), m_state.readerTheme);

    const QString path = stateFilePath();
    QSaveFile sf(path);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    sf.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!sf.commit())
    {
        return false;
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

void NewsStore::pruneChannelArticles(const QString& channelId)
{
    m_articlesByChannel.remove(channelId);
    m_articles.erase(std::remove_if(m_articles.begin(), m_articles.end(),
                         [&](const NewsArticle& a) { return a.channelId == channelId; }),
        m_articles.end());
    m_audioEpisodes.erase(std::remove_if(m_audioEpisodes.begin(), m_audioEpisodes.end(),
                              [&](const NewsArticle& a) { return a.channelId == channelId; }),
        m_audioEpisodes.end());
}

void NewsStore::setCountryEnabled(const QString& code, bool enabled)
{
    const QString upper = code.trimmed().toUpper();
    if (upper.isEmpty()) return;
    if (enabled)
    {
        m_state.enabledCountries.insert(upper);
    }
    else
    {
        m_state.enabledCountries.remove(upper);
    }
    saveState();
    emit stateChanged();
}

void NewsStore::setChannelFollowed(const QString& channelId, bool followed)
{
    bool isBuiltIn = false;
    QString country;
    for (const NewsChannel& c : builtInChannels())
    {
        if (c.id == channelId)
        {
            isBuiltIn = true;
            country = c.countryCode;
            break;
        }
    }

    if (followed)
    {
        m_state.unfollowedChannelIds.remove(channelId);
        m_state.blockedChannelIds.remove(channelId);
        if (isBuiltIn && !m_state.enabledCountries.contains(country))
        {
            m_state.extraFollowedChannelIds.insert(channelId);
        }
    }
    else
    {
        m_state.extraFollowedChannelIds.remove(channelId);
        m_state.unfollowedChannelIds.insert(channelId);
        pruneChannelArticles(channelId);
    }
    saveState();
    emit stateChanged();
}

void NewsStore::setChannelBlocked(const QString& channelId, bool blocked)
{
    if (blocked)
    {
        m_state.blockedChannelIds.insert(channelId);
        m_state.extraFollowedChannelIds.remove(channelId);
        pruneChannelArticles(channelId);
    }
    else
    {
        m_state.blockedChannelIds.remove(channelId);
    }
    saveState();
    emit stateChanged();
}

void NewsStore::setTopicBlocked(const QString& topic, bool blocked)
{
    if (blocked)
    {
        m_state.blockedTopics.insert(topic);
    }
    else
    {
        m_state.blockedTopics.remove(topic);
    }
    saveState();
    emit stateChanged();
}

void NewsStore::setChannelNotifyEnabled(const QString& channelId, bool enabled)
{
    if (enabled)
    {
        m_state.notifyChannelIds.insert(channelId);
        // Seed currently loaded articles for this channel so enabling alerts doesn't spam existing headlines.
        if (m_articlesByChannel.contains(channelId))
        {
            for (const NewsArticle& a : m_articlesByChannel.value(channelId))
            {
                if (!a.id.isEmpty())
                {
                    m_state.notifiedArticleIds.insert(a.id);
                }
            }
        }
    }
    else
    {
        m_state.notifyChannelIds.remove(channelId);
    }
    saveState();
    emit stateChanged();
}

bool NewsStore::isChannelNotifyEnabled(const QString& channelId) const
{
    return m_state.notifyChannelIds.contains(channelId);
}

void NewsStore::setSportsLeagueFollowed(const QString& league, bool followed)
{
    const QString clean = league.trimmed();
    if (clean.isEmpty()) return;
    if (followed)
    {
        m_state.followedSportsLeagues.insert(clean);
    }
    else
    {
        m_state.followedSportsLeagues.remove(clean);
    }
    saveState();
    emit stateChanged();
}

bool NewsStore::isSportsLeagueFollowed(const QString& league) const
{
    return m_state.followedSportsLeagues.contains(league.trimmed());
}

bool NewsStore::addCustomChannel(const QString& name, const QString& feedUrl,
    const QString& countryCode, const QString& topic, QString* errorOut)
{
    const QString cleanUrl = feedUrl.trimmed();
    if (!isSafeHttpUrl(cleanUrl))
    {
        if (errorOut) *errorOut = QStringLiteral("Feed URL must be a valid http:// or https:// address.");
        return false;
    }
    const QByteArray idHash = QCryptographicHash::hash(cleanUrl.toLower().toUtf8(), QCryptographicHash::Sha256).toHex();
    const QString id = QStringLiteral("custom-") + QString::fromLatin1(idHash.left(12));
    for (const NewsChannel& existing : m_state.customChannels)
    {
        if (existing.id == id || existing.feedUrl.compare(cleanUrl, Qt::CaseInsensitive) == 0)
        {
            if (errorOut) *errorOut = QStringLiteral("That feed URL is already in your sources.");
            return false;
        }
    }

    NewsChannel c;
    c.id = id;
    c.name = name.trimmed().isEmpty() ? QUrl(cleanUrl).host() : name.trimmed();
    c.feedUrl = cleanUrl;
    const QUrl u(cleanUrl);
    c.siteUrl = u.scheme() + QStringLiteral("://") + u.host();
    c.countryCode = countryCode.trimmed().isEmpty() ? QStringLiteral("INTL") : countryCode.trimmed().toUpper();
    c.topic = topic.trimmed().isEmpty() ? QStringLiteral("World") : topic.trimmed();
    c.brandColor = QColor(0x0a, 0x84, 0xff);
    c.builtIn = false;
    c.isSports = (c.topic.compare(QStringLiteral("Sports"), Qt::CaseInsensitive) == 0);
    c.isAudio = (c.topic.compare(QStringLiteral("Audio"), Qt::CaseInsensitive) == 0);
    c.followed = true;
    m_state.customChannels.append(c);
    m_state.unfollowedChannelIds.remove(c.id);
    m_state.blockedChannelIds.remove(c.id);
    saveState();
    emit stateChanged();
    return true;
}

bool NewsStore::removeCustomChannel(const QString& channelId)
{
    const auto before = m_state.customChannels.size();
    m_state.customChannels.erase(
        std::remove_if(m_state.customChannels.begin(), m_state.customChannels.end(),
            [&](const NewsChannel& c) { return c.id == channelId; }),
        m_state.customChannels.end());
    if (m_state.customChannels.size() == before)
    {
        return false;
    }
    m_state.unfollowedChannelIds.remove(channelId);
    m_state.blockedChannelIds.remove(channelId);
    pruneChannelArticles(channelId);
    saveState();
    emit stateChanged();
    return true;
}

int NewsStore::importOpmlChannels(const QByteArray& xml, QString* errorOut)
{
    if (xml.size() > kMaxOpmlBytes)
    {
        if (errorOut) *errorOut = QStringLiteral("OPML file exceeds 2 MB limit.");
        return 0;
    }
    const QVector<NewsChannel> parsed = importOpml(xml);
    if (parsed.isEmpty())
    {
        if (errorOut) *errorOut = QStringLiteral("No valid http/https RSS feeds found in the selected OPML file.");
        return 0;
    }
    int added = 0;
    QSet<QString> existingUrls;
    for (const NewsChannel& c : allChannels())
    {
        existingUrls.insert(c.feedUrl.toLower());
    }
    for (const NewsChannel& c : parsed)
    {
        if (m_state.customChannels.size() >= kMaxCustomChannels)
        {
            if (errorOut && added == 0)
            {
                *errorOut = QStringLiteral("Custom channel limit (%1) reached.").arg(kMaxCustomChannels);
            }
            break;
        }
        if (!existingUrls.contains(c.feedUrl.toLower()))
        {
            m_state.customChannels.append(c);
            existingUrls.insert(c.feedUrl.toLower());
            ++added;
        }
    }
    if (added > 0)
    {
        saveState();
        emit stateChanged();
    }
    return added;
}

void NewsStore::adjustAffinity(const QString& channelId, const QString& topic, int delta)
{
    if (!channelId.isEmpty())
    {
        m_state.channelAffinity[channelId] = qBound(-10, m_state.channelAffinity.value(channelId, 0) + delta, 10);
    }
    if (!topic.isEmpty())
    {
        m_state.topicAffinity[topic] = qBound(-10, m_state.topicAffinity.value(topic, 0) + delta, 10);
    }
    saveState();
    emit stateChanged();
}

void NewsStore::resetPersonalization()
{
    m_state.channelAffinity.clear();
    m_state.topicAffinity.clear();
    saveState();
    emit stateChanged();
}

bool NewsStore::isSaved(const QString& articleId) const
{
    for (const SavedStoryRecord& rec : m_state.savedStories)
    {
        if (rec.article.id == articleId) return true;
    }
    return false;
}

void NewsStore::saveStory(const NewsArticle& article, const NewsReaderContent& reader)
{
    for (SavedStoryRecord& rec : m_state.savedStories)
    {
        if (rec.article.id == article.id)
        {
            if (!reader.bodyHtml.isEmpty())
            {
                rec.offlineReader = reader;
            }
            rec.savedAt = QDateTime::currentSecsSinceEpoch();
            saveState();
            emit stateChanged();
            return;
        }
    }
    SavedStoryRecord rec;
    rec.article = article;
    rec.offlineReader = reader;
    rec.savedAt = QDateTime::currentSecsSinceEpoch();
    m_state.savedStories.prepend(rec);
    saveState();
    emit stateChanged();
}

void NewsStore::removeSavedStory(const QString& articleId)
{
    m_state.savedStories.erase(
        std::remove_if(m_state.savedStories.begin(), m_state.savedStories.end(),
            [&](const SavedStoryRecord& rec) { return rec.article.id == articleId; }),
        m_state.savedStories.end());
    saveState();
    emit stateChanged();
}

void NewsStore::updateSavedOfflineReader(const QString& articleId, const NewsReaderContent& reader)
{
    for (SavedStoryRecord& rec : m_state.savedStories)
    {
        if (rec.article.id == articleId)
        {
            rec.offlineReader = reader;
            saveState();
            return;
        }
    }
}

void NewsStore::recordHistory(const NewsArticle& article)
{
    m_state.history.erase(
        std::remove_if(m_state.history.begin(), m_state.history.end(),
            [&](const HistoryRecord& rec) { return rec.article.id == article.id; }),
        m_state.history.end());
    HistoryRecord rec;
    rec.article = article;
    rec.readAt = QDateTime::currentSecsSinceEpoch();
    m_state.history.prepend(rec);
    if (m_state.history.size() > kMaxHistory)
    {
        m_state.history.resize(kMaxHistory);
    }
    saveState();
    emit stateChanged();
}

void NewsStore::clearHistory()
{
    m_state.history.clear();
    saveState();
    emit stateChanged();
}

bool NewsStore::findSavedReader(const QString& articleId, NewsReaderContent* out) const
{
    for (const SavedStoryRecord& rec : m_state.savedStories)
    {
        if (rec.article.id == articleId && !rec.offlineReader.bodyHtml.isEmpty())
        {
            if (out) *out = rec.offlineReader;
            return true;
        }
    }
    return false;
}

void NewsStore::setReaderPrefs(int fontSize, bool serif, const QString& theme)
{
    m_state.readerFontSize = qBound(13, fontSize, 24);
    m_state.readerSerif = serif;
    if (theme == QLatin1String("auto") || theme == QLatin1String("light") ||
        theme == QLatin1String("sepia") || theme == QLatin1String("dark"))
    {
        m_state.readerTheme = theme;
    }
    saveState();
}

void NewsStore::refreshAll()
{
    QVector<NewsChannel> combined = activeNewsChannels();
    QSet<QString> seen;
    for (const NewsChannel& c : combined) seen.insert(c.id);
    for (const NewsChannel& c : activeAudioChannels())
    {
        if (!seen.contains(c.id))
        {
            combined.append(c);
            seen.insert(c.id);
        }
    }
    fetchChannels(combined, true);
}

void NewsStore::retryFailed()
{
    QSet<QString> failedIds;
    for (const NewsFetchError& e : m_lastErrors)
    {
        failedIds.insert(e.channelId);
    }
    if (failedIds.isEmpty())
    {
        refreshAll();
        return;
    }
    QVector<NewsChannel> retryList;
    QSet<QString> seen;
    for (const NewsChannel& c : activeNewsChannels())
    {
        if (failedIds.contains(c.id) && !seen.contains(c.id))
        {
            retryList.append(c);
            seen.insert(c.id);
        }
    }
    for (const NewsChannel& c : activeAudioChannels())
    {
        if (failedIds.contains(c.id) && !seen.contains(c.id))
        {
            retryList.append(c);
            seen.insert(c.id);
        }
    }
    fetchChannels(retryList, false);
}

void NewsStore::startSafeGet(const QUrl& url, qint64 maxBytes, int timeoutMs, int maxRedirects,
                             QList<QPointer<QNetworkReply>>* trackList,
                             std::function<void(bool ok, int httpStatus, const QUrl& finalUrl,
                                                const QByteArray& body, const QString& err)> done)
{
    if (!isSafeHttpUrl(url.toString(QUrl::FullyEncoded)))
    {
        done(false, 0, url, QByteArray(), QStringLiteral("Blocked unsafe or non-public URL."));
        return;
    }

    UrlSafety::validateHostPublicAsync(
        url.host(), this,
        [this, url, maxBytes, timeoutMs, maxRedirects, trackList, done = std::move(done)](
            bool hostOk, const QString& hostErr) mutable {
            if (!hostOk)
            {
                done(false, 0, url, QByteArray(), hostErr);
                return;
            }
            QNetworkReply* reply = m_net.get(makeNewsRequest(url));
            if (trackList)
            {
                trackList->append(reply);
            }
            auto* wallTimer = new QTimer(reply);
            wallTimer->setSingleShot(true);
            auto bodyBuf = std::make_shared<QByteArray>();
            auto tooLarge = std::make_shared<bool>(false);
            auto timedOut = std::make_shared<bool>(false);

            connect(wallTimer, &QTimer::timeout, reply, [reply, timedOut]() {
                *timedOut = true;
                reply->abort();
            });
            wallTimer->start(timeoutMs);

            connect(reply, &QNetworkReply::readyRead, this, [reply, bodyBuf, tooLarge, maxBytes]() {
                if (*tooLarge)
                {
                    return;
                }
                const QVariant lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
                if (lenVar.isValid() && lenVar.toLongLong() > maxBytes)
                {
                    *tooLarge = true;
                    bodyBuf->clear();
                    reply->abort();
                    return;
                }
                const QByteArray chunk = reply->readAll();
                if (bodyBuf->size() + chunk.size() > maxBytes)
                {
                    *tooLarge = true;
                    bodyBuf->clear();
                    reply->abort();
                    return;
                }
                bodyBuf->append(chunk);
            });

            connect(reply, &QNetworkReply::finished, this,
                    [this, reply, wallTimer, url, maxBytes, timeoutMs, maxRedirects, trackList, bodyBuf, tooLarge,
                     timedOut, done = std::move(done)]() mutable {
                        wallTimer->stop();
                        if (trackList)
                        {
                            trackList->removeAll(QPointer<QNetworkReply>(reply));
                        }
                        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                        const QVariant locVar = reply->header(QNetworkRequest::LocationHeader);
                        const auto replyErr = reply->error();
                        const QString replyErrStr = reply->errorString();
                        if (!*tooLarge)
                        {
                            const QByteArray tail = reply->readAll();
                            if (bodyBuf->size() + tail.size() > maxBytes)
                            {
                                *tooLarge = true;
                                bodyBuf->clear();
                            }
                            else
                            {
                                bodyBuf->append(tail);
                            }
                        }
                        reply->deleteLater();

                        if (*timedOut)
                        {
                            done(false, httpStatus, url, QByteArray(), QStringLiteral("Request timed out."));
                            return;
                        }
                        if (*tooLarge)
                        {
                            done(false, httpStatus, url, QByteArray(), QStringLiteral("Response exceeded size limit."));
                            return;
                        }
                        if ((httpStatus == 301 || httpStatus == 302 || httpStatus == 303 ||
                             httpStatus == 307 || httpStatus == 308) && locVar.isValid())
                        {
                            if (maxRedirects <= 0)
                            {
                                done(false, httpStatus, url, QByteArray(), QStringLiteral("Too many redirects."));
                                return;
                            }
                            const QUrl next = url.resolved(locVar.toUrl());
                            if (!isSafeHttpUrl(next.toString(QUrl::FullyEncoded)))
                            {
                                done(false, httpStatus, url, QByteArray(),
                                     QStringLiteral("Blocked redirect to unsafe or non-public URL."));
                                return;
                            }
                            startSafeGet(next, maxBytes, timeoutMs, maxRedirects - 1, trackList, std::move(done));
                            return;
                        }
                        if (replyErr != QNetworkReply::NoError || httpStatus >= 400)
                        {
                            done(false, httpStatus, url, QByteArray(),
                                 !replyErrStr.isEmpty() ? replyErrStr : QStringLiteral("HTTP %1").arg(httpStatus));
                            return;
                        }
                        done(true, httpStatus, url, *bodyBuf, QString());
                    });
        });
}

void NewsStore::resolvePublicMediaUrl(const QUrl& url,
                                      std::function<void(const QUrl& resolvedUrl, const QString& err)> done)
{
    auto step = std::make_shared<std::function<void(const QUrl&, int)>>();
    QPointer<NewsStore> self(this);
    *step = [self, step, done = std::move(done)](const QUrl& cur, int redirectsLeft) mutable {
        if (!self)
        {
            *step = nullptr;
            return;
        }
        if (!isSafeHttpUrl(cur.toString(QUrl::FullyEncoded)))
        {
            done(QUrl(), QStringLiteral("Blocked unsafe or non-public audio URL."));
            *step = nullptr;
            return;
        }
        UrlSafety::validateHostPublicAsync(
            cur.host(), self.data(),
            [self, cur, redirectsLeft, step, done](bool ok, const QString& err) {
                if (!self)
                {
                    *step = nullptr;
                    return;
                }
                if (!ok)
                {
                    done(QUrl(), err);
                    *step = nullptr;
                    return;
                }
                QNetworkReply* reply = self->m_net.head(makeNewsRequest(cur));
                auto* timer = new QTimer(reply);
                timer->setSingleShot(true);
                connect(timer, &QTimer::timeout, reply, &QNetworkReply::abort);
                timer->start(10000);
                connect(reply, &QNetworkReply::finished, self.data(),
                        [reply, timer, cur, redirectsLeft, step, done]() {
                            timer->stop();
                            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                            const QVariant loc = reply->header(QNetworkRequest::LocationHeader);
                            const auto errCode = reply->error();
                            reply->deleteLater();
                            if ((status == 301 || status == 302 || status == 303 ||
                                 status == 307 || status == 308) && loc.isValid())
                            {
                                if (redirectsLeft <= 0)
                                {
                                    done(QUrl(), QStringLiteral("Too many redirects for audio stream."));
                                    *step = nullptr;
                                    return;
                                }
                                const QUrl next = cur.resolved(loc.toUrl());
                                (*step)(next, redirectsLeft - 1);
                                return;
                            }
                            if (errCode != QNetworkReply::NoError && status != 405)
                            {
                                done(QUrl(), QStringLiteral("Audio host could not be verified."));
                                *step = nullptr;
                                return;
                            }
                            done(cur, QString());
                            *step = nullptr;
                        });
            });
    };
    (*step)(url, kMaxRedirects);
}

QUrl NewsStore::createAudioProxyUrl(const QUrl& remoteUrl)
{
    if (!m_audioProxy)
    {
        m_audioProxy = new SafeAudioProxy(m_net, this);
    }
    return m_audioProxy->registerTarget(remoteUrl);
}

void NewsStore::stopAudioProxy()
{
    if (m_audioProxy)
    {
        m_audioProxy->clearTarget();
    }
}

void NewsStore::fetchChannels(const QVector<NewsChannel>& channels, bool replaceExisting)
{
    for (const QPointer<QNetworkReply>& r : m_activeFeedReplies)
    {
        if (r) r->abort();
    }
    m_activeFeedReplies.clear();

    ++m_refreshBatchId;
    const int thisBatch = m_refreshBatchId;
    m_refreshing = true;
    m_pendingFeeds = 0;
    if (replaceExisting)
    {
        m_lastErrors.clear();
        QSet<QString> activeIds;
        for (const NewsChannel& c : channels)
        {
            activeIds.insert(c.id);
        }
        for (auto it = m_articlesByChannel.begin(); it != m_articlesByChannel.end();)
        {
            if (!activeIds.contains(it.key()))
            {
                it = m_articlesByChannel.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }
    else
    {
        QSet<QString> retrying;
        for (const NewsChannel& c : channels) retrying.insert(c.id);
        m_lastErrors.erase(
            std::remove_if(m_lastErrors.begin(), m_lastErrors.end(),
                [&](const NewsFetchError& e) { return retrying.contains(e.channelId); }),
            m_lastErrors.end());
    }
    emit refreshStarted();

    if (channels.isEmpty())
    {
        finishRefreshBatch();
        return;
    }

    for (const NewsChannel& ch : channels)
    {
        if (!isSafeHttpUrl(ch.feedUrl))
        {
            NewsFetchError err;
            err.channelId = ch.id;
            err.channelName = ch.name;
            err.url = ch.feedUrl;
            err.errorDetail = QStringLiteral("Invalid or unsupported feed URL (must be public http/https).");
            err.timestamp = QDateTime::currentSecsSinceEpoch();
            m_lastErrors.append(err);
            continue;
        }
        ++m_pendingFeeds;
        startSafeGet(QUrl(ch.feedUrl), kMaxFeedBytes, kHardWallTimeoutMs, kMaxRedirects, &m_activeFeedReplies,
                     [this, ch, thisBatch](bool ok, int httpStatus, const QUrl&, const QByteArray& body,
                                           const QString& errDetail) {
                         if (thisBatch != m_refreshBatchId)
                         {
                             return;
                         }
                         if (!ok)
                         {
                             NewsFetchError err;
                             err.channelId = ch.id;
                             err.channelName = ch.name;
                             err.url = ch.feedUrl;
                             err.httpStatus = httpStatus;
                             err.errorDetail = errDetail;
                             err.timestamp = QDateTime::currentSecsSinceEpoch();
                             m_lastErrors.append(err);
                         }
                         else
                         {
                             const QVector<NewsArticle> parsed = parseFeedXml(body, ch, 30);
                             if (parsed.isEmpty())
                             {
                                 NewsFetchError err;
                                 err.channelId = ch.id;
                                 err.channelName = ch.name;
                                 err.url = ch.feedUrl;
                                 err.httpStatus = httpStatus;
                                 err.errorDetail =
                                     QStringLiteral("Feed returned no readable RSS/Atom items (%1 bytes).")
                                         .arg(body.size());
                                 err.timestamp = QDateTime::currentSecsSinceEpoch();
                                 m_lastErrors.append(err);
                             }
                             else
                             {
                                 m_articlesByChannel.insert(ch.id, parsed);
                             }
                         }
                         --m_pendingFeeds;
                         if (m_pendingFeeds <= 0)
                         {
                             finishRefreshBatch();
                         }
                     });
    }

    if (m_pendingFeeds == 0)
    {
        finishRefreshBatch();
    }
}

void NewsStore::finishRefreshBatch()
{
    m_refreshing = false;
    QSet<QString> audioChannelIds;
    for (const NewsChannel& c : allChannels())
    {
        if (c.isAudio) audioChannelIds.insert(c.id);
    }
    QVector<NewsArticle> combinedNews;
    QVector<NewsArticle> combinedAudio;
    for (auto it = m_articlesByChannel.cbegin(); it != m_articlesByChannel.cend(); ++it)
    {
        if (audioChannelIds.contains(it.key()))
        {
            combinedAudio += it.value();
        }
        else
        {
            combinedNews += it.value();
        }
    }
    m_articles = combinedNews;
    m_audioEpisodes = combinedAudio;

    const bool seedOnly = !m_hasCompletedInitialRefresh;
    m_hasCompletedInitialRefresh = true;
    const QVector<NewsNotificationItem> alerts = collectNewNotifications(
        m_articles, m_state.notifiedArticleIds, m_state.notifyChannelIds, seedOnly, 3);
    saveState();

    emit refreshFinished(m_articles.size(), m_lastErrors);
    if (!alerts.isEmpty())
    {
        emit newNotificationsReady(alerts);
    }
    scheduleOgImageDiscovery();
}

void NewsStore::scheduleOgImageDiscovery()
{
    QVector<NewsArticle> ranked = rankArticlesForYou(m_articles, m_state, QDateTime::currentSecsSinceEpoch());
    int queued = 0;
    for (const NewsArticle& a : ranked)
    {
        if (queued >= kMaxOgDiscoveryPerRefresh) break;
        if (!a.imageUrl.isEmpty() || m_ogAttemptedIds.contains(a.id) || !isSafeHttpUrl(a.link))
        {
            continue;
        }
        m_ogAttemptedIds.insert(a.id);
        m_ogQueue.enqueue(a);
        ++queued;
    }
    pumpOgImageQueue();
}

void NewsStore::pumpOgImageQueue()
{
    while (m_ogInFlight < kMaxOgConcurrent && !m_ogQueue.isEmpty())
    {
        const NewsArticle a = m_ogQueue.dequeue();
        ++m_ogInFlight;
        startSafeGet(QUrl(a.link), kMaxOgBytes, kHardWallTimeoutMs, kMaxRedirects, nullptr,
                     [this, a](bool ok, int, const QUrl& finalUrl, const QByteArray& html, const QString&) {
                         --m_ogInFlight;
                         if (ok && !html.isEmpty())
                         {
                             const QString img = extractOgImageUrl(html, finalUrl.isValid() ? finalUrl : QUrl(a.link));
                             if (!img.isEmpty())
                             {
                                 for (NewsArticle& item : m_articles)
                                 {
                                     if (item.id == a.id && item.imageUrl.isEmpty())
                                     {
                                         item.imageUrl = img;
                                         break;
                                     }
                                 }
                                 if (m_articlesByChannel.contains(a.channelId))
                                 {
                                     for (NewsArticle& item : m_articlesByChannel[a.channelId])
                                     {
                                         if (item.id == a.id && item.imageUrl.isEmpty())
                                         {
                                             item.imageUrl = img;
                                             break;
                                         }
                                     }
                                 }
                                 emit articleImageDiscovered(a.id, img);
                                 requestThumbnail(img);
                             }
                         }
                         pumpOgImageQueue();
                     });
    }
}

void NewsStore::requestReaderArticle(const NewsArticle& article, bool forceNetwork)
{
    if (!forceNetwork)
    {
        NewsReaderContent saved;
        if (findSavedReader(article.id, &saved))
        {
            emit readerReady(article.id, saved);
            return;
        }
        if (!article.contentHtml.isEmpty() && stripHtml(article.contentHtml).length() >= 800)
        {
            const QByteArray wrapped =
                QByteArray("<article>") + article.contentHtml.toUtf8() + QByteArray("</article>");
            NewsReaderContent parsed = extractReaderArticle(
                wrapped, QUrl(article.link), article.id, article.title, article.summary, article.imageUrl);
            if (!parsed.bodyHtml.isEmpty())
            {
                emit readerReady(article.id, parsed);
                return;
            }
        }
    }

    if (!isSafeHttpUrl(article.link))
    {
        NewsFetchError err;
        err.channelId = article.channelId;
        err.channelName = article.channelName;
        err.url = article.link;
        err.errorDetail = QStringLiteral("Article has no valid public http/https URL.");
        err.timestamp = QDateTime::currentSecsSinceEpoch();
        emit readerFailed(article.id, err);
        return;
    }

    for (const QPointer<QNetworkReply>& r : m_activeReaderReplies)
    {
        if (r) r->abort();
    }
    m_activeReaderReplies.clear();

    startSafeGet(QUrl(article.link), kMaxArticleBytes, kHardWallTimeoutMs, kMaxRedirects, &m_activeReaderReplies,
                 [this, article](bool ok, int httpStatus, const QUrl& finalUrl, const QByteArray& body,
                                 const QString& errDetail) {
                     if (!ok)
                     {
                         NewsFetchError err;
                         err.channelId = article.channelId;
                         err.channelName = article.channelName;
                         err.url = article.link;
                         err.httpStatus = httpStatus;
                         err.errorDetail = errDetail;
                         err.timestamp = QDateTime::currentSecsSinceEpoch();
                         emit readerFailed(article.id, err);
                         return;
                     }
                     const NewsReaderContent parsed = extractReaderArticle(
                         body, finalUrl.isValid() ? finalUrl : QUrl(article.link),
                         article.id, article.title, article.summary, article.imageUrl);
                     if (isSaved(article.id) && !parsed.bodyHtml.isEmpty())
                     {
                         updateSavedOfflineReader(article.id, parsed);
                     }
                     emit readerReady(article.id, parsed);
                 });
}

QString NewsStore::diskCachePathForUrl(const QString& url) const
{
    const QByteArray hash = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex();
    return m_cacheDir + QStringLiteral("/") + QString::fromLatin1(hash) + QStringLiteral(".img");
}

void NewsStore::pruneThumbDiskCacheIfNeeded() const
{
    QDir dir(m_cacheDir);
    QFileInfoList files = dir.entryInfoList({QStringLiteral("*.img")}, QDir::Files | QDir::NoSymLinks);
    qint64 totalBytes = 0;
    for (const QFileInfo& fi : files)
    {
        totalBytes += fi.size();
    }
    if (files.size() <= kMaxThumbDiskFiles && totalBytes <= kMaxThumbDiskBytes)
    {
        return;
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
    });
    int remainingFiles = files.size();
    for (const QFileInfo& fi : files)
    {
        if (remainingFiles <= kMaxThumbDiskFiles && totalBytes <= kMaxThumbDiskBytes)
        {
            break;
        }
        if (QFile::remove(fi.absoluteFilePath()))
        {
            totalBytes -= fi.size();
            --remainingFiles;
        }
    }
}

QPixmap NewsStore::cachedThumbnail(const QString& url) const
{
    if (url.isEmpty())
    {
        return {};
    }
    auto it = m_thumbMemory.constFind(url);
    if (it != m_thumbMemory.cend())
    {
        return it.value();
    }
    const QString path = diskCachePathForUrl(url);
    QFile f(path);
    if (f.exists() && f.size() <= kMaxThumbBytes && f.open(QIODevice::ReadOnly))
    {
        QImageReader reader(&f);
        const QByteArray fmt = reader.format().toLower();
        const QSize sz = reader.size();
        if ((fmt == "png" || fmt == "jpeg" || fmt == "jpg" || fmt == "webp" || fmt == "gif") &&
            sz.isValid() && sz.width() > 0 && sz.height() > 0 &&
            sz.width() <= kMaxThumbDim && sz.height() <= kMaxThumbDim)
        {
            const QImage img = reader.read();
            if (!img.isNull())
            {
                const QPixmap pix = QPixmap::fromImage(img);
                while (m_thumbMemory.size() >= kMaxThumbMemoryCount && !m_thumbMemoryOrder.isEmpty())
                {
                    m_thumbMemory.remove(m_thumbMemoryOrder.takeFirst());
                }
                m_thumbMemory.insert(url, pix);
                m_thumbMemoryOrder.append(url);
                return pix;
            }
        }
    }
    return {};
}

void NewsStore::requestThumbnail(const QString& url)
{
    if (!isSafeHttpUrl(url) || m_thumbFailed.contains(url) || m_thumbInFlight.contains(url))
    {
        return;
    }
    if (!cachedThumbnail(url).isNull())
    {
        return;
    }
    if (!m_thumbQueue.contains(url))
    {
        m_thumbQueue.enqueue(url);
    }
    pumpThumbnailQueue();
}

void NewsStore::pumpThumbnailQueue()
{
    while (m_thumbInFlight.size() < kMaxThumbConcurrent && !m_thumbQueue.isEmpty())
    {
        const QString url = m_thumbQueue.dequeue();
        if (m_thumbInFlight.contains(url) || m_thumbFailed.contains(url))
        {
            continue;
        }
        m_thumbInFlight.insert(url);
        startSafeGet(QUrl(url), kMaxThumbBytes, kHardWallTimeoutMs, kMaxRedirects, nullptr,
                     [this, url](bool ok, int, const QUrl&, const QByteArray& bytes, const QString&) {
                         m_thumbInFlight.remove(url);
                         if (ok && !bytes.isEmpty())
                         {
                             QByteArray copy = bytes;
                             QBuffer buf(&copy);
                             buf.open(QIODevice::ReadOnly);
                             QImageReader reader(&buf);
                             const QByteArray fmt = reader.format().toLower();
                             const QSize sz = reader.size();
                             if ((fmt == "png" || fmt == "jpeg" || fmt == "jpg" || fmt == "webp" || fmt == "gif") &&
                                 sz.isValid() && sz.width() > 0 && sz.height() > 0 &&
                                 sz.width() <= kMaxThumbDim && sz.height() <= kMaxThumbDim)
                             {
                                 const QImage img = reader.read();
                                 if (!img.isNull())
                                 {
                                     while (m_thumbMemory.size() >= kMaxThumbMemoryCount &&
                                            !m_thumbMemoryOrder.isEmpty())
                                     {
                                         m_thumbMemory.remove(m_thumbMemoryOrder.takeFirst());
                                     }
                                     m_thumbMemory.insert(url, QPixmap::fromImage(img));
                                     m_thumbMemoryOrder.append(url);
                                     QDir().mkpath(m_cacheDir);
                                     QSaveFile sf(diskCachePathForUrl(url));
                                     if (sf.open(QIODevice::WriteOnly))
                                     {
                                         sf.write(bytes);
                                         sf.commit();
                                     }
                                     if (++m_thumbWritesSincePrune >= 20)
                                     {
                                         m_thumbWritesSincePrune = 0;
                                         pruneThumbDiskCacheIfNeeded();
                                     }
                                     emit thumbnailReady(url);
                                     pumpThumbnailQueue();
                                     return;
                                 }
                             }
                         }
                         m_thumbFailed.insert(url);
                         pumpThumbnailQueue();
                     });
    }
}

void NewsStore::clearErrors()
{
    m_lastErrors.clear();
}

} // namespace NewsBackend

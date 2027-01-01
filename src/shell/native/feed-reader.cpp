#include "feed-reader.hpp"
#include "../../apps/common/url-safety.hpp"

#include <QDateTime>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QVariantMap>
#include <QXmlStreamReader>

#include <algorithm>
#include <memory>

namespace
{

constexpr int kRefreshIntervalMs = 20 * 60 * 1000;
constexpr int kRequestTimeoutMs = 15000;
constexpr int kHardWallTimeoutMs = 25000;
constexpr int kMaxRedirects = 5;
constexpr int kMaxCombinedItems = 24;
constexpr qint64 kMaxFeedBytes = 2 * 1024 * 1024;

bool isSafeHttpUrl(const QString& raw)
{
    return UrlSafety::isSafePublicHttpUrl(raw);
}

qint64 parseTimestamp(const QString& raw)
{
    const QString text = raw.trimmed();
    if (text.isEmpty())
    {
        return 0;
    }
    QDateTime dt = QDateTime::fromString(text, Qt::RFC2822Date);
    if (!dt.isValid())
    {
        dt = QDateTime::fromString(text, Qt::ISODate);
    }
    if (!dt.isValid())
    {
        dt = QDateTime::fromString(text, Qt::ISODateWithMs);
    }
    return dt.isValid() ? dt.toSecsSinceEpoch() : 0;
}

QString sourceFromUrl(const QString& url)
{
    const QString host = QUrl(url).host();
    if (host.startsWith(QLatin1String("www.")))
    {
        return host.mid(4);
    }
    return host;
}

} // namespace

namespace FeedReaderUtil
{

QString stripHtml(const QString& raw)
{
    auto decodeEntities = [](QString s) {
        s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
        s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
        s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
        s.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
        s.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
        s.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
        s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
        return s;
    };

    static const QRegularExpression tagRe(QStringLiteral("<[^>]*>"));
    QString text = raw;
    // Decode entities before stripping tags (twice) so double-encoded markup cannot survive.
    for (int pass = 0; pass < 2; ++pass)
    {
        text = decodeEntities(text);
        text.remove(tagRe);
    }
    text.remove(QLatin1Char('<'));
    text.remove(QLatin1Char('>'));
    return text.simplified();
}

QString formatAge(qint64 timestampSecs, qint64 nowSecs)
{
    if (timestampSecs <= 0 || nowSecs <= 0)
    {
        return QString();
    }
    const qint64 diff = std::max<qint64>(0, nowSecs - timestampSecs);
    if (diff < 60)
    {
        return QStringLiteral("now");
    }
    if (diff < 3600)
    {
        return QStringLiteral("%1m").arg(diff / 60);
    }
    if (diff < 86400)
    {
        return QStringLiteral("%1h").arg(diff / 3600);
    }
    return QStringLiteral("%1d").arg(diff / 86400);
}

QList<FeedEntry> parseFeedXml(const QByteArray& xml, const QString& fallbackSource, int maxItems)
{
    QList<FeedEntry> entries;
    if (xml.isEmpty())
    {
        return entries;
    }

    QXmlStreamReader reader(xml);
    reader.setEntityExpansionLimit(1024);
    QString feedTitle;
    QString feedImage;
    bool inFeedImage = false;
    bool inItem = false;
    bool inAtom = false;
    FeedEntry current;
    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();

    while (!reader.atEnd() && !reader.hasError())
    {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement)
        {
            const QString tag = reader.name().toString().toLower();
            const QString qtag = reader.qualifiedName().toString().toLower();

            if (tag == QLatin1String("feed"))
            {
                inAtom = true;
            }
            else if (tag == QLatin1String("item") || tag == QLatin1String("entry"))
            {
                inItem = true;
                current = FeedEntry{};
                current.source = feedTitle.isEmpty() ? fallbackSource : feedTitle;
                current.imageUrl = feedImage;
            }
            else if (!inItem)
            {
                if (qtag == QLatin1String("itunes:image"))
                {
                    const QString href = reader.attributes().value(QLatin1String("href")).toString().trimmed();
                    if (isSafeHttpUrl(href))
                    {
                        feedImage = href;
                    }
                }
                else if (tag == QLatin1String("image"))
                {
                    inFeedImage = true;
                }
                else if (inFeedImage && tag == QLatin1String("url"))
                {
                    const QString u = reader.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
                    feedImage = isSafeHttpUrl(u) ? u : QString();
                }
                else if (tag == QLatin1String("title") && !inFeedImage && feedTitle.isEmpty())
                {
                    feedTitle = stripHtml(reader.readElementText(QXmlStreamReader::IncludeChildElements));
                }
            }
            else
            {
                if (tag == QLatin1String("title"))
                {
                    current.title = stripHtml(reader.readElementText(QXmlStreamReader::IncludeChildElements));
                }
                else if (tag == QLatin1String("link"))
                {
                    if (inAtom)
                    {
                        const QString rel = reader.attributes().value(QLatin1String("rel")).toString().toLower();
                        const QString href = reader.attributes().value(QLatin1String("href")).toString().trimmed();
                        if (rel == QLatin1String("enclosure") && isSafeHttpUrl(href))
                        {
                            current.audioUrl = href;
                        }
                        else if (current.link.isEmpty() && isSafeHttpUrl(href) &&
                                 (rel.isEmpty() || rel == QLatin1String("alternate")))
                        {
                            current.link = href;
                        }
                    }
                    else
                    {
                        const QString text = reader.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
                        if (isSafeHttpUrl(text) && current.link.isEmpty())
                        {
                            current.link = text;
                        }
                    }
                }
                else if (tag == QLatin1String("enclosure"))
                {
                    const QString url = reader.attributes().value(QLatin1String("url")).toString().trimmed();
                    if (isSafeHttpUrl(url))
                    {
                        current.audioUrl = url;
                    }
                }
                else if (qtag == QLatin1String("itunes:image") || qtag == QLatin1String("media:thumbnail"))
                {
                    const QString href = reader.attributes().value(QLatin1String("href")).toString().trimmed();
                    const QString url = reader.attributes().value(QLatin1String("url")).toString().trimmed();
                    if (isSafeHttpUrl(href))
                    {
                        current.imageUrl = href;
                    }
                    else if (isSafeHttpUrl(url))
                    {
                        current.imageUrl = url;
                    }
                }
                else if (qtag == QLatin1String("itunes:duration"))
                {
                    current.duration = reader.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
                }
                else if (tag == QLatin1String("pubdate") || tag == QLatin1String("updated") ||
                         tag == QLatin1String("published"))
                {
                    const qint64 ts = parseTimestamp(reader.readElementText(QXmlStreamReader::IncludeChildElements));
                    if (ts > 0 && (current.timestamp == 0 || tag == QLatin1String("pubdate")))
                    {
                        current.timestamp = ts;
                    }
                }
                else if (tag == QLatin1String("description") || tag == QLatin1String("summary") ||
                         tag == QLatin1String("content"))
                {
                    const QString text = stripHtml(reader.readElementText(QXmlStreamReader::IncludeChildElements));
                    if (!text.isEmpty() && current.summary.isEmpty())
                    {
                        current.summary = text.left(220);
                    }
                }
            }
        }
        else if (token == QXmlStreamReader::EndElement)
        {
            const QString tag = reader.name().toString().toLower();
            const QString qtag = reader.qualifiedName().toString().toLower();
            if (tag == QLatin1String("image") && qtag != QLatin1String("itunes:image"))
            {
                inFeedImage = false;
            }
            else if (tag == QLatin1String("item") || tag == QLatin1String("entry"))
            {
                if (inItem && !current.title.isEmpty())
                {
                    if (current.source.isEmpty())
                    {
                        current.source = feedTitle.isEmpty() ? fallbackSource : feedTitle;
                    }
                    if (current.imageUrl.isEmpty())
                    {
                        current.imageUrl = feedImage;
                    }
                    current.ageLabel = formatAge(current.timestamp, nowSecs);
                    entries.append(current);
                    if (maxItems > 0 && entries.size() >= maxItems)
                    {
                        break;
                    }
                }
                inItem = false;
            }
        }
    }

    return entries;
}

} // namespace FeedReaderUtil

FeedReader::FeedReader(QObject* parent) : QObject(parent)
{
    manager.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    manager.setTransferTimeout(kRequestTimeoutMs);

    refreshTimer.setInterval(kRefreshIntervalMs);
    connect(&refreshTimer, &QTimer::timeout, this, &FeedReader::refresh);
}

FeedReader::~FeedReader()
{
    for (const QPointer<QNetworkReply>& r : activeReplies)
    {
        if (r) r->abort();
    }
    activeReplies.clear();
}

void FeedReader::setUrls(const QStringList& newUrls)
{
    QStringList cleaned;
    for (const QString& raw : newUrls)
    {
        const QString u = raw.trimmed();
        if (isSafeHttpUrl(u) && !cleaned.contains(u))
        {
            cleaned.append(u);
        }
    }
    if (feedUrls == cleaned)
    {
        return;
    }
    feedUrls = cleaned;
    emit urlsChanged();
    if (isActive)
    {
        refresh();
    }
}

void FeedReader::setActive(bool value)
{
    if (isActive == value)
    {
        return;
    }
    isActive = value;
    if (isActive)
    {
        refresh();
        refreshTimer.start();
    }
    else
    {
        refreshTimer.stop();
    }
    emit activeChanged();
}

void FeedReader::startSafeFeedGet(const QUrl& url, const QString& originalUrlStr, int thisBatch, int redirectsLeft)
{
    if (!isSafeHttpUrl(url.toString(QUrl::FullyEncoded)))
    {
        if (thisBatch == batchId)
        {
            --pendingRequests;
            if (pendingRequests <= 0) finalizeBatch();
        }
        return;
    }

    UrlSafety::validateHostPublicAsync(
        url.host(), this,
        [this, url, originalUrlStr, thisBatch, redirectsLeft](bool hostOk, const QString&) {
            if (thisBatch != batchId)
            {
                return;
            }
            if (!hostOk)
            {
                --pendingRequests;
                if (pendingRequests <= 0) finalizeBatch();
                return;
            }

            QNetworkRequest req{url};
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
            req.setTransferTimeout(kRequestTimeoutMs);
            req.setRawHeader("User-Agent", "Mavernix-Shell/0.8");
            QNetworkReply* reply = manager.get(req);
            activeReplies.append(reply);

            auto* wallTimer = new QTimer(reply);
            wallTimer->setSingleShot(true);
            auto bodyBuf = std::make_shared<QByteArray>();
            auto tooLarge = std::make_shared<bool>(false);
            connect(wallTimer, &QTimer::timeout, reply, &QNetworkReply::abort);
            wallTimer->start(kHardWallTimeoutMs);

            connect(reply, &QNetworkReply::readyRead, this, [reply, bodyBuf, tooLarge]() {
                if (*tooLarge)
                {
                    return;
                }
                const QVariant lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
                if (lenVar.isValid() && lenVar.toLongLong() > kMaxFeedBytes)
                {
                    *tooLarge = true;
                    bodyBuf->clear();
                    reply->abort();
                    return;
                }
                const QByteArray chunk = reply->readAll();
                if (bodyBuf->size() + chunk.size() > kMaxFeedBytes)
                {
                    *tooLarge = true;
                    bodyBuf->clear();
                    reply->abort();
                    return;
                }
                bodyBuf->append(chunk);
            });
            connect(reply, &QNetworkReply::finished, this,
                    [this, reply, wallTimer, url, originalUrlStr, thisBatch, redirectsLeft, bodyBuf, tooLarge]() {
                        wallTimer->stop();
                        activeReplies.removeAll(QPointer<QNetworkReply>(reply));
                        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                        const QVariant locVar = reply->header(QNetworkRequest::LocationHeader);
                        if (!*tooLarge)
                        {
                            const QByteArray tail = reply->readAll();
                            if (bodyBuf->size() + tail.size() > kMaxFeedBytes)
                            {
                                *tooLarge = true;
                                bodyBuf->clear();
                            }
                            else
                            {
                                bodyBuf->append(tail);
                            }
                        }
                        const bool ok = !*tooLarge && (reply->error() == QNetworkReply::NoError);
                        reply->deleteLater();
                        if (thisBatch != batchId)
                        {
                            return;
                        }
                        if ((httpStatus == 301 || httpStatus == 302 || httpStatus == 303 ||
                             httpStatus == 307 || httpStatus == 308) && locVar.isValid())
                        {
                            if (redirectsLeft > 0)
                            {
                                const QUrl next = url.resolved(locVar.toUrl());
                                if (isSafeHttpUrl(next.toString(QUrl::FullyEncoded)))
                                {
                                    startSafeFeedGet(next, originalUrlStr, thisBatch, redirectsLeft - 1);
                                    return;
                                }
                            }
                            --pendingRequests;
                            if (pendingRequests <= 0) finalizeBatch();
                            return;
                        }
                        if (ok)
                        {
                            ++succeededRequests;
                            const auto parsed =
                                FeedReaderUtil::parseFeedXml(*bodyBuf, sourceFromUrl(originalUrlStr), 12);
                            batchEntries.append(parsed);
                        }
                        --pendingRequests;
                        if (pendingRequests <= 0)
                        {
                            finalizeBatch();
                        }
                    });
        });
}

void FeedReader::refresh()
{
    for (const QPointer<QNetworkReply>& r : activeReplies)
    {
        if (r) r->abort();
    }
    activeReplies.clear();

    if (feedUrls.isEmpty())
    {
        feedItems.clear();
        lastError.clear();
        isLoading = false;
        emit loadingChanged();
        emit errorChanged();
        emit itemsChanged();
        return;
    }

    ++batchId;
    const int thisBatch = batchId;
    pendingRequests = feedUrls.size();
    succeededRequests = 0;
    batchEntries.clear();
    isLoading = true;
    lastError.clear();
    emit loadingChanged();
    emit errorChanged();

    for (const QString& urlStr : feedUrls)
    {
        startSafeFeedGet(QUrl(urlStr), urlStr, thisBatch, kMaxRedirects);
    }
}

void FeedReader::finalizeBatch()
{
    isLoading = false;
    emit loadingChanged();

    if (succeededRequests == 0 && !feedUrls.isEmpty())
    {
        lastError = QStringLiteral("Offline");
        emit errorChanged();
        return;
    }

    // Deduplicate by link (fallback title).
    QSet<QString> seen;
    QList<FeedReaderUtil::FeedEntry> unique;
    for (const auto& entry : batchEntries)
    {
        const QString key = entry.link.isEmpty() ? entry.title : entry.link;
        if (!seen.contains(key))
        {
            seen.insert(key);
            unique.append(entry);
        }
    }

    std::sort(unique.begin(), unique.end(), [](const auto& a, const auto& b) {
        if (a.timestamp != b.timestamp)
        {
            return a.timestamp > b.timestamp;
        }
        return a.title.localeAwareCompare(b.title) < 0;
    });

    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
    QVariantList result;
    const int limit = std::min<int>(kMaxCombinedItems, unique.size());
    result.reserve(limit);
    for (int i = 0; i < limit; ++i)
    {
        const auto& e = unique[i];
        QVariantMap m;
        m.insert(QStringLiteral("title"), e.title);
        m.insert(QStringLiteral("link"), e.link);
        m.insert(QStringLiteral("audioUrl"), e.audioUrl);
        m.insert(QStringLiteral("imageUrl"), e.imageUrl);
        m.insert(QStringLiteral("duration"), e.duration);
        m.insert(QStringLiteral("source"), e.source);
        m.insert(QStringLiteral("summary"), e.summary);
        m.insert(QStringLiteral("timestamp"), e.timestamp);
        m.insert(QStringLiteral("ageLabel"), FeedReaderUtil::formatAge(e.timestamp, nowSecs));
        result.append(m);
    }

    feedItems = result;
    emit itemsChanged();
}

// RSS 2.0 / Atom / Podcast feed fetcher and XML parser for News and Podcasts widgets.

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

namespace FeedReaderUtil
{

struct FeedEntry
{
    QString title;
    QString link;
    QString audioUrl;
    QString imageUrl;
    QString duration;
    QString source;
    QString summary;
    qint64 timestamp = 0;
    QString ageLabel;
};

QList<FeedEntry> parseFeedXml(const QByteArray& xml, const QString& fallbackSource, int maxItems = 15);
QString formatAge(qint64 timestampSecs, qint64 nowSecs);
QString stripHtml(const QString& raw);

} // namespace FeedReaderUtil

class FeedReader : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList urls READ urls WRITE setUrls NOTIFY urlsChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)

  public:
    explicit FeedReader(QObject* parent = nullptr);
    ~FeedReader() override;

    QStringList urls() const { return feedUrls; }
    void setUrls(const QStringList& newUrls);

    bool active() const { return isActive; }
    void setActive(bool value);

    bool loading() const { return isLoading; }
    QString error() const { return lastError; }
    QVariantList items() const { return feedItems; }

    Q_INVOKABLE void refresh();

  signals:
    void urlsChanged();
    void activeChanged();
    void loadingChanged();
    void errorChanged();
    void itemsChanged();

  private:
    void finalizeBatch();
    void startSafeFeedGet(const QUrl& url, const QString& originalUrlStr, int thisBatch, int redirectsLeft);
    QString artworkCachePathForUrl(const QString& url) const;
    QString ensureLocalArtworkUrl(const QString& remoteUrl);
    void pruneArtworkCacheIfNeeded() const;
    void fetchSafeArtwork(const QString& originalUrl, const QUrl& fetchUrl, int redirectsLeft);

    QStringList feedUrls;
    bool isActive = false;
    bool isLoading = false;
    QString lastError;
    QVariantList feedItems;

    QString artworkCacheDir;
    QHash<QString, QString> artworkLocalUrls;
    QSet<QString> artworkInFlight;
    QSet<QString> artworkFailed;
    int artworkWritesSincePrune = 0;

    QNetworkAccessManager manager;
    QList<QPointer<QNetworkReply>> activeReplies;
    QTimer refreshTimer;
    int batchId = 0;
    int pendingRequests = 0;
    int succeededRequests = 0;
    QList<FeedReaderUtil::FeedEntry> batchEntries;
};

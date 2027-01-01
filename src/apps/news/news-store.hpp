// Data model, curated multi-country feed catalog, RSS/Atom parser, Reader Mode
// HTML extractor, OPML import/export, local personalization ranker, disk image
// cache, and async fetcher for the native Mavernix News app.

#pragma once

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QQueue>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <functional>

namespace NewsBackend
{

class SafeAudioProxy;

struct NewsCountry
{
    QString code;        // NZ, AU, CA, UK, IE, INTL
    QString name;        // New Zealand, Australia, ...
    QString shortLabel;  // NZ, AU, CA, UK, IE, World
    bool defaultEnabled = false;
};

struct NewsChannel
{
    QString id;
    QString name;
    QString feedUrl;
    QString siteUrl;
    QString countryCode;
    QString topic;       // Top Stories, World, Technology, Business, Science, Sports, Audio
    QColor brandColor;
    bool builtIn = true;
    bool isSports = false;
    bool isAudio = false;
    bool followed = true;
};

struct NewsArticle
{
    QString id;
    QString channelId;
    QString channelName;
    QString countryCode;
    QString topic;
    QString title;
    QString link;
    QString summary;
    QString contentHtml;
    QString author;
    QString imageUrl;
    QString audioUrl;
    QString duration;
    QStringList categories;
    qint64 timestamp = 0;
    bool isTopStory = false;
    QColor brandColor;
};

struct NewsReaderContent
{
    QString articleId;
    QString title;
    QString standfirst;
    QString author;
    QString heroImageUrl;
    QString bodyHtml;
    QString sourceUrl;
    bool likelyTruncatedOrGated = false;
    QString notice;
    qint64 cachedAt = 0;
};

struct SavedStoryRecord
{
    NewsArticle article;
    NewsReaderContent offlineReader;
    qint64 savedAt = 0;
};

struct HistoryRecord
{
    NewsArticle article;
    qint64 readAt = 0;
};

struct NewsFetchError
{
    QString channelId;
    QString channelName;
    QString url;
    int httpStatus = 0;
    QString errorDetail;
    qint64 timestamp = 0;
};

struct NewsNotificationItem
{
    QString articleId;
    QString channelName;
    QString title;
    QString summary;
    QString link;
};

struct NewsState
{
    QSet<QString> enabledCountries;
    QSet<QString> unfollowedChannelIds;
    QSet<QString> extraFollowedChannelIds;
    QVector<NewsChannel> customChannels;
    QSet<QString> blockedChannelIds;
    QSet<QString> blockedTopics;
    QSet<QString> notifyChannelIds;
    QSet<QString> notifiedArticleIds;
    QSet<QString> followedSportsLeagues;
    QHash<QString, int> channelAffinity;
    QHash<QString, int> topicAffinity;
    QVector<SavedStoryRecord> savedStories;
    QVector<HistoryRecord> history;
    int readerFontSize = 16;
    bool readerSerif = true;
    QString readerTheme = QStringLiteral("auto"); // auto, light, sepia, dark
};

// Pure catalog and helper functions (unit-tested without network or GUI).
QVector<NewsCountry> builtInCountries();
QString countryDisplayName(const QString& code);
QString countryShortLabel(const QString& code);
QStringList standardTopics();
QStringList standardSportsLeagues();
bool matchesSportsLeague(const NewsArticle& article, const QString& league);
QVector<NewsNotificationItem> collectNewNotifications(const QVector<NewsArticle>& articles,
    QSet<QString>& notifiedIds, const QSet<QString>& notifyChannelIds,
    bool seedOnly, int maxPerBatch = 3);
bool sendDesktopNotification(const QString& title, const QString& body);
QVector<NewsChannel> builtInChannels();
NewsState defaultState();

bool isSafeHttpUrl(const QString& raw);
QString stripHtml(const QString& raw);
QString formatAge(qint64 timestampSecs, qint64 nowSecs);
QString stableArticleId(const QString& channelId, const QString& link, const QString& title);
QString normalizeArticleLink(const QString& raw);

QVector<NewsArticle> parseFeedXml(const QByteArray& xml, const NewsChannel& channel, int maxItems = 30);
QString extractOgImageUrl(const QByteArray& html, const QUrl& baseUrl);
NewsReaderContent extractReaderArticle(const QByteArray& html, const QUrl& baseUrl,
    const QString& articleId, const QString& fallbackTitle,
    const QString& fallbackSummary, const QString& fallbackImage);

QVector<NewsArticle> rankArticlesForYou(const QVector<NewsArticle>& articles,
    const NewsState& state, qint64 nowSecs);

QVector<NewsChannel> importOpml(const QByteArray& xml);
QByteArray exportOpml(const QVector<NewsChannel>& channels);

QString serializeErrorsReport(const QVector<NewsFetchError>& errors);

class NewsStore : public QObject
{
    Q_OBJECT

  public:
    explicit NewsStore(const QString& dataDir = QString(), const QString& cacheDir = QString(),
        QObject* parent = nullptr);

    QString dataDirectory() const { return m_dataDir; }
    QString cacheDirectory() const { return m_cacheDir; }
    QString stateFilePath() const;

    const NewsState& state() const { return m_state; }
    QVector<NewsChannel> allChannels() const;
    QVector<NewsChannel> activeNewsChannels() const;
    QVector<NewsChannel> activeAudioChannels() const;
    bool isChannelFollowed(const NewsChannel& channel) const;
    bool isCountryEnabled(const QString& code) const;
    QStringList enabledCountryCodesOrdered() const;

    const QVector<NewsArticle>& articles() const { return m_articles; }
    QVector<NewsArticle> audioEpisodes() const;
    QVector<NewsArticle> sportsArticles() const;
    const QVector<NewsFetchError>& lastErrors() const { return m_lastErrors; }
    bool isRefreshing() const { return m_refreshing; }

    // Persistence
    bool loadState();
    bool saveState() const;

    // Country / channel / preference mutations
    void setCountryEnabled(const QString& code, bool enabled);
    void setChannelFollowed(const QString& channelId, bool followed);
    void setChannelBlocked(const QString& channelId, bool blocked);
    void setTopicBlocked(const QString& topic, bool blocked);
    void setChannelNotifyEnabled(const QString& channelId, bool enabled);
    bool isChannelNotifyEnabled(const QString& channelId) const;
    void setSportsLeagueFollowed(const QString& league, bool followed);
    bool isSportsLeagueFollowed(const QString& league) const;
    bool addCustomChannel(const QString& name, const QString& feedUrl,
        const QString& countryCode, const QString& topic, QString* errorOut = nullptr);
    bool removeCustomChannel(const QString& channelId);
    int importOpmlChannels(const QByteArray& xml, QString* errorOut = nullptr);
    void adjustAffinity(const QString& channelId, const QString& topic, int delta);
    void resetPersonalization();

    // Saved stories & reading history
    bool isSaved(const QString& articleId) const;
    void saveStory(const NewsArticle& article, const NewsReaderContent& reader = NewsReaderContent());
    void removeSavedStory(const QString& articleId);
    void updateSavedOfflineReader(const QString& articleId, const NewsReaderContent& reader);
    void recordHistory(const NewsArticle& article);
    void clearHistory();
    bool findSavedReader(const QString& articleId, NewsReaderContent* out) const;

    // Reader preferences
    void setReaderPrefs(int fontSize, bool serif, const QString& theme);

    // Network fetching
    void refreshAll();
    void retryFailed();
    void requestReaderArticle(const NewsArticle& article, bool forceNetwork = false);
    void resolvePublicMediaUrl(const QUrl& url,
                               std::function<void(const QUrl& resolvedUrl, const QString& err)> done);
    QUrl createAudioProxyUrl(const QUrl& remoteUrl);
    void stopAudioProxy();

    // Thumbnail cache
    QPixmap cachedThumbnail(const QString& url) const;
    void requestThumbnail(const QString& url);
    void clearErrors();

  signals:
    void stateChanged();
    void refreshStarted();
    void refreshFinished(int articleCount, const QVector<NewsBackend::NewsFetchError>& errors);
    void thumbnailReady(const QString& url);
    void articleImageDiscovered(const QString& articleId, const QString& imageUrl);
    void readerReady(const QString& articleId, const NewsBackend::NewsReaderContent& content);
    void readerFailed(const QString& articleId, const NewsBackend::NewsFetchError& error);
    void newNotificationsReady(const QVector<NewsBackend::NewsNotificationItem>& items);

  private:
    void fetchChannels(const QVector<NewsChannel>& channels, bool replaceExisting);
    void finishRefreshBatch();
    void scheduleOgImageDiscovery();
    void pumpOgImageQueue();
    void pumpThumbnailQueue();
    void pruneThumbDiskCacheIfNeeded() const;
    void startSafeGet(const QUrl& url, qint64 maxBytes, int timeoutMs, int maxRedirects,
                      QList<QPointer<QNetworkReply>>* trackList,
                      std::function<void(bool ok, int httpStatus, const QUrl& finalUrl,
                                         const QByteArray& body, const QString& err)> done);
    QString diskCachePathForUrl(const QString& url) const;
    void pruneChannelArticles(const QString& channelId);

    QString m_dataDir;
    QString m_cacheDir;
    NewsState m_state;
    QVector<NewsArticle> m_articles;
    QVector<NewsArticle> m_audioEpisodes;
    QHash<QString, QVector<NewsArticle>> m_articlesByChannel;
    QVector<NewsFetchError> m_lastErrors;

    QNetworkAccessManager m_net;
    SafeAudioProxy* m_audioProxy = nullptr;
    QList<QPointer<QNetworkReply>> m_activeFeedReplies;
    QList<QPointer<QNetworkReply>> m_activeReaderReplies;
    bool m_refreshing = false;
    bool m_hasCompletedInitialRefresh = false;
    int m_refreshBatchId = 0;
    int m_pendingFeeds = 0;

    // Thumbnail download queue
    mutable QHash<QString, QPixmap> m_thumbMemory;
    mutable QStringList m_thumbMemoryOrder;
    mutable int m_thumbWritesSincePrune = 0;
    QSet<QString> m_thumbFailed;
    QSet<QString> m_thumbInFlight;
    QQueue<QString> m_thumbQueue;

    // og:image fallback discovery
    QSet<QString> m_ogAttemptedIds;
    int m_ogInFlight = 0;
    QQueue<NewsArticle> m_ogQueue;
};

} // namespace NewsBackend

Q_DECLARE_METATYPE(NewsBackend::NewsFetchError)
Q_DECLARE_METATYPE(NewsBackend::NewsReaderContent)
Q_DECLARE_METATYPE(NewsBackend::NewsNotificationItem)

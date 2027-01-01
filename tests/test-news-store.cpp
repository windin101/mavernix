// Unit tests for NewsBackend pure parsers, multi-country catalog, Reader Mode
// extractor, personalization ranker, state persistence, and OPML round-trip.

#include "news-store.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace NewsBackend;

class TestNewsStore : public QObject
{
    Q_OBJECT

  private slots:
    void testUrlValidation();
    void testCountryCatalogAndDefaults();
    void testParseRssAndBestImageSelection();
    void testParseAtomFeed();
    void testExtractOgImageUrl();
    void testExtractReaderArticleCleanAndGated();
    void testRankArticlesDiversityAndBlocking();
    void testStatePersistenceAndOfflineSaved();
    void testOpmlExportImportRoundTrip();
    void testPodcastParsingAndChannelArtwork();
    void testSportsLeagueFiltering();
    void testNotificationCollectionAndSeeding();
    void testPhase50dHardening();
};

void TestNewsStore::testUrlValidation()
{
    QVERIFY(isSafeHttpUrl(QStringLiteral("https://www.rnz.co.nz/rss/national.xml")));
    QVERIFY(isSafeHttpUrl(QStringLiteral("http://example.com/feed")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("javascript:alert(1)")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("file:///etc/passwd")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("https://example.com/bad url")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("https://example.com/\nfoo")));
    QVERIFY(!isSafeHttpUrl(QString()));
}

void TestNewsStore::testCountryCatalogAndDefaults()
{
    const QVector<NewsCountry> countries = builtInCountries();
    QSet<QString> codes;
    for (const NewsCountry& c : countries)
    {
        codes.insert(c.code);
    }
    QVERIFY(codes.contains(QStringLiteral("NZ")));
    QVERIFY(codes.contains(QStringLiteral("AU")));
    QVERIFY(codes.contains(QStringLiteral("CA")));
    QVERIFY(codes.contains(QStringLiteral("UK")));
    QVERIFY(codes.contains(QStringLiteral("IE")));
    QVERIFY(codes.contains(QStringLiteral("INTL")));

    const NewsState def = defaultState();
    QVERIFY(def.enabledCountries.contains(QStringLiteral("NZ")));
    QVERIFY(def.enabledCountries.contains(QStringLiteral("INTL")));
    QVERIFY(!def.enabledCountries.contains(QStringLiteral("CA")));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    NewsStore store(dir.path() + QStringLiteral("/data"), dir.path() + QStringLiteral("/cache"));

    // Enabling Canada & Ireland pulls in CBC / Global News / TheJournal.ie / Irish Times.
    store.setCountryEnabled(QStringLiteral("CA"), true);
    store.setCountryEnabled(QStringLiteral("IE"), true);
    store.setCountryEnabled(QStringLiteral("AU"), true);
    store.setCountryEnabled(QStringLiteral("UK"), true);

    QSet<QString> activeCountries;
    for (const NewsChannel& ch : store.activeNewsChannels())
    {
        activeCountries.insert(ch.countryCode);
        QVERIFY(!ch.isAudio);
        QVERIFY(isSafeHttpUrl(ch.feedUrl));
    }
    QVERIFY(activeCountries.contains(QStringLiteral("NZ")));
    QVERIFY(activeCountries.contains(QStringLiteral("AU")));
    QVERIFY(activeCountries.contains(QStringLiteral("CA")));
    QVERIFY(activeCountries.contains(QStringLiteral("UK")));
    QVERIFY(activeCountries.contains(QStringLiteral("IE")));
    QVERIFY(activeCountries.contains(QStringLiteral("INTL")));
}

void TestNewsStore::testParseRssAndBestImageSelection()
{
    const QByteArray xml =
        QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                          "<rss version=\"2.0\" xmlns:media=\"http://search.yahoo.com/mrss/\" "
                          "xmlns:content=\"http://purl.org/rss/1.0/modules/content/\" "
                          "xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
                          "<channel><title>Test NZ</title>"
                          "<item>"
                          "<title>Auckland harbour &amp; bridge update</title>"
                          "<link>https://example.co.nz/story/1?utm_source=rss</link>"
                          "<description>&lt;p&gt;Commuters face changes.&lt;/p&gt;</description>"
                          "<content:encoded>&lt;p&gt;Full body paragraph here.&lt;/p&gt;</content:encoded>"
                          "<dc:creator>Jane Doe</dc:creator>"
                          "<pubDate>Fri, 01 Jan 2027 06:00:00 +0000</pubDate>"
                          "<media:content url=\"https://img.example.co.nz/small.jpg\" width=\"140\" />"
                          "<media:content url=\"https://img.example.co.nz/large.jpg\" width=\"960\" />"
                          "<media:thumbnail url=\"https://img.example.co.nz/thumb.jpg\" width=\"240\" />"
                          "<category>Transport</category>"
                          "</item>"
                          "</channel></rss>");

    NewsChannel ch;
    ch.id = QStringLiteral("nz-test");
    ch.name = QStringLiteral("Test NZ");
    ch.countryCode = QStringLiteral("NZ");
    ch.topic = QStringLiteral("Top Stories");

    const QVector<NewsArticle> items = parseFeedXml(xml, ch, 10);
    QCOMPARE(items.size(), 1);
    QCOMPARE(items[0].title, QStringLiteral("Auckland harbour & bridge update"));
    QCOMPARE(items[0].summary, QStringLiteral("Commuters face changes."));
    QCOMPARE(items[0].author, QStringLiteral("Jane Doe"));
    QCOMPARE(items[0].imageUrl, QStringLiteral("https://img.example.co.nz/large.jpg"));
    QVERIFY(items[0].contentHtml.contains(QStringLiteral("Full body paragraph here.")));
    QVERIFY(items[0].timestamp > 0);
    QVERIFY(items[0].isTopStory);
    QCOMPARE(items[0].categories, QStringList({QStringLiteral("Transport")}));
}

void TestNewsStore::testParseAtomFeed()
{
    const QByteArray xml =
        QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                          "<feed xmlns=\"http://www.w3.org/2005/Atom\">"
                          "<title>Atom Feed</title>"
                          "<entry>"
                          "<title>Quantum battery milestone</title>"
                          "<link rel=\"alternate\" href=\"https://example.org/quantum\" />"
                          "<updated>2027-01-01T05:30:00Z</updated>"
                          "<author><name>Alex Smith</name></author>"
                          "<summary>Researchers hit a new efficiency mark.</summary>"
                          "<content type=\"html\">&lt;p&gt;Extended details.&lt;/p&gt;&lt;img src=\"https://img.example.org/q.jpg\"/&gt;</content>"
                          "</entry>"
                          "</feed>");

    NewsChannel ch;
    ch.id = QStringLiteral("intl-atom");
    ch.name = QStringLiteral("Atom Test");
    ch.countryCode = QStringLiteral("INTL");
    ch.topic = QStringLiteral("Science");

    const QVector<NewsArticle> items = parseFeedXml(xml, ch, 10);
    QCOMPARE(items.size(), 1);
    QCOMPARE(items[0].title, QStringLiteral("Quantum battery milestone"));
    QCOMPARE(items[0].link, QStringLiteral("https://example.org/quantum"));
    QCOMPARE(items[0].author, QStringLiteral("Alex Smith"));
    QCOMPARE(items[0].imageUrl, QStringLiteral("https://img.example.org/q.jpg"));
    QVERIFY(!items[0].isTopStory);
}

void TestNewsStore::testExtractOgImageUrl()
{
    const QByteArray html =
        QByteArrayLiteral("<html><head>"
                          "<meta property=\"og:image\" content=\"/media/hero.jpg?w=1200&amp;q=80\" />"
                          "</head><body></body></html>");
    const QString url = extractOgImageUrl(html, QUrl(QStringLiteral("https://www.rnz.co.nz/news/123")));
    QCOMPARE(url, QStringLiteral("https://www.rnz.co.nz/media/hero.jpg?w=1200&q=80"));

    const QByteArray badHtml =
        QByteArrayLiteral("<html><head><meta property=\"og:image\" content=\"javascript:alert(1)\" /></head></html>");
    QVERIFY(extractOgImageUrl(badHtml, QUrl(QStringLiteral("https://example.com"))).isEmpty());
}

void TestNewsStore::testExtractReaderArticleCleanAndGated()
{
    const QByteArray goodHtml =
        QByteArrayLiteral("<html><head><title>Ignored Title</title>"
                          "<meta property=\"og:title\" content=\"Clean Article Title\" />"
                          "<meta name=\"author\" content=\"Sam Reporter\" />"
                          "<meta property=\"og:image\" content=\"https://cdn.example.com/photo.jpg\" />"
                          "</head><body>"
                          "<nav><a href=\"/\">Home Menu</a></nav>"
                          "<script>var evil = 1;</script>"
                          "<article>"
                          "<p>This is the opening paragraph of a real news report with plenty of factual context to pass the minimum length threshold cleanly.</p>"
                          "<p>A second paragraph adds further details about the regional announcement, infrastructure timelines, and expected community impact over the coming months.</p>"
                          "<h2>Key Details</h2>"
                          "<p>Read the <a href=\"https://example.com/report\">official summary</a> for full figures, and note that this third paragraph brings the total body well above two hundred and twenty characters.</p>"
                          "</article>"
                          "<footer>Copyright Example</footer>"
                          "</body></html>");

    const NewsReaderContent ok = extractReaderArticle(
        goodHtml, QUrl(QStringLiteral("https://example.com/story")),
        QStringLiteral("art1"), QString(), QString(), QString());
    QCOMPARE(ok.title, QStringLiteral("Clean Article Title"));
    QCOMPARE(ok.author, QStringLiteral("Sam Reporter"));
    QCOMPARE(ok.heroImageUrl, QStringLiteral("https://cdn.example.com/photo.jpg"));
    QVERIFY(!ok.likelyTruncatedOrGated);
    QVERIFY(ok.bodyHtml.contains(QStringLiteral("opening paragraph")));
    QVERIFY(!ok.bodyHtml.contains(QStringLiteral("Home Menu")));
    QVERIFY(!ok.bodyHtml.contains(QStringLiteral("var evil")));
    QVERIFY(ok.bodyHtml.contains(QStringLiteral("href=\"https://example.com/report\"")));

    const QByteArray gatedHtml =
        QByteArrayLiteral("<html><body><p>Please enable JavaScript and subscribe to continue reading.</p></body></html>");
    const NewsReaderContent gated = extractReaderArticle(
        gatedHtml, QUrl(QStringLiteral("https://example.com/gated")),
        QStringLiteral("art2"), QStringLiteral("Gated Story"), QStringLiteral("Short RSS summary."), QString());
    QVERIFY(gated.likelyTruncatedOrGated);
    QVERIFY(!gated.notice.isEmpty());
    QVERIFY(gated.bodyHtml.contains(QStringLiteral("Short RSS summary.")));
}

void TestNewsStore::testRankArticlesDiversityAndBlocking()
{
    const qint64 now = 1800000000;
    NewsState st = defaultState();
    st.blockedChannelIds.insert(QStringLiteral("ch-blocked"));
    st.channelAffinity.insert(QStringLiteral("ch-boost"), 5);

    auto mk = [&](const QString& id, const QString& ch, const QString& title, const QString& link, qint64 ts) {
        NewsArticle a;
        a.id = id;
        a.channelId = ch;
        a.topic = QStringLiteral("World");
        a.title = title;
        a.link = link;
        a.timestamp = ts;
        return a;
    };

    const QVector<NewsArticle> input = {
        mk(QStringLiteral("1"), QStringLiteral("ch-a"), QStringLiteral("A1"), QStringLiteral("https://a.test/1"), now - 60),
        mk(QStringLiteral("2"), QStringLiteral("ch-a"), QStringLiteral("A2"), QStringLiteral("https://a.test/2"), now - 65),
        mk(QStringLiteral("3"), QStringLiteral("ch-a"), QStringLiteral("A1 dup"), QStringLiteral("https://a.test/1?utm_source=x"), now - 70),
        mk(QStringLiteral("4"), QStringLiteral("ch-b"), QStringLiteral("B1"), QStringLiteral("https://b.test/1"), now - 120),
        mk(QStringLiteral("5"), QStringLiteral("ch-blocked"), QStringLiteral("Blocked"), QStringLiteral("https://blk.test/1"), now - 10),
        mk(QStringLiteral("6"), QStringLiteral("ch-boost"), QStringLiteral("Boosted"), QStringLiteral("https://boost.test/1"), now - 600),
    };

    const QVector<NewsArticle> ranked = rankArticlesForYou(input, st, now);
    // Blocked and duplicate UTM link removed -> 4 unique articles.
    QCOMPARE(ranked.size(), 4);
    QCOMPARE(ranked[0].id, QStringLiteral("6"));
    // Diversity ensures ch-b appears before the second ch-a story if scores are close.
    bool sawB = false;
    bool sawA2 = false;
    for (const auto& a : ranked)
    {
        QVERIFY(a.channelId != QStringLiteral("ch-blocked"));
        if (a.id == QStringLiteral("4")) sawB = true;
        if (a.id == QStringLiteral("2")) sawA2 = true;
    }
    QVERIFY(sawB && sawA2);
}

void TestNewsStore::testStatePersistenceAndOfflineSaved()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.path() + QStringLiteral("/data");
    const QString cacheDir = dir.path() + QStringLiteral("/cache");

    {
        NewsStore s1(dataDir, cacheDir);
        s1.setCountryEnabled(QStringLiteral("CA"), true);
        s1.setCountryEnabled(QStringLiteral("IE"), true);
        QString err;
        QVERIFY(s1.addCustomChannel(QStringLiteral("Custom Feed"), QStringLiteral("https://custom.example/rss.xml"),
            QStringLiteral("NZ"), QStringLiteral("Technology"), &err));
        QVERIFY(err.isEmpty());

        NewsArticle art;
        art.id = QStringLiteral("saved-1");
        art.channelId = QStringLiteral("nz-stuff");
        art.channelName = QStringLiteral("Stuff NZ");
        art.title = QStringLiteral("Saved Offline Story");
        art.link = QStringLiteral("https://www.stuff.co.nz/saved-1");
        NewsReaderContent r;
        r.articleId = art.id;
        r.bodyHtml = QStringLiteral("<p>Offline cached body.</p>");
        s1.saveStory(art, r);
        s1.recordHistory(art);
        s1.setReaderPrefs(19, false, QStringLiteral("sepia"));
        s1.setChannelNotifyEnabled(QStringLiteral("nz-stuff"), true);
        s1.setSportsLeagueFollowed(QStringLiteral("Rugby"), true);
        s1.setSportsLeagueFollowed(QStringLiteral("F1"), true);
    }

    const QFileInfo fi(dataDir + QStringLiteral("/state.json"));
    QVERIFY(fi.exists());
    QVERIFY(!(fi.permissions() & QFileDevice::ReadOther));

    NewsStore s2(dataDir, cacheDir);
    QVERIFY(s2.isCountryEnabled(QStringLiteral("CA")));
    QVERIFY(s2.isCountryEnabled(QStringLiteral("IE")));
    QVERIFY(s2.isSaved(QStringLiteral("saved-1")));
    NewsReaderContent loaded;
    QVERIFY(s2.findSavedReader(QStringLiteral("saved-1"), &loaded));
    QCOMPARE(loaded.bodyHtml, QStringLiteral("<p>Offline cached body.</p>"));
    QCOMPARE(s2.state().history.size(), 1);
    QCOMPARE(s2.state().readerFontSize, 19);
    QVERIFY(!s2.state().readerSerif);
    QCOMPARE(s2.state().readerTheme, QStringLiteral("sepia"));
    QCOMPARE(s2.state().customChannels.size(), 1);
    QVERIFY(s2.isChannelNotifyEnabled(QStringLiteral("nz-stuff")));
    QVERIFY(s2.isSportsLeagueFollowed(QStringLiteral("Rugby")));
    QVERIFY(s2.isSportsLeagueFollowed(QStringLiteral("F1")));
}

void TestNewsStore::testOpmlExportImportRoundTrip()
{
    NewsChannel ch;
    ch.id = QStringLiteral("ie-1");
    ch.name = QStringLiteral("Irish Example");
    ch.feedUrl = QStringLiteral("https://irish.example/rss.xml");
    ch.siteUrl = QStringLiteral("https://irish.example");
    ch.countryCode = QStringLiteral("IE");
    ch.topic = QStringLiteral("World");

    const QByteArray opml = exportOpml({ch});
    const QVector<NewsChannel> parsed = importOpml(opml);
    QCOMPARE(parsed.size(), 1);
    QCOMPARE(parsed[0].name, QStringLiteral("Irish Example"));
    QCOMPARE(parsed[0].feedUrl, QStringLiteral("https://irish.example/rss.xml"));
    QCOMPARE(parsed[0].countryCode, QStringLiteral("IE"));
}

void TestNewsStore::testPodcastParsingAndChannelArtwork()
{
    const QByteArray xml =
        QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                          "<rss version=\"2.0\" xmlns:itunes=\"http://www.itunes.com/dtds/podcast-1.0.dtd\">"
                          "<channel>"
                          "<title>Daily Briefing</title>"
                          "<itunes:image href=\"https://cdn.example.nz/show-cover.jpg\" />"
                          "<item>"
                          "<title>Evening Edition</title>"
                          "<link>https://example.nz/ep/1</link>"
                          "<description>Headlines from today.</description>"
                          "<enclosure url=\"https://cdn.example.nz/ep1.mp3\" type=\"audio/mpeg\" length=\"12345\" />"
                          "<itunes:duration>14:32</itunes:duration>"
                          "<pubDate>Fri, 01 Jan 2027 06:00:00 +0000</pubDate>"
                          "</item>"
                          "</channel></rss>");

    NewsChannel ch;
    ch.id = QStringLiteral("nz-pod");
    ch.name = QStringLiteral("Daily Briefing");
    ch.countryCode = QStringLiteral("NZ");
    ch.topic = QStringLiteral("Audio");
    ch.isAudio = true;

    const QVector<NewsArticle> eps = parseFeedXml(xml, ch, 10);
    QCOMPARE(eps.size(), 1);
    QCOMPARE(eps[0].audioUrl, QStringLiteral("https://cdn.example.nz/ep1.mp3"));
    QCOMPARE(eps[0].duration, QStringLiteral("14:32"));
    QCOMPARE(eps[0].imageUrl, QStringLiteral("https://cdn.example.nz/show-cover.jpg"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    NewsStore store(dir.path() + QStringLiteral("/d"), dir.path() + QStringLiteral("/c"));
    const QVector<NewsChannel> audioCh = store.activeAudioChannels();
    QVERIFY(audioCh.size() >= 3);
    for (const NewsChannel& c : audioCh)
    {
        QVERIFY(c.isAudio);
        QVERIFY(isSafeHttpUrl(c.feedUrl));
    }
}

void TestNewsStore::testSportsLeagueFiltering()
{
    NewsArticle rugby;
    rugby.title = QStringLiteral("All Blacks announce squad ahead of Eden Park test");
    NewsArticle cricket;
    cricket.title = QStringLiteral("Black Caps chase down target in ODI thriller");
    NewsArticle f1;
    f1.title = QStringLiteral("Verstappen takes pole at Melbourne Grand Prix");
    NewsArticle football;
    football.title = QStringLiteral("Premier League title race heats up");
    NewsArticle leagueOnly;
    leagueOnly.title = QStringLiteral("Warriors sign new halfback in rugby league deal");

    QVERIFY(matchesSportsLeague(rugby, QStringLiteral("Rugby")));
    QVERIFY(!matchesSportsLeague(rugby, QStringLiteral("Cricket")));
    QVERIFY(matchesSportsLeague(cricket, QStringLiteral("Cricket")));
    QVERIFY(matchesSportsLeague(f1, QStringLiteral("F1")));
    QVERIFY(matchesSportsLeague(football, QStringLiteral("Football")));
    QVERIFY(matchesSportsLeague(leagueOnly, QStringLiteral("NRL")));
    QVERIFY(!matchesSportsLeague(leagueOnly, QStringLiteral("Rugby")));
}

void TestNewsStore::testNotificationCollectionAndSeeding()
{
    auto mk = [](const QString& id, const QString& ch, const QString& title, qint64 ts) {
        NewsArticle a;
        a.id = id;
        a.channelId = ch;
        a.channelName = ch;
        a.title = title;
        a.timestamp = ts;
        return a;
    };

    const QVector<NewsArticle> batch1 = {
        mk(QStringLiteral("a1"), QStringLiteral("nz-stuff"), QStringLiteral("Old story"), 100),
        mk(QStringLiteral("a2"), QStringLiteral("uk-bbc"), QStringLiteral("Unwatched"), 200),
    };
    QSet<QString> notified;
    const QSet<QString> enabled = {QStringLiteral("nz-stuff")};

    // First refresh seeds silently with zero notifications.
    const QVector<NewsNotificationItem> seeded = collectNewNotifications(batch1, notified, enabled, true, 3);
    QVERIFY(seeded.isEmpty());
    QVERIFY(notified.contains(QStringLiteral("a1")));

    // Second refresh surfaces only unseen items from opted-in channels.
    const QVector<NewsArticle> batch2 = {
        mk(QStringLiteral("a1"), QStringLiteral("nz-stuff"), QStringLiteral("Old story"), 100),
        mk(QStringLiteral("a3"), QStringLiteral("nz-stuff"), QStringLiteral("New 1"), 300),
        mk(QStringLiteral("a4"), QStringLiteral("nz-stuff"), QStringLiteral("New 2"), 350),
        mk(QStringLiteral("a5"), QStringLiteral("nz-stuff"), QStringLiteral("New 3"), 400),
        mk(QStringLiteral("a6"), QStringLiteral("uk-bbc"), QStringLiteral("Ignored"), 500),
    };
    const QVector<NewsNotificationItem> alerts = collectNewNotifications(batch2, notified, enabled, false, 2);
    QCOMPARE(alerts.size(), 2);
    QCOMPARE(alerts[0].articleId, QStringLiteral("a5"));
    QCOMPARE(alerts[1].articleId, QStringLiteral("a4"));

    // Repeating same batch yields zero duplicates.
    const QVector<NewsNotificationItem> repeat = collectNewNotifications(batch2, notified, enabled, false, 2);
    QVERIFY(repeat.isEmpty());
}

void TestNewsStore::testPhase50dHardening()
{
    // SSRF / internal IP / userinfo / single-label host rejections
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://127.0.0.1/rss")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://localhost/rss")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://[::1]/rss")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://[::ffff:127.0.0.1]/rss")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://169.254.169.254/latest/meta-data")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://10.0.0.1/feed")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://192.168.1.1/feed")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://172.16.0.1/feed")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://user@example.com/")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://printer.local/rss")));
    QVERIFY(!isSafeHttpUrl(QStringLiteral("http://intranet/feed")));

    // Entity-encoded and double-encoded HTML stripped cleanly
    const QString cleaned = stripHtml(
        QStringLiteral("&lt;img src=\"file:///etc/passwd\"&gt;News &amp;lt;script&amp;gt;alert(1)&amp;lt;/script&amp;gt;"));
    QVERIFY(!cleaned.contains(QStringLiteral("<img")));
    QVERIFY(!cleaned.contains(QStringLiteral("<script")));
    QVERIFY(!cleaned.contains(QLatin1Char('<')));
    QVERIFY(!cleaned.contains(QLatin1Char('>')));

    // og:title / og:description / author stripped + unclosed tags finish fast (linear scan)
    QByteArray html =
        "<html><head>"
        "<meta property=\"og:title\" content=\"&lt;img src=file:///etc/passwd&gt;Headline\" />"
        "<meta property=\"og:description\" content=\"&lt;b&gt;Lead&lt;/b&gt; text\" />"
        "<meta name=\"author\" content=\"&lt;script&gt;x&lt;/script&gt;Jane\" />"
        "</head><body><article>";
    for (int i = 0; i < 5000; ++i)
    {
        html += "<p>unclosed paragraph ";
    }
    html += "</article></body></html>";
    QElapsedTimer timer;
    timer.start();
    const NewsReaderContent rc = extractReaderArticle(
        html, QUrl(QStringLiteral("https://example.com/story")),
        QStringLiteral("id1"), QStringLiteral("Fallback"), QString(), QString());
    QVERIFY(timer.elapsed() < 2000);
    QVERIFY(!rc.title.contains(QLatin1Char('<')));
    QVERIFY(!rc.standfirst.contains(QLatin1Char('<')));
    QVERIFY(!rc.author.contains(QLatin1Char('<')));

    // Offline saved reader bodyHtml re-sanitized on load from state.json
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.path() + QStringLiteral("/d");
    NewsStore s1(dataDir, dir.path() + QStringLiteral("/c"));
    NewsArticle art;
    art.id = QStringLiteral("saved-evil");
    art.title = QStringLiteral("Saved");
    art.link = QStringLiteral("https://example.com/s");
    NewsReaderContent dirty;
    dirty.articleId = art.id;
    dirty.title = QStringLiteral("<b>Title</b>");
    dirty.sourceUrl = art.link;
    dirty.bodyHtml = QStringLiteral("<p>Hello</p><img src=\"file:///etc/passwd\"/><script>alert(1)</script>");
    s1.saveStory(art, dirty);

    NewsStore s2(dataDir, dir.path() + QStringLiteral("/c"));
    NewsReaderContent loaded;
    QVERIFY(s2.findSavedReader(art.id, &loaded));
    QVERIFY(!loaded.title.contains(QStringLiteral("<b>")));
    QVERIFY(!loaded.bodyHtml.contains(QStringLiteral("<img")));
    QVERIFY(!loaded.bodyHtml.contains(QStringLiteral("<script")));
    QVERIFY(loaded.bodyHtml.contains(QStringLiteral("<p>Hello</p>")));

    // OPML size cap (> 2 MiB) and custom channel cap (200)
    QString err;
    const QByteArray hugeOpml(2 * 1024 * 1024 + 10, ' ');
    QCOMPARE(s2.importOpmlChannels(hugeOpml, &err), 0);
    QVERIFY(!err.isEmpty());

    QByteArray manyOpml = "<?xml version=\"1.0\"?><opml version=\"2.0\"><body>";
    for (int i = 0; i < 230; ++i)
    {
        manyOpml += "<outline type=\"rss\" text=\"F";
        manyOpml += QByteArray::number(i);
        manyOpml += "\" xmlUrl=\"https://feed";
        manyOpml += QByteArray::number(i);
        manyOpml += ".example.com/rss.xml\"/>";
    }
    manyOpml += "</body></opml>";
    err.clear();
    const int added = s2.importOpmlChannels(manyOpml, &err);
    QCOMPARE(added, 200);
    QCOMPARE(s2.state().customChannels.size(), 200);

    // SafeAudioProxy rejects non-public URLs, binds loopback, and rejects wrong token with 403
    QVERIFY(!s2.createAudioProxyUrl(QUrl(QStringLiteral("http://127.0.0.1/a.mp3"))).isValid());
    const QUrl proxyUrl = s2.createAudioProxyUrl(QUrl(QStringLiteral("https://cdn.example.com/ep.mp3")));
    QVERIFY(proxyUrl.isValid());
    QCOMPARE(proxyUrl.scheme(), QStringLiteral("http"));
    QCOMPARE(proxyUrl.host(), QStringLiteral("127.0.0.1"));
    QVERIFY(proxyUrl.path().startsWith(QStringLiteral("/stream/")));

    QTcpSocket client;
    QByteArray resp;
    QObject::connect(&client, &QTcpSocket::connected, &client, [&client]() {
        client.write("GET /stream/wrongtoken HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
    });
    QObject::connect(&client, &QTcpSocket::readyRead, &client, [&client, &resp]() {
        resp.append(client.readAll());
    });
    client.connectToHost(QStringLiteral("127.0.0.1"), static_cast<quint16>(proxyUrl.port()));
    QTRY_VERIFY_WITH_TIMEOUT(resp.contains("\r\n\r\n"), 2000);
    QVERIFY(resp.startsWith("HTTP/1.1 403"));
    s2.stopAudioProxy();
}

QTEST_GUILESS_MAIN(TestNewsStore)
#include "test-news-store.moc"

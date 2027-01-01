// Unit tests for NewsBackend pure parsers, multi-country catalog, Reader Mode
// extractor, personalization ranker, state persistence, and OPML round-trip.

#include "news-store.hpp"

#include <QDateTime>
#include <QFile>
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

QTEST_GUILESS_MAIN(TestNewsStore)
#include "test-news-store.moc"

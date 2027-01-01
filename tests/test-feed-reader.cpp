#include "feed-reader.hpp"

#include <QTest>

class TestFeedReader : public QObject
{
    Q_OBJECT

  private slots:
    void parseRssNews()
    {
        const QByteArray xml(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<rss version=\"2.0\">\n"
            "  <channel>\n"
            "    <title>Test News</title>\n"
            "    <item>\n"
            "      <title>Headline &amp; Details</title>\n"
            "      <link>https://example.com/1</link>\n"
            "      <pubDate>Wed, 30 Dec 2026 06:00:00 +0000</pubDate>\n"
            "      <description><![CDATA[<p>Body <b>summary</b> text.</p>]]></description>\n"
            "    </item>\n"
            "  </channel>\n"
            "</rss>");

        const auto items = FeedReaderUtil::parseFeedXml(xml, QStringLiteral("fallback"));
        QCOMPARE(items.size(), 1);
        QCOMPARE(items[0].source, QStringLiteral("Test News"));
        QCOMPARE(items[0].title, QStringLiteral("Headline & Details"));
        QCOMPARE(items[0].link, QStringLiteral("https://example.com/1"));
        QCOMPARE(items[0].summary, QStringLiteral("Body summary text."));
        QVERIFY(items[0].timestamp > 0);
    }

    void parsePodcastRss()
    {
        const QByteArray xml(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<rss version=\"2.0\" xmlns:itunes=\"http://www.itunes.com/dtds/podcast-1.0.dtd\">\n"
            "  <channel>\n"
            "    <title>Tech Cast</title>\n"
            "    <itunes:image href=\"https://example.com/cover.jpg\"/>\n"
            "    <item>\n"
            "      <title>Episode 42</title>\n"
            "      <link>https://example.com/ep42</link>\n"
            "      <enclosure url=\"https://example.com/ep42.mp3\" type=\"audio/mpeg\" length=\"12345\"/>\n"
            "      <itunes:duration>45:10</itunes:duration>\n"
            "      <pubDate>Tue, 29 Dec 2026 12:00:00 +0000</pubDate>\n"
            "    </item>\n"
            "  </channel>\n"
            "</rss>");

        const auto items = FeedReaderUtil::parseFeedXml(xml, QStringLiteral("fallback"));
        QCOMPARE(items.size(), 1);
        QCOMPARE(items[0].source, QStringLiteral("Tech Cast"));
        QCOMPARE(items[0].imageUrl, QStringLiteral("https://example.com/cover.jpg"));
        QCOMPARE(items[0].audioUrl, QStringLiteral("https://example.com/ep42.mp3"));
        QCOMPARE(items[0].duration, QStringLiteral("45:10"));
    }

    void parseAtomFeed()
    {
        const QByteArray xml(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<feed xmlns=\"http://www.w3.org/2005/Atom\">\n"
            "  <title>Atom Feed</title>\n"
            "  <entry>\n"
            "    <title>Atom Item</title>\n"
            "    <link rel=\"alternate\" href=\"https://example.com/atom1\"/>\n"
            "    <updated>2026-12-30T05:30:00Z</updated>\n"
            "    <summary>Short &lt;em&gt;note&lt;/em&gt;</summary>\n"
            "  </entry>\n"
            "</feed>");

        const auto items = FeedReaderUtil::parseFeedXml(xml, QStringLiteral("fallback"));
        QCOMPARE(items.size(), 1);
        QCOMPARE(items[0].source, QStringLiteral("Atom Feed"));
        QCOMPARE(items[0].title, QStringLiteral("Atom Item"));
        QCOMPARE(items[0].link, QStringLiteral("https://example.com/atom1"));
        QVERIFY(items[0].timestamp > 0);
    }

    void formatAgeCases()
    {
        const qint64 now = 1000000;
        QCOMPARE(FeedReaderUtil::formatAge(now - 20, now), QStringLiteral("now"));
        QCOMPARE(FeedReaderUtil::formatAge(now - 900, now), QStringLiteral("15m"));
        QCOMPARE(FeedReaderUtil::formatAge(now - 10800, now), QStringLiteral("3h"));
        QCOMPARE(FeedReaderUtil::formatAge(now - 172800, now), QStringLiteral("2d"));
        QCOMPARE(FeedReaderUtil::formatAge(0, now), QString());
    }

    void rejectsUnsafeSchemes()
    {
        const QByteArray maliciousXml(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<rss version=\"2.0\" xmlns:itunes=\"http://www.itunes.com/dtds/podcast-1.0.dtd\">\n"
            "  <channel>\n"
            "    <title>Bad Feed</title>\n"
            "    <itunes:image href=\"file:///etc/shadow\"/>\n"
            "    <item>\n"
            "      <title>Bad Item</title>\n"
            "      <link>file:///etc/passwd</link>\n"
            "      <enclosure url=\"javascript:alert(1)\" type=\"audio/mpeg\"/>\n"
            "      <itunes:image href=\"ftp://evil.example/a.png\"/>\n"
            "    </item>\n"
            "  </channel>\n"
            "</rss>");

        const auto items = FeedReaderUtil::parseFeedXml(maliciousXml, QStringLiteral("fallback"));
        QCOMPARE(items.size(), 1);
        QVERIFY(items[0].link.isEmpty());
        QVERIFY(items[0].audioUrl.isEmpty());
        QVERIFY(items[0].imageUrl.isEmpty());

        FeedReader reader;
        reader.setUrls({
            QStringLiteral("file:///etc/passwd"),
            QStringLiteral("javascript:alert(1)"),
            QStringLiteral("http://127.0.0.1/rss"),
            QStringLiteral("http://localhost/rss"),
            QStringLiteral("http://169.254.169.254/latest"),
            QStringLiteral("http://192.168.1.5/feed"),
            QStringLiteral("http://user:pass@example.com/rss"),
            QStringLiteral("https://example.com/bad url"),
            QStringLiteral("https://example.com/feed.xml"),
        });
        QCOMPARE(reader.urls(), QStringList{QStringLiteral("https://example.com/feed.xml")});

        const QByteArray ssrfXml = QByteArrayLiteral(
            "<rss version=\"2.0\" xmlns:itunes=\"http://www.itunes.com/dtds/podcast-1.0.dtd\">\n"
            "  <channel><title>SSRF</title>\n"
            "    <itunes:image href=\"http://127.0.0.1/secret.png\"/>\n"
            "    <item><title>T</title>"
            "      <link>http://192.168.1.1/admin</link>"
            "      <enclosure url=\"http://169.254.169.254/meta\" type=\"audio/mpeg\"/>"
            "    </item></channel></rss>");
        const auto ssrfItems = FeedReaderUtil::parseFeedXml(ssrfXml, QStringLiteral("fallback"));
        QCOMPARE(ssrfItems.size(), 1);
        QVERIFY(ssrfItems[0].link.isEmpty());
        QVERIFY(ssrfItems[0].audioUrl.isEmpty());
        QVERIFY(ssrfItems[0].imageUrl.isEmpty());

        // Safe artwork cache never exposes uncached/non-public remote imageUrl via localImageUrl
        QVERIFY(reader.items().isEmpty());
    }

    void stripHtmlDecodesBeforeStrippingAndNeutralizesDoubleEncoding()
    {
        const QString out = FeedReaderUtil::stripHtml(
            QStringLiteral("&lt;img src=x onerror=alert(1)&gt;Hello &amp;lt;b&amp;gt;world&amp;lt;/b&amp;gt;"));
        QVERIFY(!out.contains(QStringLiteral("<img")));
        QVERIFY(!out.contains(QStringLiteral("<b>")));
        QVERIFY(!out.contains(QLatin1Char('<')));
        QVERIFY(!out.contains(QLatin1Char('>')));
        QCOMPARE(out, QStringLiteral("Hello world"));
    }
};

QTEST_MAIN(TestFeedReader)
#include "test-feed-reader.moc"

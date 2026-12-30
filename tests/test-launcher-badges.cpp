#include <QTest>
#include <QVariantMap>

#include "launcher-badges.hpp"

class TestLauncherBadges : public QObject
{
    Q_OBJECT

  private slots:
    void normalizeAppKeyCases()
    {
        QCOMPARE(LauncherBadgesUtil::normalizeAppKey(QStringLiteral("application://thunderbird.desktop")),
                 QStringLiteral("thunderbird"));
        QCOMPARE(LauncherBadgesUtil::normalizeAppKey(QStringLiteral("io.github.zidan44.MailCraft.desktop")),
                 QStringLiteral("io.github.zidan44.mailcraft"));
        QCOMPARE(LauncherBadgesUtil::normalizeAppKey(QStringLiteral("  APPLICATION://Google-Chrome.DESKTOP  ")),
                 QStringLiteral("google-chrome"));
        QCOMPARE(LauncherBadgesUtil::normalizeAppKey(QStringLiteral("   ")), QString());
        QCOMPARE(LauncherBadgesUtil::normalizeAppKey(QString()), QString());
    }

    void applyUpdateDeltaMergingAndClamping()
    {
        LauncherBadgesUtil::BadgeState state;
        QCOMPARE(state.count, qint64(0));
        QCOMPARE(state.countVisible, false);
        QCOMPARE(state.progress, 0.0);
        QCOMPARE(state.progressVisible, false);
        QCOMPARE(state.urgent, false);

        QVariantMap first;
        first.insert(QStringLiteral("count"), qint64(4));
        first.insert(QStringLiteral("count-visible"), true);
        first.insert(QStringLiteral("progress"), 0.5);
        first.insert(QStringLiteral("progress-visible"), true);
        first.insert(QStringLiteral("urgent"), true);
        LauncherBadgesUtil::applyUpdate(state, first);

        QCOMPARE(state.count, qint64(4));
        QCOMPARE(state.countVisible, true);
        QCOMPARE(state.progress, 0.5);
        QCOMPARE(state.progressVisible, true);
        QCOMPARE(state.urgent, true);

        // Partial update keeps omitted keys intact.
        QVariantMap second;
        second.insert(QStringLiteral("count"), qint64(7));
        LauncherBadgesUtil::applyUpdate(state, second);

        QCOMPARE(state.count, qint64(7));
        QCOMPARE(state.countVisible, true);
        QCOMPARE(state.progress, 0.5);
        QCOMPARE(state.progressVisible, true);
        QCOMPARE(state.urgent, true);

        // Hiding count and clamping out-of-range values.
        QVariantMap third;
        third.insert(QStringLiteral("count"), qint64(-5));
        third.insert(QStringLiteral("count-visible"), false);
        third.insert(QStringLiteral("progress"), 1.8);
        LauncherBadgesUtil::applyUpdate(state, third);

        QCOMPARE(state.count, qint64(0));
        QCOMPARE(state.countVisible, false);
        QCOMPARE(state.progress, 1.0);

        QVariantMap fourth;
        fourth.insert(QStringLiteral("progress"), -0.4);
        fourth.insert(QStringLiteral("progress-visible"), false);
        LauncherBadgesUtil::applyUpdate(state, fourth);

        QCOMPARE(state.progress, 0.0);
        QCOMPARE(state.progressVisible, false);
    }

    void parseTitleUnreadCases()
    {
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("(3) Inbox \u2014 MailCraft")), 3);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("(99+) MailCraft")), 99);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("Inbox (4) \u2014 MailCraft")), 4);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("MailCraft (7)")), 7);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("MailCraft \u2014 9 unread")), 9);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("Inbox - 15 Unread")), 15);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("Re: Budget 2026 \u2014 MailCraft")), 0);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QStringLiteral("MailCraft")), 0);
        QCOMPARE(LauncherBadgesUtil::parseTitleUnread(QString()), 0);
    }

    void launcherBadgesLifecycleAndClearSender()
    {
        LauncherBadges badges;
        const int initialRev = badges.revision();

        QVariantMap chromeProps;
        chromeProps.insert(QStringLiteral("count"), qint64(12));
        chromeProps.insert(QStringLiteral("count-visible"), true);
        chromeProps.insert(QStringLiteral("progress"), 0.42);
        chromeProps.insert(QStringLiteral("progress-visible"), true);
        badges.applyLauncherUpdate(QStringLiteral("application://google-chrome.desktop"), chromeProps,
                                   QStringLiteral(":1.100"));

        QVERIFY(badges.revision() > initialRev);
        QVERIFY(badges.hasEntry(QStringList{QStringLiteral("Google-Chrome.desktop")}, badges.revision()));
        QVERIFY(badges.hasEntry(QStringList{QStringLiteral("unknown"), QStringLiteral("google-chrome")},
                                badges.revision()));
        QCOMPARE(badges.badgeCount(QStringList{QStringLiteral("unknown"), QStringLiteral("google-chrome.desktop")},
                                   badges.revision()),
                 12);
        QCOMPARE(badges.badgeProgress(QStringList{QStringLiteral("google-chrome")}, badges.revision()), 0.42);
        QCOMPARE(badges.badgeProgress(QStringList{QStringLiteral("other")}, badges.revision()), -1.0);

        QVariantMap mailProps;
        mailProps.insert(QStringLiteral("count"), qint64(5));
        mailProps.insert(QStringLiteral("count-visible"), true);
        badges.applyLauncherUpdate(QStringLiteral("application://thunderbird.desktop"), mailProps,
                                   QStringLiteral(":1.200"));

        // Hidden count on an existing entry is authoritative (returns 0).
        QVariantMap hideProps;
        hideProps.insert(QStringLiteral("count-visible"), false);
        hideProps.insert(QStringLiteral("progress-visible"), false);
        badges.applyLauncherUpdate(QStringLiteral("application://thunderbird.desktop"), hideProps,
                                   QStringLiteral(":1.200"));
        QVERIFY(badges.hasEntry(QStringList{QStringLiteral("thunderbird")}, badges.revision()));
        QCOMPARE(badges.badgeCount(QStringList{QStringLiteral("thunderbird")}, badges.revision()), 0);
        QCOMPARE(badges.badgeProgress(QStringList{QStringLiteral("thunderbird")}, badges.revision()), -1.0);

        const int beforeClear = badges.revision();
        badges.clearSender(QStringLiteral(":1.100"));
        QVERIFY(badges.revision() > beforeClear);
        QVERIFY(!badges.hasEntry(QStringList{QStringLiteral("google-chrome")}, badges.revision()));
        QVERIFY(badges.hasEntry(QStringList{QStringLiteral("thunderbird")}, badges.revision()));

        // Clearing an unknown sender does not bump revision.
        const int afterClear = badges.revision();
        badges.clearSender(QStringLiteral(":1.999"));
        QCOMPARE(badges.revision(), afterClear);
    }

    void entryCapPreventsUnboundedGrowth()
    {
        LauncherBadges badges;
        QVariantMap props;
        props.insert(QStringLiteral("count"), qint64(1));
        props.insert(QStringLiteral("count-visible"), true);

        for (int i = 0; i < 300; ++i)
        {
            badges.applyLauncherUpdate(QStringLiteral("application://app-%1.desktop").arg(i), props,
                                       QStringLiteral(":1.500"));
        }

        QVERIFY(badges.hasEntry(QStringList{QStringLiteral("app-0")}, badges.revision()));
        QVERIFY(badges.hasEntry(QStringList{QStringLiteral("app-255")}, badges.revision()));
        QVERIFY(!badges.hasEntry(QStringList{QStringLiteral("app-256")}, badges.revision()));

        // Existing entries remain updatable even when the table is full.
        QVariantMap upd;
        upd.insert(QStringLiteral("count"), qint64(42));
        badges.applyLauncherUpdate(QStringLiteral("application://app-0.desktop"), upd, QStringLiteral(":1.500"));
        QCOMPARE(badges.badgeCount(QStringList{QStringLiteral("app-0")}, badges.revision()), 42);
    }
};

QTEST_MAIN(TestLauncherBadges)
#include "test-launcher-badges.moc"

#include "screen-time.hpp"

#include <QTemporaryDir>
#include <QTest>

class TestScreenTime : public QObject
{
    Q_OBJECT

  private slots:
    void friendlyAppNames()
    {
        QCOMPARE(ScreenTimeUtil::friendlyAppName(QStringLiteral("org.kde.konsole")), QStringLiteral("Konsole"));
        QCOMPARE(ScreenTimeUtil::friendlyAppName(QStringLiteral("google-chrome")), QStringLiteral("Chrome"));
        QCOMPARE(ScreenTimeUtil::friendlyAppName(QStringLiteral("code")), QStringLiteral("VS Code"));
        QCOMPARE(ScreenTimeUtil::friendlyAppName(QStringLiteral("mavernix-settings")), QStringLiteral("Settings"));
        QCOMPARE(ScreenTimeUtil::friendlyAppName(QStringLiteral("com.example.cool-app")), QStringLiteral("Cool App"));
    }

    void formatDurations()
    {
        QCOMPARE(ScreenTimeUtil::formatDuration(0), QStringLiteral("0m"));
        QCOMPARE(ScreenTimeUtil::formatDuration(42), QStringLiteral("<1m"));
        QCOMPARE(ScreenTimeUtil::formatDuration(1500), QStringLiteral("25m"));
        QCOMPARE(ScreenTimeUtil::formatDuration(7200), QStringLiteral("2h"));
        QCOMPARE(ScreenTimeUtil::formatDuration(8100), QStringLiteral("2h 15m"));
    }

    void pruneHistory()
    {
        const QDate today(2026, 12, 30);
        QMap<QString, QMap<QString, int>> history;
        history[today.toString(Qt::ISODate)][QStringLiteral("code")] = 100;
        history[today.addDays(-13).toString(Qt::ISODate)][QStringLiteral("code")] = 50;
        history[today.addDays(-14).toString(Qt::ISODate)][QStringLiteral("code")] = 25;
        history[QStringLiteral("not-a-date")][QStringLiteral("code")] = 10;

        const auto kept = ScreenTimeUtil::pruneOldDays(history, today, 14);
        QCOMPARE(kept.size(), 2);
        QVERIFY(kept.contains(today.toString(Qt::ISODate)));
        QVERIFY(kept.contains(today.addDays(-13).toString(Qt::ISODate)));
    }

    void persistenceRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonPath = dir.filePath(QStringLiteral("screen-time.json"));

        {
            ScreenTime st;
            st.setStoragePath(jsonPath);
            st.recordSeconds(QStringLiteral("code"), 3600);
            st.recordSeconds(QStringLiteral("google-chrome"), 1800);
            st.flushNow();
            QCOMPARE(st.todayTotalSeconds(), 5400);
            QCOMPARE(st.todayTotalFormatted(), QStringLiteral("1h 30m"));
            QCOMPARE(st.todayApps().size(), 2);
            QCOMPARE(st.todayApps().first().toMap().value(QStringLiteral("name")).toString(),
                QStringLiteral("VS Code"));
        }

        {
            ScreenTime reloaded;
            reloaded.setStoragePath(jsonPath);
            QCOMPARE(reloaded.todayTotalSeconds(), 5400);
            QCOMPARE(reloaded.dailyTotals().size(), 7);
            reloaded.resetToday();
            QCOMPARE(reloaded.todayTotalSeconds(), 0);
        }
    }
};

QTEST_MAIN(TestScreenTime)
#include "test-screen-time.moc"

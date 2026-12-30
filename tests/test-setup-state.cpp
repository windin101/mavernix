#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "setup-state.hpp"

class TestSetupState : public QObject
{
    Q_OBJECT

  private slots:
    void markerLifecycle()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString marker = dir.filePath(QStringLiteral("setup-complete"));
        QVERIFY(!SetupStateUtil::isSetupComplete(marker));
        QVERIFY(SetupStateUtil::markSetupComplete(marker));
        QVERIFY(SetupStateUtil::isSetupComplete(marker));
    }

    void mergePlainJsonPresetsAndDedupe()
    {
        QJsonObject existing;
        QJsonObject dock;
        QJsonArray groups;
        QJsonArray g0;
        g0.append(QStringLiteral("google-chrome"));
        g0.append(QStringLiteral("mavernix-calendar"));
        groups.append(g0);
        dock.insert(QStringLiteral("groups"), groups);
        existing.insert(QStringLiteral("dock"), dock);

        SetupStateUtil::SetupChoices c;
        c.accentName = QStringLiteral("purple");
        c.dockApps = {QStringLiteral("mavernix-calendar"), QStringLiteral("mavernix-notes")};
        c.dockMagnification = false;
        c.dockBadges = true;
        c.widgetPreset = QStringLiteral("essentials");

        const QJsonObject out = SetupStateUtil::mergeSetupIntoPlainJson(existing, c, QStringLiteral("DP-1"), 1920);
        QCOMPARE(out.value(QStringLiteral("appearance")).toObject().value(QStringLiteral("accent")).toString(),
                 QStringLiteral("purple"));
        QCOMPARE(out.value(QStringLiteral("dock")).toObject().value(QStringLiteral("magnification")).toBool(), false);
        QCOMPARE(out.value(QStringLiteral("dock")).toObject().value(QStringLiteral("show_badges")).toBool(), true);

        const QJsonArray mergedG0 =
            out.value(QStringLiteral("dock")).toObject().value(QStringLiteral("groups")).toArray().at(0).toArray();
        QCOMPARE(mergedG0.size(), 3);
        QCOMPARE(mergedG0.at(0).toString(), QStringLiteral("google-chrome"));
        QCOMPARE(mergedG0.at(1).toString(), QStringLiteral("mavernix-calendar"));
        QCOMPARE(mergedG0.at(2).toString(), QStringLiteral("mavernix-notes"));

        const QJsonArray ess =
            out.value(QStringLiteral("desktop_widgets")).toObject().value(QStringLiteral("items")).toArray();
        QCOMPARE(ess.size(), 3);

        c.widgetPreset = QStringLiteral("productivity");
        const QJsonObject prodOut = SetupStateUtil::mergeSetupIntoPlainJson(out, c, QStringLiteral("DP-1"), 1920);
        QCOMPARE(prodOut.value(QStringLiteral("desktop_widgets")).toObject().value(QStringLiteral("items")).toArray().size(),
                 4);

        c.widgetPreset = QStringLiteral("keep");
        const QJsonObject keepOut = SetupStateUtil::mergeSetupIntoPlainJson(prodOut, c, QStringLiteral("DP-1"), 1920);
        QCOMPARE(keepOut.value(QStringLiteral("desktop_widgets")).toObject().value(QStringLiteral("items")).toArray().size(),
                 4);

        c.widgetPreset = QStringLiteral("none");
        const QJsonObject noneOut = SetupStateUtil::mergeSetupIntoPlainJson(prodOut, c, QStringLiteral("DP-1"), 1920);
        QCOMPARE(noneOut.value(QStringLiteral("desktop_widgets")).toObject().value(QStringLiteral("items")).toArray().size(),
                 0);
    }

    void sha256AndTarPathSafety()
    {
        const QByteArray data("mavernix-test-payload");
        const QString hex =
            QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()).toLower();
        QVERIFY(SetupStateUtil::verifySha256(data, hex));
        QVERIFY(!SetupStateUtil::verifySha256(data, QStringLiteral("0000")));
        QVERIFY(!SetupStateUtil::verifySha256(QByteArray("tampered"), hex));

        const QByteArray sums =
            QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa  other.tar.gz\n"
                           "%1 *mailcraft-0.46.0-linux-x86_64.tar.gz\n")
                .arg(hex)
                .toUtf8();
        QCOMPARE(SetupStateUtil::parseSha256ForFilename(sums, QStringLiteral("mailcraft-0.46.0-linux-x86_64.tar.gz")),
                 hex);
        QVERIFY(SetupStateUtil::parseSha256ForFilename(sums, QStringLiteral("missing.tar.gz")).isEmpty());

        QVERIFY(SetupStateUtil::isSafeTarEntryPath(QStringLiteral("mailcraft-0.46.0-linux-x86_64/bin/mailcraft")));
        QVERIFY(!SetupStateUtil::isSafeTarEntryPath(QStringLiteral("/etc/passwd")));
        QVERIFY(!SetupStateUtil::isSafeTarEntryPath(QStringLiteral("../escape")));
        QVERIFY(!SetupStateUtil::isSafeTarEntryPath(QStringLiteral("dir/../escape")));
        QVERIFY(!SetupStateUtil::isSafeTarEntryPath(QStringLiteral("dir\\backslash")));
        QVERIFY(!SetupStateUtil::isSafeTarEntryPath(QString()));

        // Verbose tar -tvzf listing validation: allow only regular files and dirs.
        QVERIFY(SetupStateUtil::isSafeTarListingLine(
            QStringLiteral("-rwxr-xr-x 0/0 12345 2026-12-29 10:00 mailcraft-0.46.0/bin/mailcraft")));
        QVERIFY(SetupStateUtil::isSafeTarListingLine(
            QStringLiteral("drwxr-xr-x root/root 0 2026-12-29 10:00 mailcraft-0.46.0/bin/")));
        QVERIFY(!SetupStateUtil::isSafeTarListingLine(
            QStringLiteral("lrwxrwxrwx 0/0 0 2026-12-29 10:00 mailcraft-0.46.0/evil -> /etc/passwd")));
        QVERIFY(!SetupStateUtil::isSafeTarListingLine(
            QStringLiteral("hrw-r--r-- 0/0 0 2026-12-29 10:00 mailcraft-0.46.0/hard link to /etc/passwd")));
        QVERIFY(!SetupStateUtil::isSafeTarListingLine(
            QStringLiteral("crw-r--r-- 0/0 1,3 2026-12-29 10:00 mailcraft-0.46.0/null")));
        QVERIFY(!SetupStateUtil::isSafeTarListingLine(
            QStringLiteral("-rw-r--r-- 0/0 12 2026-12-29 10:00 mailcraft-0.46.0/../../escape")));
        QVERIFY(!SetupStateUtil::isSafeTarListingLine(
            QStringLiteral("-rw-r--r-- 0/0 12 2026-12-29 10:00 /etc/passwd")));
        QVERIFY(!SetupStateUtil::isSafeTarListingLine(QString()));
    }
};

QTEST_MAIN(TestSetupState)
#include "test-setup-state.moc"

#include "google-account.hpp"

#include <QTest>
#include <QUrlQuery>

class TestGoogleAccount : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase()
    {
        qputenv("MAVERNIX_DISABLE_SECRET_SERVICE", "1");
    }

    void testParseClientSecretInstalled()
    {
        const QByteArray raw =
            "{\"installed\":{\"client_id\":\"123.apps.googleusercontent.com\","
            "\"client_secret\":\"sec-abc\","
            "\"auth_uri\":\"https://accounts.google.com/o/oauth2/auth\","
            "\"token_uri\":\"https://oauth2.googleapis.com/token\"}}";
        GoogleAccountUtil::ClientCredentials creds;
        QString err;
        QVERIFY(GoogleAccountUtil::parseClientSecretJson(raw, creds, err));
        QCOMPARE(creds.clientId, QStringLiteral("123.apps.googleusercontent.com"));
        QCOMPARE(creds.clientSecret, QStringLiteral("sec-abc"));
        QVERIFY(err.isEmpty());
    }

    void testParseClientSecretFlatAndInvalid()
    {
        GoogleAccountUtil::ClientCredentials creds;
        QString err;
        const QByteArray flat = "{\"client_id\":\"id1\",\"client_secret\":\"s1\"}";
        QVERIFY(GoogleAccountUtil::parseClientSecretJson(flat, creds, err));
        QCOMPARE(creds.clientId, QStringLiteral("id1"));
        QVERIFY(creds.tokenUri.contains(QStringLiteral("oauth2.googleapis.com")));

        QVERIFY(!GoogleAccountUtil::parseClientSecretJson("{bad", creds, err));
        QVERIFY(!GoogleAccountUtil::parseClientSecretJson("{\"client_id\":\"only-id\"}", creds, err));

        // Reject non-HTTPS OAuth endpoints and INI-injecting newlines.
        const QByteArray httpToken =
            "{\"client_id\":\"id1\",\"client_secret\":\"s1\",\"token_uri\":\"http://evil.example/token\"}";
        QVERIFY(!GoogleAccountUtil::parseClientSecretJson(httpToken, creds, err));
        const QByteArray fileAuth =
            "{\"client_id\":\"id1\",\"client_secret\":\"s1\",\"auth_uri\":\"file:///etc/passwd\"}";
        QVERIFY(!GoogleAccountUtil::parseClientSecretJson(fileAuth, creds, err));
        const QByteArray newlineId =
            "{\"client_id\":\"id1\\n[evil]\",\"client_secret\":\"s1\"}";
        QVERIFY(!GoogleAccountUtil::parseClientSecretJson(newlineId, creds, err));
    }

    void testPkceAndAuthUrl()
    {
        // RFC 7636 Appendix B test vector.
        const QString verifier = QStringLiteral("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk");
        const QString challenge = GoogleAccountUtil::computeCodeChallenge(verifier);
        QCOMPARE(challenge, QStringLiteral("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));

        GoogleAccountUtil::ClientCredentials creds;
        creds.clientId = QStringLiteral("cid");
        creds.clientSecret = QStringLiteral("csec");
        const QUrl url = GoogleAccountUtil::buildAuthUrl(
            creds, QStringLiteral("http://127.0.0.1:45678/callback"), QStringLiteral("st123"), challenge,
            GoogleAccountUtil::defaultScopes());
        const QUrlQuery q(url);
        QCOMPARE(q.queryItemValue(QStringLiteral("access_type")), QStringLiteral("offline"));
        QCOMPARE(q.queryItemValue(QStringLiteral("prompt")), QStringLiteral("consent"));
        QCOMPARE(q.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
        QCOMPARE(q.queryItemValue(QStringLiteral("state")), QStringLiteral("st123"));
        QVERIFY(q.queryItemValue(QStringLiteral("scope")).contains(QStringLiteral("auth/drive")));
    }

    void testParseLoopbackCallback()
    {
        QString code;
        QString state;
        QString err;
        const QByteArray okReq = "GET /callback?state=xyz&code=4%2Fabc HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
        QVERIFY(GoogleAccountUtil::parseLoopbackCallback(okReq, code, state, err));
        QCOMPARE(code, QStringLiteral("4/abc"));
        QCOMPARE(state, QStringLiteral("xyz"));

        const QByteArray deniedReq = "GET /callback?error=access_denied HTTP/1.1\r\n\r\n";
        QVERIFY(!GoogleAccountUtil::parseLoopbackCallback(deniedReq, code, state, err));
        QVERIFY(err.contains(QStringLiteral("access_denied")));

        QVERIFY(!GoogleAccountUtil::parseLoopbackCallback("POST / HTTP/1.1\r\n\r\n", code, state, err));
    }

    void testRcloneSectionUpsertAndRemove()
    {
        const QString base = "[other]\ntype = s3\nregion = ap-southeast-2\n";
        GoogleAccountUtil::AccountState st;
        st.creds.clientId = QStringLiteral("cid");
        st.creds.clientSecret = QStringLiteral("csec");
        st.accessToken = QStringLiteral("tok1");
        st.refreshToken = QStringLiteral("ref1");
        st.expiryEpoch = 1800000000;

        const QString sec = GoogleAccountUtil::formatRcloneSection(QStringLiteral("mavernix-gdrive"), st);
        const QString added = GoogleAccountUtil::upsertRcloneSection(base, QStringLiteral("mavernix-gdrive"), sec);
        QVERIFY(added.contains(QStringLiteral("[other]")));
        QVERIFY(added.contains(QStringLiteral("[mavernix-gdrive]")));
        QVERIFY(added.contains(QStringLiteral("tok1")));

        st.accessToken = QStringLiteral("tok2");
        const QString sec2 = GoogleAccountUtil::formatRcloneSection(QStringLiteral("mavernix-gdrive"), st);
        const QString replaced =
            GoogleAccountUtil::upsertRcloneSection(added, QStringLiteral("mavernix-gdrive"), sec2);
        QVERIFY(!replaced.contains(QStringLiteral("tok1")));
        QVERIFY(replaced.contains(QStringLiteral("tok2")));
        QVERIFY(replaced.contains(QStringLiteral("[other]")));

        const QString removed =
            GoogleAccountUtil::removeRcloneSection(replaced, QStringLiteral("mavernix-gdrive"));
        QVERIFY(removed.contains(QStringLiteral("[other]")));
        QVERIFY(!removed.contains(QStringLiteral("[mavernix-gdrive]")));

        // Defense-in-depth: newlines are stripped from formatted INI fields.
        st.creds.clientId = QStringLiteral("id\r\ninjected");
        const QString sanitized = GoogleAccountUtil::formatRcloneSection(QStringLiteral("mavernix-gdrive"), st);
        QVERIFY(sanitized.contains(QStringLiteral("client_id = idinjected\n")));
    }

    void testUnitFile()
    {
        const QString unit = GoogleAccountUtil::generateDriveUnitFile(
            QStringLiteral("mavernix-gdrive"), QStringLiteral("/home/user/Google Drive"));
        QVERIFY(unit.contains(QStringLiteral("Type=notify")));
        QVERIFY(unit.contains(QStringLiteral("rclone mount mavernix-gdrive:")));
        QVERIFY(unit.contains(QStringLiteral("--vfs-cache-mode full")));
        QVERIFY(unit.contains(QStringLiteral("fusermount3 -uz")));
        QVERIFY(!unit.contains(QStringLiteral("RCLONE_PASSWORD_COMMAND")));

        const QString encUnit = GoogleAccountUtil::generateDriveUnitFile(
            QStringLiteral("mavernix-gdrive"), QStringLiteral("/home/user/Google Drive"),
            QStringLiteral("/home/user/.config/mavernix/rclone.conf"), true);
        QVERIFY(encUnit.contains(QStringLiteral("--config \"/home/user/.config/mavernix/rclone.conf\"")));
        QVERIFY(encUnit.contains(QStringLiteral("RCLONE_PASSWORD_COMMAND=/usr/bin/secret-tool lookup service mavernix-rclone account default")));
    }

    void testDolphinPlaces()
    {
        const QString initial =
            "<?xml version=\"1.0\"?>\n<xbel>\n <bookmark href=\"file:///home/user\">\n"
            "  <title>Home</title>\n </bookmark>\n</xbel>\n";
        const QString added = GoogleAccountUtil::upsertDolphinPlace(
            initial, QStringLiteral("/home/user/Google Drive"), QStringLiteral("Google Drive"),
            QStringLiteral("folder-gdrive"));
        QVERIFY(added.contains(QStringLiteral("Google Drive")));
        QVERIFY(added.contains(QStringLiteral("file:///home/user/Google%20Drive")));

        // Upsert is idempotent.
        const QString addedAgain = GoogleAccountUtil::upsertDolphinPlace(
            added, QStringLiteral("/home/user/Google Drive"), QStringLiteral("Google Drive"),
            QStringLiteral("folder-gdrive"));
        QCOMPARE(addedAgain.count(QStringLiteral("mavernix-gdrive/1")), 1);

        const QString removed =
            GoogleAccountUtil::removeDolphinPlace(addedAgain, QStringLiteral("/home/user/Google Drive"));
        QVERIFY(!removed.contains(QStringLiteral("mavernix-gdrive/1")));
        QVERIFY(removed.contains(QStringLiteral("file:///home/user")));
    }

    void testFormatBytes()
    {
        QCOMPARE(GoogleAccountUtil::formatBytes(0), QStringLiteral("0 B"));
        QCOMPARE(GoogleAccountUtil::formatBytes(512LL * 1024LL), QStringLiteral("512 KB"));
        QCOMPARE(GoogleAccountUtil::formatBytes(1536LL * 1024LL * 1024LL), QStringLiteral("1.5 GB"));
        QCOMPARE(GoogleAccountUtil::formatBytes(2LL * 1024LL * 1024LL * 1024LL * 1024LL), QStringLiteral("2.0 TB"));
    }

    void testProcMountsDetection()
    {
        const QByteArray raw =
            "/dev/nvme0n1p2 / ext4 rw,relatime 0 0\n"
            "mavernix-gdrive: /home/leeo/Google\\040Drive fuse.rclone rw,nosuid,nodev,relatime 0 0\n";
        QVERIFY(GoogleAccountUtil::isMountPointInProcMounts(QStringLiteral("/home/leeo/Google Drive"), raw));
        QVERIFY(GoogleAccountUtil::isMountPointInProcMounts(QStringLiteral("/home/leeo/Google Drive/"), raw));
        QVERIFY(!GoogleAccountUtil::isMountPointInProcMounts(QStringLiteral("/home/leeo/Other Drive"), raw));
    }

    void testRejectsNonGoogleOAuthHostsAndNewlinesInSystemdUnit()
    {
        GoogleAccountUtil::ClientCredentials creds;
        QString err;
        const QByteArray evilAuth =
            "{\"client_id\":\"id1\",\"client_secret\":\"s1\",\"auth_uri\":\"https://evil.example/auth\"}";
        QVERIFY(!GoogleAccountUtil::parseClientSecretJson(evilAuth, creds, err));

        const QByteArray evilToken =
            "{\"client_id\":\"id1\",\"client_secret\":\"s1\",\"token_uri\":\"https://evil.example/token\"}";
        QVERIFY(!GoogleAccountUtil::parseClientSecretJson(evilToken, creds, err));

        const QString unit = GoogleAccountUtil::generateDriveUnitFile(
            QStringLiteral("/usr/bin/rclone"),
            QStringLiteral("/home/user/Drive\nExecStart=/bin/sh -c evil"),
            QStringLiteral("/home/user/.config/mavernix/rclone.conf"), true);
        QVERIFY(!unit.contains(QStringLiteral("\nExecStart=/bin/sh")));
        QCOMPARE(unit.count(QStringLiteral("\nExecStart=")), 1);
    }
};

QTEST_MAIN(TestGoogleAccount)
#include "test-google-account.moc"

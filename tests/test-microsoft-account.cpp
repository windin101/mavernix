#include "microsoft-account.hpp"
#include "microsoft-token.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest/QtTest>
#include <QUrlQuery>

class TestMicrosoftAccount : public QObject
{
    Q_OBJECT

  private slots:
    void validatesClientIdAndTenant();
    void buildsPkceAuthUrl();
    void parsesLoopbackCallbacks();
    void parsesProfileAndDriveJson();
    void formatsRcloneOneDriveConfigAndUnit();
    void dolphinPlaceUpsertAndRemove();
    void tokenStoreRoundTrip();
};

void TestMicrosoftAccount::validatesClientIdAndTenant()
{
    QVERIFY(MicrosoftAccountUtil::isValidClientId(QStringLiteral("12345678-1234-1234-1234-123456789abc")));
    QVERIFY(MicrosoftAccountUtil::isValidClientId(QStringLiteral("ABCDEF01-2345-6789-ABCD-EF0123456789")));
    QVERIFY(!MicrosoftAccountUtil::isValidClientId(QString()));
    QVERIFY(!MicrosoftAccountUtil::isValidClientId(QStringLiteral("not-a-uuid")));
    QVERIFY(!MicrosoftAccountUtil::isValidClientId(QStringLiteral("12345678-1234-1234-1234-123456789abc\n")));

    QVERIFY(MicrosoftAccountUtil::isValidTenant(QStringLiteral("common")));
    QVERIFY(MicrosoftAccountUtil::isValidTenant(QStringLiteral("consumers")));
    QVERIFY(MicrosoftAccountUtil::isValidTenant(QStringLiteral("organizations")));
    QVERIFY(MicrosoftAccountUtil::isValidTenant(QStringLiteral("12345678-1234-1234-1234-123456789abc")));
    QVERIFY(MicrosoftAccountUtil::isValidTenant(QStringLiteral("contoso.onmicrosoft.com")));
    QVERIFY(!MicrosoftAccountUtil::isValidTenant(QString()));
    QVERIFY(!MicrosoftAccountUtil::isValidTenant(QStringLiteral("../evil")));
    QVERIFY(!MicrosoftAccountUtil::isValidTenant(QStringLiteral("a/b")));
    QVERIFY(!MicrosoftAccountUtil::isValidTenant(QStringLiteral("foo?bar=1")));
    QVERIFY(!MicrosoftAccountUtil::isValidTenant(QStringLiteral("bad space.com")));
}

void TestMicrosoftAccount::buildsPkceAuthUrl()
{
    MicrosoftAccountUtil::ClientConfig cfg;
    cfg.clientId = QStringLiteral("12345678-1234-1234-1234-123456789abc");
    cfg.tenant = QStringLiteral("common");

    const QUrl url = MicrosoftAccountUtil::buildAuthUrl(
        cfg, QStringLiteral("http://localhost:43210"), QStringLiteral("state123"),
        QStringLiteral("challenge456"), MicrosoftAccountUtil::defaultScopes());
    QVERIFY(url.isValid());
    QCOMPARE(url.scheme(), QStringLiteral("https"));
    QCOMPARE(url.host(), QStringLiteral("login.microsoftonline.com"));
    QCOMPARE(url.path(), QStringLiteral("/common/oauth2/v2.0/authorize"));

    const QUrlQuery q(url);
    QCOMPARE(q.queryItemValue(QStringLiteral("client_id")), cfg.clientId);
    QCOMPARE(q.queryItemValue(QStringLiteral("response_type")), QStringLiteral("code"));
    QCOMPARE(q.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded),
             QStringLiteral("http://localhost:43210"));
    QCOMPARE(q.queryItemValue(QStringLiteral("code_challenge")), QStringLiteral("challenge456"));
    QCOMPARE(q.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
    QCOMPARE(q.queryItemValue(QStringLiteral("state")), QStringLiteral("state123"));
    QVERIFY(q.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded).contains(QStringLiteral("offline_access")));
    QVERIFY(q.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded).contains(QStringLiteral("Files.ReadWrite")));
}

void TestMicrosoftAccount::parsesLoopbackCallbacks()
{
    QString code, state, err;
    QVERIFY(MicrosoftAccountUtil::parseLoopbackCallback(
        "GET /?code=abc123&state=xyz789 HTTP/1.1\r\nHost: localhost\r\n\r\n", code, state, err));
    QCOMPARE(code, QStringLiteral("abc123"));
    QCOMPARE(state, QStringLiteral("xyz789"));

    QVERIFY(MicrosoftAccountUtil::parseLoopbackCallback(
        "GET /callback?code=def456&state=uvw HTTP/1.1\r\nHost: localhost\r\n\r\n", code, state, err));
    QCOMPARE(code, QStringLiteral("def456"));
    QCOMPARE(state, QStringLiteral("uvw"));

    QVERIFY(!MicrosoftAccountUtil::parseLoopbackCallback(
        "GET /?error=access_denied&error_description=User+cancelled&state=xyz HTTP/1.1\r\nHost: localhost\r\n\r\n",
        code, state, err));
    QVERIFY(err.contains(QStringLiteral("access_denied")));
    QVERIFY(err.contains(QStringLiteral("User cancelled")));

    QVERIFY(!MicrosoftAccountUtil::parseLoopbackCallback(
        "GET /other?code=abc&state=xyz HTTP/1.1\r\nHost: localhost\r\n\r\n", code, state, err));
    QVERIFY(!MicrosoftAccountUtil::parseLoopbackCallback(
        "GET /?code=onlycode HTTP/1.1\r\nHost: localhost\r\n\r\n", code, state, err));
    QVERIFY(!MicrosoftAccountUtil::parseLoopbackCallback(
        "GET @evil/callback?code=1&state=2 HTTP/1.1\r\nHost: localhost\r\n\r\n", code, state, err));
}

void TestMicrosoftAccount::parsesProfileAndDriveJson()
{
    MicrosoftAccountUtil::ProfileInfo profile;
    QVERIFY(MicrosoftAccountUtil::parseProfileJson(
        "{\"id\":\"u1\",\"displayName\":\"Lee Osborne\",\"mail\":\"lee@outlook.com\","
        "\"userPrincipalName\":\"lee_outlook.com#EXT#@x.onmicrosoft.com\"}",
        profile));
    QCOMPARE(profile.id, QStringLiteral("u1"));
    QCOMPARE(profile.displayName, QStringLiteral("Lee Osborne"));
    QCOMPARE(profile.email, QStringLiteral("lee@outlook.com"));

    // Fallback to userPrincipalName when mail is null/empty
    QVERIFY(MicrosoftAccountUtil::parseProfileJson(
        "{\"id\":\"u2\",\"displayName\":\"Work User\",\"mail\":null,\"userPrincipalName\":\"lee@contoso.com\"}",
        profile));
    QCOMPARE(profile.email, QStringLiteral("lee@contoso.com"));

    MicrosoftAccountUtil::DriveInfo drive;
    QVERIFY(MicrosoftAccountUtil::parseDriveJson(
        "{\"id\":\"B1234567890\",\"driveType\":\"personal\","
        "\"quota\":{\"used\":1048576,\"total\":5368709120}}",
        drive));
    QCOMPARE(drive.driveId, QStringLiteral("B1234567890"));
    QCOMPARE(drive.driveType, QStringLiteral("personal"));
    QCOMPARE(drive.usedBytes, 1048576LL);
    QCOMPARE(drive.totalBytes, 5368709120LL);
}

void TestMicrosoftAccount::formatsRcloneOneDriveConfigAndUnit()
{
    MicrosoftAccountUtil::AccountState st;
    st.creds.clientId = QStringLiteral("12345678-1234-1234-1234-123456789abc");
    st.creds.tenant = QStringLiteral("consumers");
    st.accessToken = QStringLiteral("acc-tok");
    st.refreshToken = QStringLiteral("ref-tok");
    st.tokenType = QStringLiteral("Bearer");
    st.expiryEpoch = 1800000000;
    st.driveId = QStringLiteral("DRIVE123\ninjected");
    st.driveType = QStringLiteral("personal");

    const QString sec = MicrosoftAccountUtil::formatRcloneOneDriveSection(QStringLiteral("mavernix-onedrive"), st);
    QVERIFY(sec.contains(QStringLiteral("[mavernix-onedrive]\n")));
    QVERIFY(sec.contains(QStringLiteral("type = onedrive\n")));
    QVERIFY(sec.contains(QStringLiteral("client_id = 12345678-1234-1234-1234-123456789abc\n")));
    QVERIFY(sec.contains(QStringLiteral("auth_url = https://login.microsoftonline.com/consumers/oauth2/v2.0/authorize\n")));
    QVERIFY(sec.contains(QStringLiteral("token_url = https://login.microsoftonline.com/consumers/oauth2/v2.0/token\n")));
    QVERIFY(sec.contains(QStringLiteral("drive_id = DRIVE123injected\n")));
    QVERIFY(sec.contains(QStringLiteral("drive_type = personal\n")));
    QVERIFY(sec.contains(QStringLiteral("\"refresh_token\":\"ref-tok\"")));

    const QString plainUnit = MicrosoftAccountUtil::generateOneDriveUnitFile(
        QStringLiteral("mavernix-onedrive"), QStringLiteral("/home/leeo/OneDrive"),
        QStringLiteral("/home/leeo/.config/mavernix/rclone-onedrive.conf"), false);
    QVERIFY(plainUnit.contains(QStringLiteral("Microsoft OneDrive mount via rclone")));
    QVERIFY(plainUnit.contains(QStringLiteral("fusermount3 -uz")));
    QVERIFY(!plainUnit.contains(QStringLiteral("RCLONE_PASSWORD_COMMAND")));

    const QString encUnit = MicrosoftAccountUtil::generateOneDriveUnitFile(
        QStringLiteral("mavernix-onedrive"), QStringLiteral("/home/leeo/OneDrive"),
        QStringLiteral("/home/leeo/.config/mavernix/rclone-onedrive.conf"), true);
    QVERIFY(encUnit.contains(QStringLiteral("service mavernix-rclone-onedrive account default")));
}

void TestMicrosoftAccount::dolphinPlaceUpsertAndRemove()
{
    const QString path = QStringLiteral("/home/leeo/OneDrive");
    const QString added = MicrosoftAccountUtil::upsertDolphinPlace(
        QString(), path, QStringLiteral("OneDrive"), QStringLiteral("folder-cloud"));
    QVERIFY(added.contains(QStringLiteral("<title>OneDrive</title>")));
    QVERIFY(added.contains(QStringLiteral("mavernix-onedrive")));

    const QString dup = MicrosoftAccountUtil::upsertDolphinPlace(
        added, path, QStringLiteral("OneDrive"), QStringLiteral("folder-cloud"));
    QCOMPARE(dup, added);

    const QString removed = MicrosoftAccountUtil::removeDolphinPlace(added, path);
    QVERIFY(!removed.contains(QStringLiteral("<title>OneDrive</title>")));
}

void TestMicrosoftAccount::tokenStoreRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("microsoft-oauth.json"));

    MicrosoftTokenStore missing(nullptr, path);
    QVERIFY(!missing.hasToken());
    QVERIFY(!missing.calendarEnabled());

    QJsonObject obj;
    obj.insert(QStringLiteral("client_id"), QStringLiteral("12345678-1234-1234-1234-123456789abc"));
    obj.insert(QStringLiteral("tenant"), QStringLiteral("consumers"));
    obj.insert(QStringLiteral("access_token"), QStringLiteral("tok-1"));
    obj.insert(QStringLiteral("refresh_token"), QStringLiteral("ref-1"));
    obj.insert(QStringLiteral("expiry_epoch"), 1900000000);
    obj.insert(QStringLiteral("email"), QStringLiteral("lee@outlook.com"));
    obj.insert(QStringLiteral("name"), QStringLiteral("Lee Osborne"));
    obj.insert(QStringLiteral("drive_id"), QStringLiteral("DRV99"));
    obj.insert(QStringLiteral("drive_type"), QStringLiteral("personal"));
    obj.insert(QStringLiteral("onedrive_enabled"), true);
    obj.insert(QStringLiteral("calendar_enabled"), true);
    obj.insert(QStringLiteral("tasks_enabled"), false);
    obj.insert(QStringLiteral("contacts_enabled"), true);

    QString err;
    QVERIFY(MicrosoftAccountUtil::writePrivateFile(path, QJsonDocument(obj).toJson(QJsonDocument::Indented), err));

    MicrosoftTokenStore store(nullptr, path);
    QVERIFY(store.hasToken());
    QCOMPARE(store.accountEmail(), QStringLiteral("lee@outlook.com"));
    QCOMPARE(store.accountName(), QStringLiteral("Lee Osborne"));
    QCOMPARE(store.tenant(), QStringLiteral("consumers"));
    QCOMPARE(store.driveId(), QStringLiteral("DRV99"));
    QCOMPARE(store.driveType(), QStringLiteral("personal"));
    QVERIFY(store.oneDriveEnabled());
    QVERIFY(store.calendarEnabled());
    QVERIFY(!store.tasksEnabled());
    QVERIFY(store.contactsEnabled());

    QVERIFY(store.setCalendarEnabled(false));
    MicrosoftTokenStore reloaded(nullptr, path);
    QVERIFY(!reloaded.calendarEnabled());
}

QTEST_MAIN(TestMicrosoftAccount)
#include "test-microsoft-account.moc"

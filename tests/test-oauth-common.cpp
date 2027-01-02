#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>

#include "google-token.hpp"
#include "microsoft-token.hpp"
#include "oauth-common.hpp"

class TestOAuthCommon : public QObject
{
    Q_OBJECT

  private slots:
    void writePrivateAndLock()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("creds.json"));

        QString err;
        QVERIFY(OAuthCommon::writePrivateAtomicFile(path, QByteArrayLiteral("{\"a\":1}"), &err));
        QVERIFY(err.isEmpty());

        struct stat st{};
        QCOMPARE(::stat(QFile::encodeName(path).constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, static_cast<mode_t>(0600));

        QVERIFY(OAuthCommon::writePrivateAtomicFile(path, QByteArrayLiteral("{\"a\":2}"), &err));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArrayLiteral("{\"a\":2}"));

        {
            OAuthCommon::ScopedFileLock lock(path);
            QVERIFY(lock.isLocked());
        }
        QVERIFY(QFileInfo::exists(path + QStringLiteral(".lock")));
    }

    void cryptoAndHardenedRequest()
    {
        QVERIFY(OAuthCommon::constantTimeEquals(QByteArrayLiteral("secret123"), QByteArrayLiteral("secret123")));
        QVERIFY(!OAuthCommon::constantTimeEquals(QByteArrayLiteral("secret123"), QByteArrayLiteral("secret124")));
        QVERIFY(!OAuthCommon::constantTimeEquals(QByteArrayLiteral("short"), QByteArrayLiteral("longer")));

        const QString v1 = OAuthCommon::generateCodeVerifier();
        const QString v2 = OAuthCommon::generateCodeVerifier();
        QVERIFY(v1.size() >= 40);
        QVERIFY(v1 != v2);
        const QString c1 = OAuthCommon::computeCodeChallenge(v1);
        QCOMPARE(c1, OAuthCommon::computeCodeChallenge(v1));
        QVERIFY(c1 != v1);

        const QNetworkRequest req =
            OAuthCommon::makeHardenedRequest(QUrl(QStringLiteral("https://example.com/api")),
                                             QStringLiteral("tok_abc"), 9000);
        QCOMPARE(req.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 static_cast<int>(QNetworkRequest::ManualRedirectPolicy));
        QCOMPARE(req.transferTimeout(), 9000);
        QCOMPARE(req.rawHeader("Authorization"), QByteArrayLiteral("Bearer tok_abc"));
    }

    void mountsDolphinAndBytes()
    {
        const QByteArray mounts = QByteArrayLiteral(
            "mavernix-gdrive: /home/leeo/Google\\040Drive fuse.rclone rw 0 0\n"
            "mavernix-onedrive: /home/leeo/OneDrive fuse.rclone rw 0 0\n");
        QVERIFY(OAuthCommon::isMountPointInProcMounts(QStringLiteral("/home/leeo/Google Drive"), mounts));
        QVERIFY(OAuthCommon::isMountPointInProcMounts(QStringLiteral("/home/leeo/OneDrive"), mounts));
        QVERIFY(!OAuthCommon::isMountPointInProcMounts(QStringLiteral("/home/leeo/Other"), mounts));

        const QString xml = OAuthCommon::upsertDolphinPlace(
            QString(), QStringLiteral("/home/leeo/OneDrive"), QStringLiteral("OneDrive"),
            QStringLiteral("folder-cloud"), QStringLiteral("mavernix-onedrive"));
        QVERIFY(xml.contains(QStringLiteral("<title>OneDrive</title>")));
        QVERIFY(xml.contains(QStringLiteral("<ID>mavernix-onedrive</ID>")));
        const QString removed = OAuthCommon::removeDolphinPlace(xml, QStringLiteral("/home/leeo/OneDrive"));
        QVERIFY(!removed.contains(QStringLiteral("<title>OneDrive</title>")));

        QCOMPARE(OAuthCommon::formatBytes(0), QStringLiteral("0 B"));
        QCOMPARE(OAuthCommon::formatBytes(2048), QStringLiteral("2 KB"));
        QCOMPARE(OAuthCommon::formatBytes(2LL * 1024LL * 1024LL * 1024LL), QStringLiteral("2.0 GB"));
    }

    void updateTokenPreservesToggles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("google-oauth.json"));

        QJsonObject initial;
        initial.insert(QStringLiteral("email"), QStringLiteral("lee@example.com"));
        initial.insert(QStringLiteral("access_token"), QStringLiteral("old_access"));
        initial.insert(QStringLiteral("refresh_token"), QStringLiteral("old_refresh"));
        initial.insert(QStringLiteral("expiry_epoch"), 100);
        initial.insert(QStringLiteral("calendar_enabled"), false);
        initial.insert(QStringLiteral("tasks_enabled"), true);
        QVERIFY(OAuthCommon::writePrivateAtomicFile(path, QJsonDocument(initial).toJson(QJsonDocument::Indented)));

        QJsonObject merged;
        QVERIFY(OAuthCommon::updateOAuthTokenLocked(
            path, QStringLiteral("google-oauth-test"), QStringLiteral("default"), QStringLiteral("Test"),
            QStringLiteral("new_access"), QString(), 9999, &merged));
        QCOMPARE(merged.value(QStringLiteral("access_token")).toString(), QStringLiteral("new_access"));
        QCOMPARE(merged.value(QStringLiteral("refresh_token")).toString(), QStringLiteral("old_refresh"));
        QCOMPARE(merged.value(QStringLiteral("expiry_epoch")).toVariant().toLongLong(), 9999LL);
        QCOMPARE(merged.value(QStringLiteral("calendar_enabled")).toBool(true), false);
        QCOMPARE(merged.value(QStringLiteral("tasks_enabled")).toBool(false), true);
    }

    void tokenStoreWatcherFingerprint()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString gPath = dir.filePath(QStringLiteral("google-oauth.json"));
        const QString mPath = dir.filePath(QStringLiteral("microsoft-oauth.json"));

        QJsonObject gObj;
        gObj.insert(QStringLiteral("email"), QStringLiteral("g@example.com"));
        gObj.insert(QStringLiteral("access_token"), QStringLiteral("tok1"));
        gObj.insert(QStringLiteral("refresh_token"), QStringLiteral("ref1"));
        gObj.insert(QStringLiteral("expiry_epoch"), 100);
        gObj.insert(QStringLiteral("calendar_enabled"), true);
        QVERIFY(OAuthCommon::writePrivateAtomicFile(gPath, QJsonDocument(gObj).toJson(QJsonDocument::Indented)));

        QJsonObject mObj = gObj;
        mObj.insert(QStringLiteral("email"), QStringLiteral("m@example.com"));
        mObj.insert(QStringLiteral("tenant"), QStringLiteral("common"));
        QVERIFY(OAuthCommon::writePrivateAtomicFile(mPath, QJsonDocument(mObj).toJson(QJsonDocument::Indented)));

        GoogleTokenStore gStore(nullptr, gPath);
        MicrosoftTokenStore mStore(nullptr, mPath);
        QSignalSpy gSpy(&gStore, &GoogleTokenStore::accountChanged);
        QSignalSpy mSpy(&mStore, &MicrosoftTokenStore::accountChanged);

        // Token-only update must NOT emit accountChanged().
        gObj.insert(QStringLiteral("access_token"), QStringLiteral("tok2"));
        gObj.insert(QStringLiteral("expiry_epoch"), 500);
        QVERIFY(OAuthCommon::writePrivateAtomicFile(gPath, QJsonDocument(gObj).toJson(QJsonDocument::Indented)));
        mObj.insert(QStringLiteral("access_token"), QStringLiteral("tok2"));
        mObj.insert(QStringLiteral("expiry_epoch"), 500);
        QVERIFY(OAuthCommon::writePrivateAtomicFile(mPath, QJsonDocument(mObj).toJson(QJsonDocument::Indented)));
        QTest::qWait(450);
        QCOMPARE(gSpy.count(), 0);
        QCOMPARE(mSpy.count(), 0);

        // Service toggle change MUST emit accountChanged().
        gObj.insert(QStringLiteral("calendar_enabled"), false);
        QVERIFY(OAuthCommon::writePrivateAtomicFile(gPath, QJsonDocument(gObj).toJson(QJsonDocument::Indented)));
        mObj.insert(QStringLiteral("tasks_enabled"), false);
        QVERIFY(OAuthCommon::writePrivateAtomicFile(mPath, QJsonDocument(mObj).toJson(QJsonDocument::Indented)));
        QVERIFY(gSpy.wait(1000) || gSpy.count() >= 1);
        QVERIFY(mSpy.wait(1000) || mSpy.count() >= 1);
        QVERIFY(!gStore.calendarEnabled());
        QVERIFY(!mStore.tasksEnabled());
    }

    void phase50cHardening()
    {
        // escapeSystemdArg must double $, escape \ and ", and double %
        QCOMPARE(OAuthCommon::escapeSystemdArg(QStringLiteral("/tmp/a$b\\c\"d%e")),
                 QStringLiteral("/tmp/a$$b\\\\c\\\"d%%e"));

        // makeHardenedRequest must refuse non-HTTPS URLs when sending a bearer token
        const QNetworkRequest httpReq =
            OAuthCommon::makeHardenedRequest(QUrl(QStringLiteral("http://example.com/api")),
                                             QStringLiteral("tok_secret"), 5000);
        QVERIFY(!httpReq.url().isValid() || httpReq.url().isEmpty());
        QVERIFY(httpReq.rawHeader("Authorization").isEmpty());

        // readPrivateFileBounded rejects symlinks and oversized files
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString regularPath = dir.filePath(QStringLiteral("small.txt"));
        QVERIFY(OAuthCommon::writePrivateAtomicFile(regularPath, QByteArrayLiteral("hello")));
        QByteArray out;
        QVERIFY(OAuthCommon::readPrivateFileBounded(regularPath, 5, out));
        QCOMPARE(out, QByteArrayLiteral("hello"));
        QVERIFY(!OAuthCommon::readPrivateFileBounded(regularPath, 4, out));

        const QString linkPath = dir.filePath(QStringLiteral("link.txt"));
        QVERIFY(QFile::link(regularPath, linkPath));
        QVERIFY(!OAuthCommon::readPrivateFileBounded(linkPath, 64, out));

        // saveOAuthStateProtected refuses to downgrade a keyring-backed file to plaintext
        // when Secret Service is disabled, and tags fresh plaintext writes with "file".
        struct EnvGuard
        {
            const char* name;
            bool hadValue;
            QByteArray oldValue;
            EnvGuard(const char* n, const char* val)
                : name(n), hadValue(qEnvironmentVariableIsSet(n)), oldValue(qgetenv(n))
            {
                qputenv(name, val);
            }
            ~EnvGuard()
            {
                if (hadValue)
                {
                    qputenv(name, oldValue);
                }
                else
                {
                    qunsetenv(name);
                }
            }
        } disableKeyring("MAVERNIX_DISABLE_SECRET_SERVICE", "1");

        const QString existingKeyringPath = dir.filePath(QStringLiteral("keyring-backed.json"));
        QJsonObject keyringMarker;
        keyringMarker.insert(QStringLiteral("email"), QStringLiteral("lee@example.com"));
        keyringMarker.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
        QVERIFY(OAuthCommon::writePrivateAtomicFile(
            existingKeyringPath, QJsonDocument(keyringMarker).toJson(QJsonDocument::Indented)));

        QJsonObject replacement;
        replacement.insert(QStringLiteral("email"), QStringLiteral("lee@example.com"));
        replacement.insert(QStringLiteral("access_token"), QStringLiteral("tok"));
        replacement.insert(QStringLiteral("refresh_token"), QStringLiteral("ref"));
        QString err;
        QVERIFY(!OAuthCommon::saveOAuthStateProtected(
            existingKeyringPath, QStringLiteral("test-svc"), QStringLiteral("default"),
            QStringLiteral("Test"), replacement, &err));
        QVERIFY(!err.isEmpty());
        QVERIFY(err.contains(QStringLiteral("org.freedesktop.secrets")));
        QVERIFY(err.contains(QStringLiteral("refusing to downgrade")));

        const QString freshPlainPath = dir.filePath(QStringLiteral("fresh-plain.json"));
        err.clear();
        QVERIFY(OAuthCommon::saveOAuthStateProtected(
            freshPlainPath, QStringLiteral("test-svc"), QStringLiteral("default"),
            QStringLiteral("Test"), replacement, &err));
        QByteArray savedRaw;
        QVERIFY(OAuthCommon::readPrivateFileBounded(freshPlainPath, 4096, savedRaw));
        const QJsonObject savedObj = QJsonDocument::fromJson(savedRaw).object();
        QCOMPARE(savedObj.value(QStringLiteral("secret_storage")).toString(), QStringLiteral("file"));
    }
};

QTEST_MAIN(TestOAuthCommon)
#include "test-oauth-common.moc"

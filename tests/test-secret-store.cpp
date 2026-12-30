#include <QJsonObject>
#include <QTest>

#include "secret-store.hpp"

class TestSecretStore : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase()
    {
        qputenv("MAVERNIX_DISABLE_SECRET_SERVICE", "1");
    }

    void disabledStoreReturnsUnavailable()
    {
        QVERIFY(!SecretStore::isAvailable());
        QString out;
        QVERIFY(!SecretStore::lookupSecret(QStringLiteral("google-oauth"), QStringLiteral("default"), out));
        QVERIFY(out.isEmpty());
        QVERIFY(!SecretStore::storeSecret(QStringLiteral("google-oauth"), QStringLiteral("default"),
                                          QStringLiteral("label"), QStringLiteral("secret")));
        QVERIFY(SecretStore::clearSecret(QStringLiteral("google-oauth"), QStringLiteral("default")));
    }

    void oauthSecretSplitAndMerge()
    {
        QJsonObject full;
        full.insert(QStringLiteral("client_id"), QStringLiteral("cid-123"));
        full.insert(QStringLiteral("client_secret"), QStringLiteral("sec-456"));
        full.insert(QStringLiteral("access_token"), QStringLiteral("acc-789"));
        full.insert(QStringLiteral("refresh_token"), QStringLiteral("ref-000"));
        full.insert(QStringLiteral("email"), QStringLiteral("lee@example.com"));
        full.insert(QStringLiteral("calendar_enabled"), true);

        QVERIFY(SecretStoreUtil::hasPlaintextOAuthSecrets(full));

        const QJsonObject secrets = SecretStoreUtil::extractOAuthSecrets(full);
        QCOMPARE(secrets.value(QStringLiteral("client_id")).toString(), QStringLiteral("cid-123"));
        QCOMPARE(secrets.value(QStringLiteral("client_secret")).toString(), QStringLiteral("sec-456"));
        QCOMPARE(secrets.value(QStringLiteral("access_token")).toString(), QStringLiteral("acc-789"));
        QCOMPARE(secrets.value(QStringLiteral("refresh_token")).toString(), QStringLiteral("ref-000"));
        QVERIFY(!secrets.contains(QStringLiteral("email")));

        const QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(full);
        QVERIFY(!SecretStoreUtil::hasPlaintextOAuthSecrets(stripped));
        QVERIFY(!stripped.contains(QStringLiteral("client_id")));
        QVERIFY(!stripped.contains(QStringLiteral("client_secret")));
        QVERIFY(!stripped.contains(QStringLiteral("access_token")));
        QVERIFY(!stripped.contains(QStringLiteral("refresh_token")));
        QCOMPARE(stripped.value(QStringLiteral("email")).toString(), QStringLiteral("lee@example.com"));
        QCOMPARE(stripped.value(QStringLiteral("calendar_enabled")).toBool(), true);
        QCOMPARE(stripped.value(QStringLiteral("secret_storage")).toString(), QStringLiteral("secret-service"));

        const QJsonObject merged = SecretStoreUtil::mergeOAuthSecrets(stripped, secrets);
        QCOMPARE(merged.value(QStringLiteral("client_id")).toString(), QStringLiteral("cid-123"));
        QCOMPARE(merged.value(QStringLiteral("client_secret")).toString(), QStringLiteral("sec-456"));
        QCOMPARE(merged.value(QStringLiteral("access_token")).toString(), QStringLiteral("acc-789"));
        QCOMPARE(merged.value(QStringLiteral("refresh_token")).toString(), QStringLiteral("ref-000"));
        QCOMPARE(merged.value(QStringLiteral("email")).toString(), QStringLiteral("lee@example.com"));
    }
};

QTEST_MAIN(TestSecretStore)
#include "test-secret-store.moc"

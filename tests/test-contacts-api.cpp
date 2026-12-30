#include <QTest>
#include <QUrl>

#include "contacts-api.hpp"
#include "google-token.hpp"

class TestContactsApi : public QObject
{
    Q_OBJECT

  private slots:
    void parseAndFilterContacts()
    {
        const QByteArray raw =
            "{\"connections\":["
            "{"
            "\"resourceName\":\"people/c123\","
            "\"names\":[{\"displayName\":\"Alice Smith\"}],"
            "\"emailAddresses\":[{\"value\":\"alice@example.com\"}],"
            "\"phoneNumbers\":[{\"value\":\"+64 21 123 4567\"}],"
            "\"organizations\":[{\"name\":\"Acme\",\"title\":\"Engineer\"}],"
            "\"addresses\":[{\"formattedValue\":\"123 Main St, Auckland\"}],"
            "\"biographies\":[{\"value\":\"Team lead\"}],"
            "\"birthdays\":[{\"date\":{\"year\":1990,\"month\":4,\"day\":12}}],"
            "\"memberships\":[{\"contactGroupMembership\":{\"contactGroupId\":\"starred\"}}],"
            "\"photos\":[{\"url\":\"https://example.com/default.png\",\"default\":true},"
            "{\"url\":\"https://example.com/alice.png\",\"default\":false}]"
            "},"
            "{"
            "\"resourceName\":\"people/c456\","
            "\"names\":[{\"displayName\":\"Bob Jones\"}],"
            "\"emailAddresses\":[{\"value\":\"bob@work.nz\"}],"
            "\"phoneNumbers\":[{\"value\":\"09 555 0100\"}],"
            "\"birthdays\":[{\"date\":{\"month\":11,\"day\":3}}],"
            "\"photos\":[{\"url\":\"https://example.com/def.png\",\"default\":true}]"
            "}"
            "]}";

        const auto contacts = ContactsApiUtil::parseContactsJson(raw);
        QCOMPARE(contacts.size(), 2);

        const auto& alice = contacts[0];
        QCOMPARE(alice.resourceId, QStringLiteral("c123"));
        QCOMPARE(alice.name, QStringLiteral("Alice Smith"));
        QCOMPARE(alice.initials, QStringLiteral("AS"));
        QCOMPARE(alice.organization, QStringLiteral("Acme"));
        QCOMPARE(alice.jobTitle, QStringLiteral("Engineer"));
        QCOMPARE(alice.emails, QStringList{QStringLiteral("alice@example.com")});
        QCOMPARE(alice.phones, QStringList{QStringLiteral("+64 21 123 4567")});
        QCOMPARE(alice.addresses, QStringList{QStringLiteral("123 Main St, Auckland")});
        QCOMPARE(alice.notes, QStringLiteral("Team lead"));
        QCOMPARE(alice.birthday, QStringLiteral("Apr 12, 1990"));
        QCOMPARE(alice.starred, true);
        QCOMPARE(alice.photoUrl, QStringLiteral("https://example.com/alice.png"));
        QCOMPARE(alice.webUrl, QStringLiteral("https://contacts.google.com/person/c123"));

        const auto& bob = contacts[1];
        QCOMPARE(bob.starred, false);
        QCOMPARE(bob.birthday, QStringLiteral("Nov 3"));
        QVERIFY(bob.photoUrl.isEmpty());

        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QString(), false).size(), 2);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QString(), true).size(), 1);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("acme"), false).size(), 1);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("work.nz"), false).size(), 1);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("0100"), true).size(), 0);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("team lead"), true).size(), 1);
    }

    void urlAndMailtoSafetyAndEncoding()
    {
        QVERIFY(isSafeHttpUrl(QUrl(QStringLiteral("http://homeassistant.local:8123"))));
        QVERIFY(isSafeHttpUrl(QUrl(QStringLiteral("https://example.com/a"))));
        QVERIFY(!isSafeHttpUrl(QUrl(QStringLiteral("file:///etc/passwd"))));
        QVERIFY(!isSafeHttpUrl(QUrl(QStringLiteral("javascript:alert(1)"))));
        QVERIFY(!isSafeHttpUrl(QUrl(QStringLiteral("https://"))));

        QVERIFY(isSafeHttpsUrl(QUrl(QStringLiteral("https://lh3.googleusercontent.com/pic"))));
        QVERIFY(!isSafeHttpsUrl(QUrl(QStringLiteral("http://example.com/pic"))));

        const QUrl okMail = buildSafeMailtoUrl(QStringLiteral("alice@example.com"));
        QVERIFY(okMail.isValid());
        QCOMPARE(okMail.scheme(), QStringLiteral("mailto"));
        QCOMPARE(okMail.path(), QStringLiteral("alice@example.com"));

        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("alice@example.com?attach=/etc/passwd")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("alice@example.com&subject=hi")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("alice@example.com\nBcc:evil")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("not-an-email")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("a@b@c.com")).isValid());

        const QByteArray weirdId =
            "{\"connections\":[{\"resourceName\":\"people/c1?x=1#y\","
            "\"names\":[{\"displayName\":\"Test\"}]}]}";
        const auto parsed = ContactsApiUtil::parseContactsJson(weirdId);
        QCOMPARE(parsed.size(), 1);
        QCOMPARE(parsed[0].webUrl, QStringLiteral("https://contacts.google.com/person/c1%3Fx%3D1%23y"));
    }
};

QTEST_MAIN(TestContactsApi)
#include "test-contacts-api.moc"

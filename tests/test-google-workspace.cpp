#include "google-workspace.hpp"

#include <QDate>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

class TestGoogleWorkspace : public QObject
{
    Q_OBJECT

  private slots:
    void testParseTaskListsJson()
    {
        const QByteArray raw =
            "{\"items\":[{\"id\":\"l1\",\"title\":\"Personal\"},{\"id\":\"l2\",\"title\":\"\"}]}";
        const auto lists = GoogleWorkspaceUtil::parseTaskListsJson(raw);
        QCOMPARE(lists.size(), 2);
        QCOMPARE(lists[0].id, QStringLiteral("l1"));
        QCOMPARE(lists[0].title, QStringLiteral("Personal"));
        QCOMPARE(lists[1].title, QStringLiteral("Tasks"));
    }

    void testParseTasksJson()
    {
        const QByteArray raw =
            "{\"items\":["
            "{\"id\":\"t1\",\"title\":\"Overdue bill\",\"status\":\"needsAction\",\"due\":\"2026-12-29T00:00:00.000Z\"},"
            "{\"id\":\"t2\",\"title\":\"Today task\",\"status\":\"needsAction\",\"due\":\"2026-12-30T00:00:00.000Z\"},"
            "{\"id\":\"t3\",\"title\":\"Tomorrow task\",\"status\":\"needsAction\",\"due\":\"2026-12-31T00:00:00.000Z\"},"
            "{\"id\":\"t4\",\"title\":\"Future task\",\"status\":\"needsAction\",\"due\":\"2027-01-05T00:00:00.000Z\"},"
            "{\"id\":\"t5\",\"title\":\"Done\",\"status\":\"completed\"}"
            "]}";
        const auto tasks = GoogleWorkspaceUtil::parseTasksJson(
            raw, QStringLiteral("l1"), QStringLiteral("Personal"), QDate(2026, 12, 30));
        QCOMPARE(tasks.size(), 4);
        QVERIFY(tasks[0].overdue);
        QCOMPARE(tasks[0].dueLabel, QStringLiteral("Overdue"));
        QCOMPARE(tasks[1].dueLabel, QStringLiteral("Today"));
        QCOMPARE(tasks[2].dueLabel, QStringLiteral("Tomorrow"));
        QCOMPARE(tasks[3].dueLabel, QStringLiteral("Jan 5"));
    }

    void testBuildCreateTaskPayload()
    {
        const QByteArray raw = GoogleWorkspaceUtil::buildCreateTaskPayload(
            QStringLiteral("Buy milk"), QStringLiteral("2026-12-31"));
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        QCOMPARE(obj.value(QStringLiteral("title")).toString(), QStringLiteral("Buy milk"));
        QCOMPARE(obj.value(QStringLiteral("due")).toString(), QStringLiteral("2026-12-31T00:00:00.000Z"));
    }

    void testParseContactsJson()
    {
        const QByteArray raw =
            "{\"connections\":["
            "{\"resourceName\":\"people/c1\",\"names\":[{\"displayName\":\"Zara Smith\"}],"
            "\"emailAddresses\":[{\"value\":\"zara@example.com\"}],\"memberships\":[]},"
            "{\"resourceName\":\"people/c2\",\"names\":[{\"displayName\":\"Alex Jones\"}],"
            "\"phoneNumbers\":[{\"value\":\"+64 21 555 0100\"}],"
            "\"memberships\":[{\"contactGroupMembership\":{\"contactGroupId\":\"starred\"}}]},"
            "{\"resourceName\":\"people/c3\"}"
            "]}";
        const auto contacts = GoogleWorkspaceUtil::parseContactsJson(raw);
        QCOMPARE(contacts.size(), 2);
        QCOMPARE(contacts[0].name, QStringLiteral("Alex Jones"));
        QVERIFY(contacts[0].starred);
        QCOMPARE(contacts[0].initials, QStringLiteral("AJ"));
        QCOMPARE(contacts[0].webUrl, QStringLiteral("https://contacts.google.com/person/c2"));
        QCOMPARE(contacts[1].name, QStringLiteral("Zara Smith"));
        QCOMPARE(contacts[1].email, QStringLiteral("zara@example.com"));
    }

    void testMicrosoftWorkspaceParsing()
    {
        const auto lists = GoogleWorkspaceUtil::parseMicrosoftTaskListsJson(
            "{\"value\":[{\"id\":\"L1\",\"displayName\":\"Tasks\"}]}");
        QCOMPARE(lists.size(), 1);
        QCOMPARE(lists[0].id, QStringLiteral("ms:L1"));

        const auto tasks = GoogleWorkspaceUtil::parseMicrosoftTasksJson(
            "{\"value\":["
            "{\"id\":\"t1\",\"title\":\"Send report\",\"status\":\"notStarted\","
            "\"dueDateTime\":{\"dateTime\":\"2026-12-30T00:00:00.0000000\",\"timeZone\":\"UTC\"}},"
            "{\"id\":\"t2\",\"title\":\"Done\",\"status\":\"completed\"}"
            "]}",
            QStringLiteral("ms:L1"), QStringLiteral("Tasks"), QDate(2026, 12, 30));
        QCOMPARE(tasks.size(), 1);
        QCOMPARE(tasks[0].dueLabel, QStringLiteral("Today"));

        const QJsonObject payload = QJsonDocument::fromJson(
            GoogleWorkspaceUtil::buildMicrosoftCreateTaskPayload(QStringLiteral("Renew"), QStringLiteral("2027-01-04")))
            .object();
        QCOMPARE(payload.value(QStringLiteral("title")).toString(), QStringLiteral("Renew"));
        QCOMPARE(payload.value(QStringLiteral("dueDateTime")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2027-01-04T00:00:00"));

        const auto contacts = GoogleWorkspaceUtil::parseMicrosoftContactsJson(
            "{\"value\":[{\"id\":\"c1\",\"displayName\":\"Sam Taylor\","
            "\"emailAddresses\":[{\"address\":\"sam@example.com\"}],"
            "\"mobilePhone\":\"+64 21 111\",\"categories\":[\"Starred\"]}]}");
        QCOMPARE(contacts.size(), 1);
        QCOMPARE(contacts[0].resourceId, QStringLiteral("ms:c1"));
        QVERIFY(contacts[0].starred);
        QCOMPARE(contacts[0].email, QStringLiteral("sam@example.com"));
    }
};

QTEST_MAIN(TestGoogleWorkspace)
#include "test-google-workspace.moc"

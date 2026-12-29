#include <QDate>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include "reminders-api.hpp"

class TestRemindersApi : public QObject
{
    Q_OBJECT

  private slots:
    void parseTaskLists()
    {
        const QByteArray raw =
            "{\"items\":["
            "{\"id\":\"list1\",\"title\":\"Personal\"},"
            "{\"id\":\"list2\",\"title\":\"\"},"
            "{\"title\":\"No ID\"}"
            "]}";
        const auto lists = RemindersApiUtil::parseTaskListsJson(raw);
        QCOMPARE(lists.size(), 2);
        QCOMPARE(lists[0].id, QStringLiteral("list1"));
        QCOMPARE(lists[0].title, QStringLiteral("Personal"));
        QCOMPARE(lists[1].id, QStringLiteral("list2"));
        QCOMPARE(lists[1].title, QStringLiteral("Tasks"));
    }

    void parseTasksAndDueLabels()
    {
        const QDate today(2026, 12, 30);
        const QByteArray raw =
            "{\"items\":["
            "{\"id\":\"t1\",\"title\":\"Pay bill\",\"due\":\"2026-12-28T00:00:00.000Z\",\"status\":\"needsAction\",\"notes\":\"Power\"},"
            "{\"id\":\"t2\",\"title\":\"Buy milk\",\"due\":\"2026-12-30T00:00:00.000Z\",\"status\":\"needsAction\"},"
            "{\"id\":\"t3\",\"title\":\"Call Mum\",\"due\":\"2026-12-31T00:00:00.000Z\",\"status\":\"needsAction\"},"
            "{\"id\":\"t4\",\"title\":\"Plan trip\",\"due\":\"2027-01-05T00:00:00.000Z\",\"status\":\"needsAction\"},"
            "{\"id\":\"t5\",\"title\":\"Done task\",\"due\":\"2026-12-20T00:00:00.000Z\",\"status\":\"completed\"},"
            "{\"id\":\"t6\",\"title\":\"Deleted\",\"deleted\":true},"
            "{\"id\":\"t7\",\"title\":\"   \"}"
            "]}";

        const auto tasks = RemindersApiUtil::parseTasksJson(raw, QStringLiteral("l1"), QStringLiteral("Home"), today, true);
        QCOMPARE(tasks.size(), 5);

        QCOMPARE(tasks[0].dueLabel, QStringLiteral("Overdue"));
        QCOMPARE(tasks[0].overdue, true);
        QCOMPARE(tasks[0].completed, false);
        QCOMPARE(tasks[0].notes, QStringLiteral("Power"));

        QCOMPARE(tasks[1].dueLabel, QStringLiteral("Today"));
        QCOMPARE(tasks[1].overdue, false);

        QCOMPARE(tasks[2].dueLabel, QStringLiteral("Tomorrow"));
        QCOMPARE(tasks[3].dueLabel, QStringLiteral("Jan 5"));

        QCOMPARE(tasks[4].completed, true);
        QCOMPARE(tasks[4].overdue, false);

        QCOMPARE(RemindersApiUtil::countDueTodayOrOverdue(tasks), 2);

        const auto incompleteOnly =
            RemindersApiUtil::parseTasksJson(raw, QStringLiteral("l1"), QStringLiteral("Home"), today, false);
        QCOMPARE(incompleteOnly.size(), 4);
    }

    void buildPayloads()
    {
        const QByteArray createRaw = RemindersApiUtil::buildTaskPayload(
            QStringLiteral("  Write tests  "), QStringLiteral("Cover edge cases"),
            QStringLiteral("2026-12-31"), QStringLiteral("needsAction"));
        const QJsonObject createObj = QJsonDocument::fromJson(createRaw).object();
        QCOMPARE(createObj.value(QStringLiteral("title")).toString(), QStringLiteral("Write tests"));
        QCOMPARE(createObj.value(QStringLiteral("notes")).toString(), QStringLiteral("Cover edge cases"));
        QCOMPARE(createObj.value(QStringLiteral("due")).toString(), QStringLiteral("2026-12-31T00:00:00.000Z"));
        QCOMPARE(createObj.value(QStringLiteral("status")).toString(), QStringLiteral("needsAction"));

        const QByteArray clearDueRaw =
            RemindersApiUtil::buildTaskPayload(QStringLiteral("No date"), QString(), QStringLiteral("-"));
        const QJsonObject clearObj = QJsonDocument::fromJson(clearDueRaw).object();
        QVERIFY(clearObj.contains(QStringLiteral("due")));
        QVERIFY(clearObj.value(QStringLiteral("due")).isNull());
    }
};

QTEST_MAIN(TestRemindersApi)
#include "test-reminders-api.moc"

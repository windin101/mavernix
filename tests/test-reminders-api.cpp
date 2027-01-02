#include <QDate>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "reminders-alerts.hpp"
#include "reminders-api.hpp"
#include "reminders-store.hpp"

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

    void parseSubtasksAndInlineTags()
    {
        const QDate today(2026, 12, 30);
        const QByteArray raw =
            "{\"items\":[{"
            "\"id\":\"t1\",\"title\":\"Pack tent\",\"parent\":\"p1\",\"position\":\"00001\","
            "\"notes\":\"Remember pegs #camping #Trip, check poles #camping\","
            "\"completed\":\"2026-12-29T10:00:00.000Z\",\"status\":\"completed\""
            "}]}";
        const auto tasks = RemindersApiUtil::parseTasksJson(raw, QStringLiteral("l1"), QStringLiteral("Camp"), today, true);
        QCOMPARE(tasks.size(), 1);
        QCOMPARE(tasks[0].parentId, QStringLiteral("p1"));
        QCOMPARE(tasks[0].position, QStringLiteral("00001"));
        QCOMPARE(tasks[0].completedAt, QStringLiteral("2026-12-29T10:00:00.000Z"));
        QCOMPARE(tasks[0].inlineTags, (QStringList{QStringLiteral("camping"), QStringLiteral("trip")}));

        const QString updated = RemindersApiUtil::setInlineTagsInNotes(
            QStringLiteral("Buy fuel\n#old"), {QStringLiteral("Trip"), QStringLiteral("#gear")});
        QCOMPARE(updated, QStringLiteral("Buy fuel\n#gear #trip"));
        QCOMPARE(RemindersApiUtil::extractInlineTags(updated),
                 (QStringList{QStringLiteral("gear"), QStringLiteral("trip")}));
    }

    void storeRoundTripAndPermissions()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("reminders.json"));

        RemindersStoreData d;
        ListMeta lm;
        lm.colorHex = QStringLiteral("#ff9500");
        lm.iconId = QStringLiteral("cart");
        lm.pinned = true;
        lm.listType = ReminderListType::Groceries;
        lm.layout = ReminderViewLayout::Columns;
        lm.sortMode = ReminderSortMode::Priority;
        lm.showCompleted = true;
        lm.sections.append({QStringLiteral("s1"), QStringLiteral("Produce"), false});
        d.lists.insert(QStringLiteral("l1"), lm);
        d.groups.append({QStringLiteral("g1"), QStringLiteral("Personal"), true});
        d.smartLists.append({QStringLiteral("sm1"), QStringLiteral("Urgent"), QStringLiteral("#ff3b30"),
                             QStringLiteral("flag"), QStringLiteral("work"), true, 2, 1});
        TaskMeta tm;
        tm.flagged = true;
        tm.priority = ReminderPriority::High;
        tm.repeat = ReminderRepeat::Weekly;
        tm.earlyReminderMinutes = 30;
        d.tasks.insert(RemindersStoreUtil::taskKey(QStringLiteral("l1"), QStringLiteral("t1")), tm);
        d.showFlaggedTile = false;

        QVERIFY(RemindersStoreUtil::saveStore(d, path));
        const QFileInfo fi(path);
        QVERIFY(fi.exists());
        QVERIFY((fi.permissions() & QFile::ReadGroup) == 0);
        QVERIFY((fi.permissions() & QFile::ReadOther) == 0);

        const RemindersStoreData loaded = RemindersStoreUtil::loadStore(path);
        QCOMPARE(loaded.lists.value(QStringLiteral("l1")).colorHex, QStringLiteral("#ff9500"));
        QCOMPARE(loaded.lists.value(QStringLiteral("l1")).iconId, QStringLiteral("cart"));
        QCOMPARE(loaded.lists.value(QStringLiteral("l1")).pinned, true);
        QCOMPARE(loaded.lists.value(QStringLiteral("l1")).listType, ReminderListType::Groceries);
        QCOMPARE(loaded.lists.value(QStringLiteral("l1")).sections.size(), 1);
        QCOMPARE(loaded.groups.size(), 1);
        QCOMPARE(loaded.groups[0].collapsed, true);
        QCOMPARE(loaded.smartLists.size(), 1);
        QCOMPARE(loaded.smartLists[0].tagFilter, QStringLiteral("work"));
        const TaskMeta ltm = loaded.tasks.value(RemindersStoreUtil::taskKey(QStringLiteral("l1"), QStringLiteral("t1")));
        QCOMPARE(ltm.flagged, true);
        QCOMPARE(ltm.priority, ReminderPriority::High);
        QCOMPARE(ltm.repeat, ReminderRepeat::Weekly);
        QCOMPARE(ltm.earlyReminderMinutes, 30);
        QCOMPARE(loaded.showFlaggedTile, false);
    }

    void groceryCategorizationAndSmartListRules()
    {
        QCOMPARE(RemindersStoreUtil::categorizeGroceryItem(QStringLiteral("Strawberries")), QStringLiteral("Produce"));
        QCOMPARE(RemindersStoreUtil::categorizeGroceryItem(QStringLiteral("Oat Milk")), QStringLiteral("Dairy & Eggs"));
        QCOMPARE(RemindersStoreUtil::categorizeGroceryItem(QStringLiteral("Sourdough bread")), QStringLiteral("Bakery"));
        QCOMPARE(RemindersStoreUtil::categorizeGroceryItem(QStringLiteral("Shampoo")),
                 QStringLiteral("Personal Care & Health"));
        QCOMPARE(RemindersStoreUtil::categorizeGroceryItem(QStringLiteral("Laundry detergent")),
                 QStringLiteral("Household"));
        QCOMPARE(RemindersStoreUtil::categorizeGroceryItem(QStringLiteral("Mystery widget")), QStringLiteral("Other"));

        const QDate today(2026, 12, 30);
        RemindersApiUtil::Task task;
        task.dueDate = QStringLiteral("2026-12-30");
        task.inlineTags = {QStringLiteral("work"), QStringLiteral("urgent")};
        TaskMeta meta;
        meta.flagged = true;
        meta.priority = ReminderPriority::High;
        CustomSmartList rule{QStringLiteral("r1"), QStringLiteral("Focus"), QStringLiteral("#ff3b30"),
                             QStringLiteral("bolt"), QStringLiteral("#work"), true, 2, 1};
        QVERIFY(RemindersStoreUtil::matchesCustomSmartList(task, meta, rule, today));
        task.completed = true;
        QVERIFY(!RemindersStoreUtil::matchesCustomSmartList(task, meta, rule, today));

        QCOMPARE(RemindersStoreUtil::nextRepeatDate(today, ReminderRepeat::Daily), QDate(2026, 12, 31));
        QCOMPARE(RemindersStoreUtil::nextRepeatDate(today, ReminderRepeat::Weekly), QDate(2027, 1, 6));
        QCOMPARE(RemindersStoreUtil::nextRepeatDate(today, ReminderRepeat::Monthly), QDate(2027, 1, 30));
        QCOMPARE(RemindersStoreUtil::nextRepeatDate(today, ReminderRepeat::Yearly), QDate(2027, 12, 30));
    }

    void subtaskOrderingAndCollapse()
    {
        auto makeTask = [](const QString& id, const QString& title, const QString& parentId = QString()) {
            RemindersApiUtil::Task t;
            t.id = id;
            t.listId = QStringLiteral("l1");
            t.title = title;
            t.parentId = parentId;
            return t;
        };

        const QList<RemindersApiUtil::Task> tasks = {
            makeTask(QStringLiteral("c1"), QStringLiteral("Sub A1"), QStringLiteral("p1")),
            makeTask(QStringLiteral("p1"), QStringLiteral("Parent A")),
            makeTask(QStringLiteral("p2"), QStringLiteral("Parent B")),
            makeTask(QStringLiteral("c2"), QStringLiteral("Sub A2"), QStringLiteral("p1")),
            makeTask(QStringLiteral("or1"), QStringLiteral("Orphan"), QStringLiteral("missing")),
        };

        const auto counts = RemindersStoreUtil::countSubtasksByParent(tasks);
        QCOMPARE(counts.value(RemindersStoreUtil::taskKey(QStringLiteral("l1"), QStringLiteral("p1"))), 2);
        QCOMPARE(counts.value(RemindersStoreUtil::taskKey(QStringLiteral("l1"), QStringLiteral("p2"))), 0);

        const auto expanded = RemindersStoreUtil::orderTasksWithSubtasks(tasks);
        QCOMPARE(expanded.size(), 5);
        QCOMPARE(expanded[0].id, QStringLiteral("p1"));
        QCOMPARE(expanded[1].id, QStringLiteral("c1"));
        QCOMPARE(expanded[2].id, QStringLiteral("c2"));
        QCOMPARE(expanded[3].id, QStringLiteral("p2"));
        QCOMPARE(expanded[4].id, QStringLiteral("or1"));

        const QSet<QString> collapsed{RemindersStoreUtil::taskKey(QStringLiteral("l1"), QStringLiteral("p1"))};
        const auto folded = RemindersStoreUtil::orderTasksWithSubtasks(tasks, collapsed);
        QCOMPARE(folded.size(), 3);
        QCOMPARE(folded[0].id, QStringLiteral("p1"));
        QCOMPARE(folded[1].id, QStringLiteral("p2"));
        QCOMPARE(folded[2].id, QStringLiteral("or1"));
    }

    void sectionAndGroceryBucketing()
    {
        auto makeTask = [](const QString& id, const QString& title, const QString& parentId = QString()) {
            RemindersApiUtil::Task t;
            t.id = id;
            t.listId = QStringLiteral("l1");
            t.title = title;
            t.parentId = parentId;
            return t;
        };

        // Standard list with manual sections (including an empty section + subtask inheriting parent's section)
        ListMeta stdMeta;
        stdMeta.listType = ReminderListType::Standard;
        stdMeta.sections.append({QStringLiteral("s1"), QStringLiteral("Plan"), false});
        stdMeta.sections.append({QStringLiteral("s2"), QStringLiteral("Pack"), true});
        stdMeta.sections.append({QStringLiteral("s3"), QStringLiteral("Empty"), false});

        const QList<RemindersApiUtil::Task> stdTasks = {
            makeTask(QStringLiteral("u1"), QStringLiteral("Loose task")),
            makeTask(QStringLiteral("p1"), QStringLiteral("Book camp")),
            makeTask(QStringLiteral("c1"), QStringLiteral("Call ranger"), QStringLiteral("p1")),
        };
        QHash<QString, TaskMeta> metas;
        TaskMeta pm;
        pm.sectionId = QStringLiteral("s1");
        metas.insert(RemindersStoreUtil::taskKey(QStringLiteral("l1"), QStringLiteral("p1")), pm);

        const auto stdBuckets = RemindersStoreUtil::buildCustomListBuckets(stdTasks, stdMeta, metas);
        QCOMPARE(stdBuckets.size(), 4); // Others + Plan + Pack + Empty
        QCOMPARE(stdBuckets[0].title, QStringLiteral("Others"));
        QCOMPARE(stdBuckets[0].tasks.size(), 1);
        QCOMPARE(stdBuckets[1].title, QStringLiteral("Plan"));
        QCOMPARE(stdBuckets[1].isManualSection, true);
        QCOMPARE(stdBuckets[1].tasks.size(), 2);
        QCOMPARE(stdBuckets[1].tasks[0].id, QStringLiteral("p1"));
        QCOMPARE(stdBuckets[1].tasks[1].id, QStringLiteral("c1"));
        QCOMPARE(stdBuckets[2].title, QStringLiteral("Pack"));
        QCOMPARE(stdBuckets[2].collapsed, true);
        QCOMPARE(stdBuckets[3].title, QStringLiteral("Empty"));
        QCOMPARE(stdBuckets[3].tasks.size(), 0);

        // Groceries list canonical order + collapsedCategories persistence
        ListMeta gMeta;
        gMeta.listType = ReminderListType::Groceries;
        gMeta.collapsedCategories = {QStringLiteral("Produce")};
        const QList<RemindersApiUtil::Task> gTasks = {
            makeTask(QStringLiteral("g1"), QStringLiteral("Shampoo")),
            makeTask(QStringLiteral("g2"), QStringLiteral("Strawberries")),
            makeTask(QStringLiteral("g3"), QStringLiteral("Organic note"), QStringLiteral("g2")),
        };
        const auto gBuckets = RemindersStoreUtil::buildCustomListBuckets(gTasks, gMeta, {});
        QCOMPARE(gBuckets.size(), 2);
        QCOMPARE(gBuckets[0].title, QStringLiteral("Produce"));
        QCOMPARE(gBuckets[0].isGroceryCategory, true);
        QCOMPARE(gBuckets[0].collapsed, true);
        QCOMPARE(gBuckets[0].tasks.size(), 2);
        QCOMPARE(gBuckets[1].title, QStringLiteral("Personal Care & Health"));
        QCOMPARE(gBuckets[1].collapsed, false);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("reminders.json"));
        RemindersStoreData d;
        d.lists.insert(QStringLiteral("l1"), gMeta);
        QVERIFY(RemindersStoreUtil::saveStore(d, path));
        const RemindersStoreData loaded = RemindersStoreUtil::loadStore(path);
        QCOMPARE(loaded.lists.value(QStringLiteral("l1")).collapsedCategories,
                 (QStringList{QStringLiteral("Produce")}));
    }

    void templateSnapshotAndPersistence()
    {
        ListMeta lm;
        lm.colorHex = QStringLiteral("#ff9500");
        lm.iconId = QStringLiteral("tent");
        lm.listType = ReminderListType::Standard;
        lm.sections.append({QStringLiteral("s1"), QStringLiteral("Gear"), false});

        RemindersApiUtil::Task t1;
        t1.id = QStringLiteral("t1");
        t1.listId = QStringLiteral("l1");
        t1.title = QStringLiteral("Tent");
        t1.notes = QStringLiteral("Check pegs");
        t1.completed = false;

        RemindersApiUtil::Task t2;
        t2.id = QStringLiteral("t2");
        t2.listId = QStringLiteral("l1");
        t2.title = QStringLiteral("Already packed");
        t2.completed = true;

        QHash<QString, TaskMeta> metas;
        TaskMeta m1;
        m1.sectionId = QStringLiteral("s1");
        m1.priority = ReminderPriority::High;
        m1.flagged = true;
        metas.insert(RemindersStoreUtil::taskKey(QStringLiteral("l1"), QStringLiteral("t1")), m1);

        const ListTemplate tpl =
            RemindersStoreUtil::makeListTemplate(QStringLiteral("Camping"), QStringLiteral("l1"), lm, {t1, t2}, metas);
        QCOMPARE(tpl.name, QStringLiteral("Camping"));
        QCOMPARE(tpl.colorHex, QStringLiteral("#ff9500"));
        QCOMPARE(tpl.iconId, QStringLiteral("tent"));
        QCOMPARE(tpl.items.size(), 1);
        QCOMPARE(tpl.items[0].title, QStringLiteral("Tent"));
        QCOMPARE(tpl.items[0].sectionName, QStringLiteral("Gear"));
        QCOMPARE(tpl.items[0].priority, ReminderPriority::High);
        QCOMPARE(tpl.items[0].flagged, true);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("reminders.json"));
        RemindersStoreData d;
        d.templates.append(tpl);
        QVERIFY(RemindersStoreUtil::saveStore(d, path));
        const RemindersStoreData loaded = RemindersStoreUtil::loadStore(path);
        QCOMPARE(loaded.templates.size(), 1);
        QCOMPARE(loaded.templates[0].items.size(), 1);
        QCOMPARE(loaded.templates[0].items[0].sectionName, QStringLiteral("Gear"));
    }

    void alertSchedulingAndDeduplication()
    {
        RemindersStoreData store;
        store.defaultTodayAlertHour = 9;

        RemindersApiUtil::Task timed;
        timed.id = QStringLiteral("t1");
        timed.listId = QStringLiteral("l1");
        timed.listTitle = QStringLiteral("Work");
        timed.title = QStringLiteral("Standup");
        timed.dueDate = QStringLiteral("2027-01-01");
        TaskMeta timedMeta;
        timedMeta.dueTime = QStringLiteral("10:00");
        timedMeta.earlyReminderMinutes = 15;
        store.tasks.insert(RemindersStoreUtil::taskKey(timed.listId, timed.id), timedMeta);

        RemindersApiUtil::Task dateOnly;
        dateOnly.id = QStringLiteral("t2");
        dateOnly.listId = QStringLiteral("l1");
        dateOnly.title = QStringLiteral("Pay rent");
        dateOnly.dueDate = QStringLiteral("2027-01-01");

        RemindersApiUtil::Task done = timed;
        done.id = QStringLiteral("t3");
        done.completed = true;

        QCOMPARE(RemindersAlertsUtil::computeDueDateTime(timed, timedMeta, 9),
                 QDateTime(QDate(2027, 1, 1), QTime(10, 0)));
        QCOMPARE(RemindersAlertsUtil::computeDueDateTime(dateOnly, TaskMeta{}, 9),
                 QDateTime(QDate(2027, 1, 1), QTime(9, 0)));
        QVERIFY(!RemindersAlertsUtil::computeDueDateTime(done, timedMeta, 9).isValid());

        const QList<RemindersApiUtil::Task> all = {timed, dateOnly, done};

        // 09:45 -> triggers 15-min early reminder for timed task only
        const auto earlyAlerts =
            RemindersAlertsUtil::collectDueAlerts(all, store, QDateTime(QDate(2027, 1, 1), QTime(9, 45)), {});
        QCOMPARE(earlyAlerts.size(), 1);
        QCOMPARE(earlyAlerts[0].title, QStringLiteral("Standup"));
        QVERIFY(earlyAlerts[0].body.contains(QStringLiteral("15 min")));

        // Deduplication skips already-notified key
        const QSet<QString> seen{earlyAlerts[0].key};
        QVERIFY(RemindersAlertsUtil::collectDueAlerts(all, store, QDateTime(QDate(2027, 1, 1), QTime(9, 45)), seen)
                    .isEmpty());

        // 09:00 -> triggers date-only task at defaultTodayAlertHour
        const auto dayAlerts =
            RemindersAlertsUtil::collectDueAlerts(all, store, QDateTime(QDate(2027, 1, 1), QTime(9, 0)), {});
        QCOMPARE(dayAlerts.size(), 1);
        QCOMPARE(dayAlerts[0].title, QStringLiteral("Pay rent"));

        // 10:00 -> triggers due-now alert for timed task
        const auto dueAlerts =
            RemindersAlertsUtil::collectDueAlerts(all, store, QDateTime(QDate(2027, 1, 1), QTime(10, 0)), {});
        QCOMPARE(dueAlerts.size(), 1);
        QCOMPARE(dueAlerts[0].title, QStringLiteral("Standup"));
        QVERIFY(dueAlerts[0].body.contains(QStringLiteral("Due now")));

        // 12:00 -> nothing in window
        QVERIFY(RemindersAlertsUtil::collectDueAlerts(all, store, QDateTime(QDate(2027, 1, 1), QTime(12, 0)), {})
                    .isEmpty());
    }

    void urlValidationAndFullMetaRoundTrip()
    {
        QVERIFY(RemindersStoreUtil::isSafeReminderUrl(QStringLiteral("https://example.com/docs")));
        QVERIFY(RemindersStoreUtil::isSafeReminderUrl(QStringLiteral("http://localhost:8080/x")));
        QVERIFY(!RemindersStoreUtil::isSafeReminderUrl(QString()));
        QVERIFY(!RemindersStoreUtil::isSafeReminderUrl(QStringLiteral("   ")));
        QVERIFY(!RemindersStoreUtil::isSafeReminderUrl(QStringLiteral("file:///etc/passwd")));
        QVERIFY(!RemindersStoreUtil::isSafeReminderUrl(QStringLiteral("javascript:alert(1)")));
        QVERIFY(!RemindersStoreUtil::isSafeReminderUrl(QStringLiteral("ftp://example.com/a")));
        QVERIFY(!RemindersStoreUtil::isSafeReminderUrl(QStringLiteral("https://")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("reminders.json"));

        RemindersStoreData d;
        d.defaultListId = QStringLiteral("list-home");
        d.defaultTodayAlertHour = 8;
        d.refreshIntervalMinutes = 30;
        TaskMeta tm;
        tm.dueTime = QStringLiteral("14:30");
        tm.url = QStringLiteral("https://example.com/spec");
        tm.repeat = ReminderRepeat::Monthly;
        tm.earlyReminderMinutes = 60;
        d.tasks.insert(RemindersStoreUtil::taskKey(QStringLiteral("list-home"), QStringLiteral("t1")), tm);

        QVERIFY(RemindersStoreUtil::saveStore(d, path));
        const RemindersStoreData loaded = RemindersStoreUtil::loadStore(path);
        QCOMPARE(loaded.defaultListId, QStringLiteral("list-home"));
        QCOMPARE(loaded.defaultTodayAlertHour, 8);
        QCOMPARE(loaded.refreshIntervalMinutes, 30);
        const TaskMeta ltm =
            loaded.tasks.value(RemindersStoreUtil::taskKey(QStringLiteral("list-home"), QStringLiteral("t1")));
        QCOMPARE(ltm.dueTime, QStringLiteral("14:30"));
        QCOMPARE(ltm.url, QStringLiteral("https://example.com/spec"));
        QCOMPARE(ltm.repeat, ReminderRepeat::Monthly);
        QCOMPARE(ltm.earlyReminderMinutes, 60);
    }

    void parseMicrosoftTaskLists()
    {
        const QByteArray raw =
            "{\"value\":["
            "{\"id\":\"L1\",\"displayName\":\"Tasks\",\"wellknownListName\":\"defaultList\"},"
            "{\"id\":\"L2\",\"displayName\":\"Shopping\",\"wellknownListName\":\"none\"}"
            "]}";
        const auto lists = RemindersApiUtil::parseMicrosoftTaskListsJson(raw);
        QCOMPARE(lists.size(), 2);
        QCOMPARE(lists[0].id, QStringLiteral("ms:L1"));
        QCOMPARE(lists[0].title, QStringLiteral("Tasks"));
        QCOMPARE(lists[0].provider, RemindersApiUtil::TaskProvider::Microsoft);
        QCOMPARE(lists[0].isWellknown, true);
        QCOMPARE(lists[1].id, QStringLiteral("ms:L2"));
        QCOMPARE(lists[1].isWellknown, false);
    }

    void parseMicrosoftTasksAndChecklistItems()
    {
        const QDate today(2026, 12, 30);
        const QByteArray raw =
            "{\"value\":["
            "{\"id\":\"t1\",\"title\":\"Prepare trip\",\"status\":\"notStarted\","
            "\"body\":{\"contentType\":\"html\",\"content\":\"<p>Book flights &amp; hotel</p><p>#travel</p>\"},"
            "\"dueDateTime\":{\"dateTime\":\"2026-12-30T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"checklistItems\":["
            "{\"id\":\"c1\",\"displayName\":\"Passport\",\"isChecked\":true},"
            "{\"id\":\"c2\",\"displayName\":\"Charger\",\"isChecked\":false}"
            "]},"
            "{\"id\":\"t2\",\"title\":\"Old task\",\"status\":\"completed\","
            "\"dueDateTime\":{\"dateTime\":\"2026-12-20T00:00:00.0000000\",\"timeZone\":\"UTC\"}}"
            "]}";

        const auto all = RemindersApiUtil::parseMicrosoftTasksJson(
            raw, QStringLiteral("ms:L1"), QStringLiteral("Tasks"), today, true);
        QCOMPARE(all.size(), 4);
        QCOMPARE(all[0].id, QStringLiteral("t1"));
        QVERIFY(all[0].notes.contains(QStringLiteral("Book flights & hotel")));
        QVERIFY(!all[0].notes.contains(QStringLiteral("<p>")));
        QCOMPARE(all[0].dueDate, QStringLiteral("2026-12-30"));
        QCOMPARE(all[0].dueLabel, QStringLiteral("Today"));
        QVERIFY(all[0].inlineTags.contains(QStringLiteral("travel")));

        QCOMPARE(all[1].parentId, QStringLiteral("t1"));
        QCOMPARE(all[1].completed, true);
        QString pId, itemId;
        QVERIFY(RemindersApiUtil::splitMicrosoftChecklistId(all[1].id, pId, itemId));
        QCOMPARE(pId, QStringLiteral("t1"));
        QCOMPARE(itemId, QStringLiteral("c1"));

        QCOMPARE(all[2].title, QStringLiteral("Charger"));
        QCOMPARE(all[2].completed, false);
        QCOMPARE(all[3].id, QStringLiteral("t2"));
        QCOMPARE(all[3].completed, true);

        const auto openOnly = RemindersApiUtil::parseMicrosoftTasksJson(
            raw, QStringLiteral("ms:L1"), QStringLiteral("Tasks"), today, false);
        QCOMPARE(openOnly.size(), 2);
        QCOMPARE(openOnly[0].id, QStringLiteral("t1"));
        QCOMPARE(openOnly[1].title, QStringLiteral("Charger"));
    }

    void buildMicrosoftTaskPayload()
    {
        const QJsonObject created = QJsonDocument::fromJson(
            RemindersApiUtil::buildMicrosoftTaskPayload(
                QStringLiteral("Pay bill"), QStringLiteral("Power company"), QStringLiteral("2027-01-05"),
                QStringLiteral("needsAction")))
            .object();
        QCOMPARE(created.value(QStringLiteral("title")).toString(), QStringLiteral("Pay bill"));
        QCOMPARE(created.value(QStringLiteral("body")).toObject().value(QStringLiteral("content")).toString(),
                 QStringLiteral("Power company"));
        QCOMPARE(created.value(QStringLiteral("dueDateTime")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2027-01-05T00:00:00"));
        QCOMPARE(created.value(QStringLiteral("status")).toString(), QStringLiteral("notStarted"));

        const QJsonObject cleared = QJsonDocument::fromJson(
            RemindersApiUtil::buildMicrosoftTaskPayload(
                QStringLiteral("Pay bill"), QString(), QStringLiteral("-"), QStringLiteral("completed")))
            .object();
        QVERIFY(cleared.value(QStringLiteral("dueDateTime")).isNull());
        QCOMPARE(cleared.value(QStringLiteral("status")).toString(), QStringLiteral("completed"));
    }

    void localOnMyMacCrudAndPersistence()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString storePath = dir.filePath(QStringLiteral("reminders-local.json"));

        RemindersClient r1;
        r1.setLocalStorePath(storePath);
        QVERIFY(r1.isEnabled());
        QVERIFY(!r1.lists().isEmpty());
        const QString defList = r1.lists().first().id;
        QVERIFY(RemindersApiUtil::isLocalListId(defList));

        QString newId;
        r1.createTask(defList, QStringLiteral("Buy milk"), QStringLiteral("#errands"),
                      QStringLiteral("2027-02-10"), QString(), QString(),
                      [&newId](const QString& id) { newId = id; });
        QVERIFY(!newId.isEmpty());
        QCOMPARE(r1.tasks().size(), 1);

        RemindersClient r2;
        r2.setLocalStorePath(storePath);
        QCOMPARE(r2.tasks().size(), 1);
        QCOMPARE(r2.tasks().first().title, QStringLiteral("Buy milk"));

        r2.updateTask(defList, newId, QStringLiteral("Buy oat milk"), QStringLiteral("#errands"), QStringLiteral("2027-02-11"));
        QCOMPARE(r2.tasks().first().title, QStringLiteral("Buy oat milk"));

        r2.setTaskCompleted(defList, newId, true);
        QVERIFY(r2.tasks().first().completed);

        r2.clearCompleted(defList);
        QVERIFY(r2.tasks().isEmpty());
    }
};

QTEST_MAIN(TestRemindersApi)
#include "test-reminders-api.moc"

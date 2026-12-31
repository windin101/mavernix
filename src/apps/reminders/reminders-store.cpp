#include "reminders-store.hpp"
#include "google-token.hpp"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

#include <algorithm>

namespace
{

int clampRefresh(int mins)
{
    static constexpr int kAllowed[] = {0, 1, 5, 15, 30, 60};
    for (int v : kAllowed)
    {
        if (mins == v)
        {
            return v;
        }
    }
    return 15;
}

QString validColorOr(const QString& hex, const QString& fallback)
{
    const QColor c(hex.trimmed());
    return c.isValid() ? c.name(QColor::HexRgb) : fallback;
}

bool containsAnyWord(const QString& lower, const QStringList& keywords)
{
    for (const QString& kw : keywords)
    {
        int from = 0;
        while ((from = lower.indexOf(kw, from)) >= 0)
        {
            const bool startOk = (from == 0) || !lower.at(from - 1).isLetter();
            if (startOk)
            {
                if (kw.size() > 3)
                {
                    return true;
                }
                const int end = from + kw.size();
                if (end >= lower.size() || !lower.at(end).isLetter())
                {
                    return true;
                }
                if (lower.at(end) == QLatin1Char('s') &&
                    (end + 1 >= lower.size() || !lower.at(end + 1).isLetter()))
                {
                    return true;
                }
            }
            ++from;
        }
    }
    return false;
}

} // namespace

namespace RemindersStoreUtil
{

QString defaultStorePath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg).filePath(QStringLiteral("mavernix/reminders.json"));
}

QString taskKey(const QString& listId, const QString& taskId)
{
    return listId + QLatin1Char('|') + taskId;
}

QString newShortId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

bool isSafeReminderUrl(const QString& raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
    {
        return false;
    }
    const QUrl u(trimmed, QUrl::StrictMode);
    return u.isValid() &&
           (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https")) &&
           !u.host().trimmed().isEmpty();
}

QVector<QPair<QString, QString>> listColorPalette()
{
    return {
        {QStringLiteral("Blue"), QStringLiteral("#007aff")},
        {QStringLiteral("Red"), QStringLiteral("#ff3b30")},
        {QStringLiteral("Orange"), QStringLiteral("#ff9500")},
        {QStringLiteral("Yellow"), QStringLiteral("#ffcc00")},
        {QStringLiteral("Green"), QStringLiteral("#34c759")},
        {QStringLiteral("Teal"), QStringLiteral("#30b0c7")},
        {QStringLiteral("Indigo"), QStringLiteral("#5856d6")},
        {QStringLiteral("Purple"), QStringLiteral("#af52de")},
        {QStringLiteral("Pink"), QStringLiteral("#ff2d55")},
        {QStringLiteral("Brown"), QStringLiteral("#a2845e")},
        {QStringLiteral("Slate"), QStringLiteral("#636366")},
    };
}

QStringList listIconIds()
{
    return {
        QStringLiteral("list"),   QStringLiteral("cart"),  QStringLiteral("work"),  QStringLiteral("heart"),
        QStringLiteral("star"),   QStringLiteral("home"),  QStringLiteral("book"),  QStringLiteral("leaf"),
        QStringLiteral("tent"),   QStringLiteral("wrench"), QStringLiteral("bolt"), QStringLiteral("flag"),
    };
}

QStringList groceryCategoryOrder()
{
    return {
        QStringLiteral("Produce"),
        QStringLiteral("Dairy & Eggs"),
        QStringLiteral("Bakery"),
        QStringLiteral("Meat & Seafood"),
        QStringLiteral("Frozen"),
        QStringLiteral("Pantry"),
        QStringLiteral("Beverages"),
        QStringLiteral("Snacks"),
        QStringLiteral("Personal Care & Health"),
        QStringLiteral("Household"),
        QStringLiteral("Other"),
    };
}

QString categorizeGroceryItem(const QString& title)
{
    const QString s = title.trimmed().toLower();
    if (s.isEmpty())
    {
        return QStringLiteral("Other");
    }
    if (containsAnyWord(s, {QStringLiteral("apple"), QStringLiteral("banana"), QStringLiteral("strawberr"),
                            QStringLiteral("blueberr"), QStringLiteral("orange"), QStringLiteral("lemon"),
                            QStringLiteral("lime"), QStringLiteral("avocado"), QStringLiteral("tomato"),
                            QStringLiteral("potato"), QStringLiteral("onion"), QStringLiteral("garlic"),
                            QStringLiteral("carrot"), QStringLiteral("lettuce"), QStringLiteral("spinach"),
                            QStringLiteral("broccoli"), QStringLiteral("cucumber"), QStringLiteral("pepper"),
                            QStringLiteral("mushroom"), QStringLiteral("herb"), QStringLiteral("salad"),
                            QStringLiteral("fruit"), QStringLiteral("vegetable"), QStringLiteral("veggie")}))
    {
        return QStringLiteral("Produce");
    }
    if (containsAnyWord(s, {QStringLiteral("milk"), QStringLiteral("cheese"), QStringLiteral("butter"),
                            QStringLiteral("yogurt"), QStringLiteral("yoghurt"), QStringLiteral("cream"),
                            QStringLiteral("egg"), QStringLiteral("cheddar"), QStringLiteral("feta")}))
    {
        return QStringLiteral("Dairy & Eggs");
    }
    if (containsAnyWord(s, {QStringLiteral("bread"), QStringLiteral("bagel"), QStringLiteral("croissant"),
                            QStringLiteral("bun"), QStringLiteral("roll"), QStringLiteral("muffin"),
                            QStringLiteral("tortilla"), QStringLiteral("wrap"), QStringLiteral("pastry"),
                            QStringLiteral("cake")}))
    {
        return QStringLiteral("Bakery");
    }
    if (containsAnyWord(s, {QStringLiteral("chicken"), QStringLiteral("beef"), QStringLiteral("pork"),
                            QStringLiteral("lamb"), QStringLiteral("bacon"), QStringLiteral("sausage"),
                            QStringLiteral("mince"), QStringLiteral("steak"), QStringLiteral("salmon"),
                            QStringLiteral("fish"), QStringLiteral("prawn"), QStringLiteral("shrimp"),
                            QStringLiteral("tuna"), QStringLiteral("ham")}))
    {
        return QStringLiteral("Meat & Seafood");
    }
    if (containsAnyWord(s, {QStringLiteral("ice cream"), QStringLiteral("frozen"), QStringLiteral("pizza"),
                            QStringLiteral("gelato"), QStringLiteral("sorbet")}))
    {
        return QStringLiteral("Frozen");
    }
    if (containsAnyWord(s, {QStringLiteral("pasta"), QStringLiteral("rice"), QStringLiteral("flour"),
                            QStringLiteral("sugar"), QStringLiteral("salt"), QStringLiteral("oil"),
                            QStringLiteral("olive"), QStringLiteral("sauce"), QStringLiteral("soup"),
                            QStringLiteral("cereal"), QStringLiteral("oat"), QStringLiteral("bean"),
                            QStringLiteral("honey"), QStringLiteral("jam"), QStringLiteral("peanut butter"),
                            QStringLiteral("spice"), QStringLiteral("noodle"), QStringLiteral("tin")}))
    {
        return QStringLiteral("Pantry");
    }
    if (containsAnyWord(s, {QStringLiteral("coffee"), QStringLiteral("tea"), QStringLiteral("juice"),
                            QStringLiteral("soda"), QStringLiteral("cola"), QStringLiteral("water"),
                            QStringLiteral("beer"), QStringLiteral("wine"), QStringLiteral("sparkling"),
                            QStringLiteral("drink")}))
    {
        return QStringLiteral("Beverages");
    }
    if (containsAnyWord(s, {QStringLiteral("chip"), QStringLiteral("crisp"), QStringLiteral("cracker"),
                            QStringLiteral("chocolate"), QStringLiteral("candy"), QStringLiteral("cookie"),
                            QStringLiteral("biscuit"), QStringLiteral("nut"), QStringLiteral("popcorn"),
                            QStringLiteral("snack")}))
    {
        return QStringLiteral("Snacks");
    }
    if (containsAnyWord(s, {QStringLiteral("shampoo"), QStringLiteral("conditioner"), QStringLiteral("toothpaste"),
                            QStringLiteral("toothbrush"), QStringLiteral("soap"), QStringLiteral("deodorant"),
                            QStringLiteral("vitamin"), QStringLiteral("medicine"), QStringLiteral("bandaid"),
                            QStringLiteral("floss"), QStringLiteral("lotion"), QStringLiteral("sunscreen"),
                            QStringLiteral("panadol"), QStringLiteral("ibuprofen")}))
    {
        return QStringLiteral("Personal Care & Health");
    }
    if (containsAnyWord(s, {QStringLiteral("toilet paper"), QStringLiteral("paper towel"), QStringLiteral("tissue"),
                            QStringLiteral("detergent"), QStringLiteral("dish"), QStringLiteral("sponge"),
                            QStringLiteral("bin bag"), QStringLiteral("trash bag"), QStringLiteral("foil"),
                            QStringLiteral("cleaner"), QStringLiteral("laundry"), QStringLiteral("battery")}))
    {
        return QStringLiteral("Household");
    }
    return QStringLiteral("Other");
}

bool matchesCustomSmartList(const RemindersApiUtil::Task& task, const TaskMeta& meta,
                            const CustomSmartList& rule, const QDate& today)
{
    if (task.completed)
    {
        return false;
    }
    if (rule.flaggedOnly && !meta.flagged)
    {
        return false;
    }
    if (static_cast<int>(meta.priority) < rule.minPriority)
    {
        return false;
    }
    if (!rule.tagFilter.trimmed().isEmpty())
    {
        QString wanted = rule.tagFilter.trimmed().toLower();
        if (wanted.startsWith(QLatin1Char('#')))
        {
            wanted = wanted.mid(1);
        }
        if (!task.inlineTags.contains(wanted))
        {
            return false;
        }
    }
    if (rule.dueFilter > 0)
    {
        if (task.dueDate.isEmpty())
        {
            return false;
        }
        const QDate due = QDate::fromString(task.dueDate.left(10), QStringLiteral("yyyy-MM-dd"));
        if (!due.isValid())
        {
            return false;
        }
        if (rule.dueFilter == 1 && due > today)
        {
            return false;
        }
        if (rule.dueFilter == 2 && due > today.addDays(7))
        {
            return false;
        }
    }
    return true;
}

QDate nextRepeatDate(const QDate& baseDate, ReminderRepeat repeat)
{
    if (!baseDate.isValid())
    {
        return {};
    }
    switch (repeat)
    {
    case ReminderRepeat::Daily:
        return baseDate.addDays(1);
    case ReminderRepeat::Weekly:
        return baseDate.addDays(7);
    case ReminderRepeat::Monthly:
        return baseDate.addMonths(1);
    case ReminderRepeat::Yearly:
        return baseDate.addYears(1);
    case ReminderRepeat::Never:
    default:
        return {};
    }
}

QStringList allKnownTags(const QList<RemindersApiUtil::Task>& tasks)
{
    QSet<QString> seen;
    for (const auto& t : tasks)
    {
        for (const QString& tag : t.inlineTags)
        {
            seen.insert(tag);
        }
    }
    QStringList out = seen.values();
    std::sort(out.begin(), out.end());
    return out;
}

QHash<QString, int> countSubtasksByParent(const QList<RemindersApiUtil::Task>& tasks)
{
    QHash<QString, int> counts;
    for (const auto& t : tasks)
    {
        if (!t.parentId.isEmpty())
        {
            counts[taskKey(t.listId, t.parentId)] += 1;
        }
    }
    return counts;
}

QList<RemindersApiUtil::Task> orderTasksWithSubtasks(const QList<RemindersApiUtil::Task>& tasks,
                                                     const QSet<QString>& collapsedParentKeys)
{
    QSet<QString> present;
    present.reserve(tasks.size());
    for (const auto& t : tasks)
    {
        present.insert(taskKey(t.listId, t.id));
    }

    QHash<QString, QList<RemindersApiUtil::Task>> childrenByParent;
    for (const auto& t : tasks)
    {
        if (!t.parentId.isEmpty())
        {
            const QString pk = taskKey(t.listId, t.parentId);
            if (present.contains(pk))
            {
                childrenByParent[pk].append(t);
            }
        }
    }

    QList<RemindersApiUtil::Task> ordered;
    ordered.reserve(tasks.size());
    for (const auto& t : tasks)
    {
        const bool isAttachedChild = !t.parentId.isEmpty() && present.contains(taskKey(t.listId, t.parentId));
        if (isAttachedChild)
        {
            continue;
        }
        ordered.append(t);
        const QString pk = taskKey(t.listId, t.id);
        if (!collapsedParentKeys.contains(pk) && childrenByParent.contains(pk))
        {
            ordered.append(childrenByParent.value(pk));
        }
    }
    return ordered;
}

QVector<TaskBucket> buildCustomListBuckets(const QList<RemindersApiUtil::Task>& tasks,
                                           const ListMeta& listMeta,
                                           const QHash<QString, TaskMeta>& taskMetas,
                                           const QSet<QString>& collapsedParentKeys,
                                           bool forColumns)
{
    QHash<QString, RemindersApiUtil::Task> byKey;
    byKey.reserve(tasks.size());
    for (const auto& t : tasks)
    {
        byKey.insert(taskKey(t.listId, t.id), t);
    }

    auto effectiveTask = [&byKey](const RemindersApiUtil::Task& t) -> const RemindersApiUtil::Task& {
        if (!t.parentId.isEmpty())
        {
            const QString pk = taskKey(t.listId, t.parentId);
            auto it = byKey.constFind(pk);
            if (it != byKey.constEnd())
            {
                return it.value();
            }
        }
        return t;
    };

    if (listMeta.listType == ReminderListType::Groceries)
    {
        if (tasks.isEmpty())
        {
            return {};
        }
        QHash<QString, QList<RemindersApiUtil::Task>> byCat;
        for (const auto& t : tasks)
        {
            const QString cat = categorizeGroceryItem(effectiveTask(t).title);
            byCat[cat].append(t);
        }
        QVector<TaskBucket> buckets;
        for (const QString& cat : groceryCategoryOrder())
        {
            if (!byCat.contains(cat) || byCat.value(cat).isEmpty())
            {
                continue;
            }
            TaskBucket b;
            b.id = cat;
            b.title = cat;
            b.collapsed = listMeta.collapsedCategories.contains(cat);
            b.isGroceryCategory = true;
            b.tasks = orderTasksWithSubtasks(byCat.value(cat), collapsedParentKeys);
            buckets.append(b);
        }
        return buckets;
    }

    if (!listMeta.sections.isEmpty())
    {
        QSet<QString> validSectionIds;
        for (const auto& sec : listMeta.sections)
        {
            validSectionIds.insert(sec.id);
        }
        QList<RemindersApiUtil::Task> unsectioned;
        QHash<QString, QList<RemindersApiUtil::Task>> bySec;
        for (const auto& t : tasks)
        {
            const auto& eff = effectiveTask(t);
            const QString secId = taskMetas.value(taskKey(eff.listId, eff.id)).sectionId;
            if (!secId.isEmpty() && validSectionIds.contains(secId))
            {
                bySec[secId].append(t);
            }
            else
            {
                unsectioned.append(t);
            }
        }

        QVector<TaskBucket> buckets;
        if (!unsectioned.isEmpty())
        {
            TaskBucket other;
            other.id = QString();
            other.title = QStringLiteral("Others");
            other.collapsed = false;
            other.isManualSection = false;
            other.tasks = orderTasksWithSubtasks(unsectioned, collapsedParentKeys);
            buckets.append(other);
        }
        for (const auto& sec : listMeta.sections)
        {
            TaskBucket b;
            b.id = sec.id;
            b.title = sec.name;
            b.collapsed = sec.collapsed;
            b.isManualSection = true;
            b.tasks = orderTasksWithSubtasks(bySec.value(sec.id), collapsedParentKeys);
            buckets.append(b);
        }
        return buckets;
    }

    TaskBucket single;
    single.id = QString();
    single.title = forColumns ? QStringLiteral("Others") : QString();
    single.collapsed = false;
    single.isManualSection = false;
    single.tasks = orderTasksWithSubtasks(tasks, collapsedParentKeys);
    return {single};
}

ListTemplate makeListTemplate(const QString& templateName, const QString& listId,
                              const ListMeta& listMeta,
                              const QList<RemindersApiUtil::Task>& allTasks,
                              const QHash<QString, TaskMeta>& taskMetas)
{
    ListTemplate tpl;
    tpl.id = newShortId();
    tpl.name = templateName.trimmed();
    tpl.colorHex = validColorOr(listMeta.colorHex, QStringLiteral("#007aff"));
    tpl.iconId = listMeta.iconId.isEmpty() ? QStringLiteral("list") : listMeta.iconId;
    tpl.listType = listMeta.listType;

    QHash<QString, QString> secNames;
    for (const auto& sec : listMeta.sections)
    {
        secNames.insert(sec.id, sec.name);
    }
    for (const auto& t : allTasks)
    {
        if (t.listId != listId || t.completed)
        {
            continue;
        }
        const TaskMeta tm = taskMetas.value(taskKey(t.listId, t.id));
        ListTemplateItem item;
        item.title = t.title;
        item.notes = t.notes;
        item.sectionName = secNames.value(tm.sectionId);
        item.priority = tm.priority;
        item.flagged = tm.flagged;
        tpl.items.append(item);
    }
    return tpl;
}

RemindersStoreData loadStore(const QString& path)
{
    RemindersStoreData data;
    const QString target = path.isEmpty() ? defaultStorePath() : path;
    QFile file(target);
    if (!file.open(QIODevice::ReadOnly))
    {
        return data;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return data;
    }
    const QJsonObject root = doc.object();

    const QJsonObject listsObj = root.value(QStringLiteral("lists")).toObject();
    for (auto it = listsObj.begin(); it != listsObj.end(); ++it)
    {
        const QJsonObject o = it.value().toObject();
        ListMeta lm;
        lm.colorHex = validColorOr(o.value(QStringLiteral("colorHex")).toString(), QStringLiteral("#007aff"));
        lm.iconId = o.value(QStringLiteral("iconId")).toString(QStringLiteral("list"));
        lm.pinned = o.value(QStringLiteral("pinned")).toBool(false);
        lm.groupId = o.value(QStringLiteral("groupId")).toString();
        lm.listType = static_cast<ReminderListType>(qBound(0, o.value(QStringLiteral("listType")).toInt(0), 1));
        lm.layout = static_cast<ReminderViewLayout>(qBound(0, o.value(QStringLiteral("layout")).toInt(0), 1));
        lm.sortMode = static_cast<ReminderSortMode>(qBound(0, o.value(QStringLiteral("sortMode")).toInt(0), 3));
        lm.showCompleted = o.value(QStringLiteral("showCompleted")).toBool(false);
        for (const QJsonValue& sv : o.value(QStringLiteral("sections")).toArray())
        {
            const QJsonObject so = sv.toObject();
            const QString id = so.value(QStringLiteral("id")).toString();
            const QString name = so.value(QStringLiteral("name")).toString().trimmed();
            if (!id.isEmpty() && !name.isEmpty())
            {
                lm.sections.append({id, name, so.value(QStringLiteral("collapsed")).toBool(false)});
            }
        }
        for (const QJsonValue& cv : o.value(QStringLiteral("collapsedCategories")).toArray())
        {
            const QString cat = cv.toString().trimmed();
            if (!cat.isEmpty())
            {
                lm.collapsedCategories.append(cat);
            }
        }
        data.lists.insert(it.key(), lm);
    }

    for (const QJsonValue& gv : root.value(QStringLiteral("groups")).toArray())
    {
        const QJsonObject go = gv.toObject();
        const QString id = go.value(QStringLiteral("id")).toString();
        const QString name = go.value(QStringLiteral("name")).toString().trimmed();
        if (!id.isEmpty() && !name.isEmpty())
        {
            data.groups.append({id, name, go.value(QStringLiteral("collapsed")).toBool(false)});
        }
    }

    for (const QJsonValue& sv : root.value(QStringLiteral("smartLists")).toArray())
    {
        const QJsonObject so = sv.toObject();
        CustomSmartList sl;
        sl.id = so.value(QStringLiteral("id")).toString();
        sl.name = so.value(QStringLiteral("name")).toString().trimmed();
        sl.colorHex = validColorOr(so.value(QStringLiteral("colorHex")).toString(), QStringLiteral("#5856d6"));
        sl.iconId = so.value(QStringLiteral("iconId")).toString(QStringLiteral("bolt"));
        sl.tagFilter = so.value(QStringLiteral("tagFilter")).toString().trimmed();
        sl.flaggedOnly = so.value(QStringLiteral("flaggedOnly")).toBool(false);
        sl.minPriority = qBound(0, so.value(QStringLiteral("minPriority")).toInt(0), 3);
        sl.dueFilter = qBound(0, so.value(QStringLiteral("dueFilter")).toInt(0), 3);
        if (!sl.id.isEmpty() && !sl.name.isEmpty())
        {
            data.smartLists.append(sl);
        }
    }

    for (const QJsonValue& tv : root.value(QStringLiteral("templates")).toArray())
    {
        const QJsonObject to = tv.toObject();
        ListTemplate tpl;
        tpl.id = to.value(QStringLiteral("id")).toString();
        tpl.name = to.value(QStringLiteral("name")).toString().trimmed();
        tpl.colorHex = validColorOr(to.value(QStringLiteral("colorHex")).toString(), QStringLiteral("#007aff"));
        tpl.iconId = to.value(QStringLiteral("iconId")).toString(QStringLiteral("list"));
        tpl.listType = static_cast<ReminderListType>(qBound(0, to.value(QStringLiteral("listType")).toInt(0), 1));
        for (const QJsonValue& iv : to.value(QStringLiteral("items")).toArray())
        {
            const QJsonObject io = iv.toObject();
            ListTemplateItem item;
            item.title = io.value(QStringLiteral("title")).toString().trimmed();
            item.notes = io.value(QStringLiteral("notes")).toString();
            item.sectionName = io.value(QStringLiteral("sectionName")).toString();
            item.priority = static_cast<ReminderPriority>(qBound(0, io.value(QStringLiteral("priority")).toInt(0), 3));
            item.flagged = io.value(QStringLiteral("flagged")).toBool(false);
            if (!item.title.isEmpty())
            {
                tpl.items.append(item);
            }
        }
        if (!tpl.id.isEmpty() && !tpl.name.isEmpty())
        {
            data.templates.append(tpl);
        }
    }

    const QJsonObject tasksObj = root.value(QStringLiteral("tasks")).toObject();
    for (auto it = tasksObj.begin(); it != tasksObj.end(); ++it)
    {
        const QJsonObject o = it.value().toObject();
        TaskMeta tm;
        tm.flagged = o.value(QStringLiteral("flagged")).toBool(false);
        tm.priority = static_cast<ReminderPriority>(qBound(0, o.value(QStringLiteral("priority")).toInt(0), 3));
        tm.dueTime = o.value(QStringLiteral("dueTime")).toString().trimmed();
        tm.repeat = static_cast<ReminderRepeat>(qBound(0, o.value(QStringLiteral("repeat")).toInt(0), 4));
        tm.earlyReminderMinutes = qBound(-1, o.value(QStringLiteral("earlyReminderMinutes")).toInt(-1), 40320);
        tm.url = o.value(QStringLiteral("url")).toString().trimmed();
        tm.sectionId = o.value(QStringLiteral("sectionId")).toString();
        data.tasks.insert(it.key(), tm);
    }

    data.showTodayTile = root.value(QStringLiteral("showTodayTile")).toBool(true);
    data.showScheduledTile = root.value(QStringLiteral("showScheduledTile")).toBool(true);
    data.showAllTile = root.value(QStringLiteral("showAllTile")).toBool(true);
    data.showFlaggedTile = root.value(QStringLiteral("showFlaggedTile")).toBool(true);
    data.showCompletedTile = root.value(QStringLiteral("showCompletedTile")).toBool(true);

    data.windowWidth = qBound(760, root.value(QStringLiteral("windowWidth")).toInt(1040), 4096);
    data.windowHeight = qBound(500, root.value(QStringLiteral("windowHeight")).toInt(680), 2560);
    data.sidebarWidth = qBound(220, root.value(QStringLiteral("sidebarWidth")).toInt(260), 380);
    data.showSidebar = root.value(QStringLiteral("showSidebar")).toBool(true);
    data.defaultListId = root.value(QStringLiteral("defaultListId")).toString();
    data.defaultTodayAlertHour = qBound(0, root.value(QStringLiteral("defaultTodayAlertHour")).toInt(9), 23);
    data.refreshIntervalMinutes = clampRefresh(root.value(QStringLiteral("refreshIntervalMinutes")).toInt(15));
    return data;
}

bool saveStore(const RemindersStoreData& data, const QString& path)
{
    QJsonObject root;

    QJsonObject listsObj;
    for (auto it = data.lists.begin(); it != data.lists.end(); ++it)
    {
        const ListMeta& lm = it.value();
        QJsonObject o;
        o.insert(QStringLiteral("colorHex"), lm.colorHex);
        o.insert(QStringLiteral("iconId"), lm.iconId);
        o.insert(QStringLiteral("pinned"), lm.pinned);
        o.insert(QStringLiteral("groupId"), lm.groupId);
        o.insert(QStringLiteral("listType"), static_cast<int>(lm.listType));
        o.insert(QStringLiteral("layout"), static_cast<int>(lm.layout));
        o.insert(QStringLiteral("sortMode"), static_cast<int>(lm.sortMode));
        o.insert(QStringLiteral("showCompleted"), lm.showCompleted);
        QJsonArray secs;
        for (const auto& s : lm.sections)
        {
            secs.append(QJsonObject{
                {QStringLiteral("id"), s.id},
                {QStringLiteral("name"), s.name},
                {QStringLiteral("collapsed"), s.collapsed},
            });
        }
        o.insert(QStringLiteral("sections"), secs);
        QJsonArray collapsedCats;
        for (const QString& cat : lm.collapsedCategories)
        {
            if (!cat.trimmed().isEmpty())
            {
                collapsedCats.append(cat.trimmed());
            }
        }
        o.insert(QStringLiteral("collapsedCategories"), collapsedCats);
        listsObj.insert(it.key(), o);
    }
    root.insert(QStringLiteral("lists"), listsObj);

    QJsonArray groupsArr;
    for (const auto& g : data.groups)
    {
        groupsArr.append(QJsonObject{
            {QStringLiteral("id"), g.id},
            {QStringLiteral("name"), g.name},
            {QStringLiteral("collapsed"), g.collapsed},
        });
    }
    root.insert(QStringLiteral("groups"), groupsArr);

    QJsonArray smartArr;
    for (const auto& sl : data.smartLists)
    {
        smartArr.append(QJsonObject{
            {QStringLiteral("id"), sl.id},
            {QStringLiteral("name"), sl.name},
            {QStringLiteral("colorHex"), sl.colorHex},
            {QStringLiteral("iconId"), sl.iconId},
            {QStringLiteral("tagFilter"), sl.tagFilter},
            {QStringLiteral("flaggedOnly"), sl.flaggedOnly},
            {QStringLiteral("minPriority"), sl.minPriority},
            {QStringLiteral("dueFilter"), sl.dueFilter},
        });
    }
    root.insert(QStringLiteral("smartLists"), smartArr);

    QJsonArray tplArr;
    for (const auto& tpl : data.templates)
    {
        QJsonArray items;
        for (const auto& item : tpl.items)
        {
            items.append(QJsonObject{
                {QStringLiteral("title"), item.title},
                {QStringLiteral("notes"), item.notes},
                {QStringLiteral("sectionName"), item.sectionName},
                {QStringLiteral("priority"), static_cast<int>(item.priority)},
                {QStringLiteral("flagged"), item.flagged},
            });
        }
        tplArr.append(QJsonObject{
            {QStringLiteral("id"), tpl.id},
            {QStringLiteral("name"), tpl.name},
            {QStringLiteral("colorHex"), tpl.colorHex},
            {QStringLiteral("iconId"), tpl.iconId},
            {QStringLiteral("listType"), static_cast<int>(tpl.listType)},
            {QStringLiteral("items"), items},
        });
    }
    root.insert(QStringLiteral("templates"), tplArr);

    QJsonObject tasksObj;
    for (auto it = data.tasks.begin(); it != data.tasks.end(); ++it)
    {
        const TaskMeta& tm = it.value();
        if (!tm.flagged && tm.priority == ReminderPriority::None && tm.dueTime.isEmpty() &&
            tm.repeat == ReminderRepeat::Never && tm.earlyReminderMinutes < 0 && tm.url.isEmpty() &&
            tm.sectionId.isEmpty())
        {
            continue;
        }
        tasksObj.insert(it.key(), QJsonObject{
                                      {QStringLiteral("flagged"), tm.flagged},
                                      {QStringLiteral("priority"), static_cast<int>(tm.priority)},
                                      {QStringLiteral("dueTime"), tm.dueTime},
                                      {QStringLiteral("repeat"), static_cast<int>(tm.repeat)},
                                      {QStringLiteral("earlyReminderMinutes"), tm.earlyReminderMinutes},
                                      {QStringLiteral("url"), tm.url},
                                      {QStringLiteral("sectionId"), tm.sectionId},
                                  });
    }
    root.insert(QStringLiteral("tasks"), tasksObj);

    root.insert(QStringLiteral("showTodayTile"), data.showTodayTile);
    root.insert(QStringLiteral("showScheduledTile"), data.showScheduledTile);
    root.insert(QStringLiteral("showAllTile"), data.showAllTile);
    root.insert(QStringLiteral("showFlaggedTile"), data.showFlaggedTile);
    root.insert(QStringLiteral("showCompletedTile"), data.showCompletedTile);

    root.insert(QStringLiteral("windowWidth"), qBound(760, data.windowWidth, 4096));
    root.insert(QStringLiteral("windowHeight"), qBound(500, data.windowHeight, 2560));
    root.insert(QStringLiteral("sidebarWidth"), qBound(220, data.sidebarWidth, 380));
    root.insert(QStringLiteral("showSidebar"), data.showSidebar);
    root.insert(QStringLiteral("defaultListId"), data.defaultListId);
    root.insert(QStringLiteral("defaultTodayAlertHour"), qBound(0, data.defaultTodayAlertHour, 23));
    root.insert(QStringLiteral("refreshIntervalMinutes"), clampRefresh(data.refreshIntervalMinutes));

    const QString target = path.isEmpty() ? defaultStorePath() : path;
    return writePrivateAtomicFile(target, QJsonDocument(root).toJson(QJsonDocument::Indented));
}

} // namespace RemindersStoreUtil

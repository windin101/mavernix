// Local metadata sidecar for mavernix-reminders (colors, icons, sections, groups,
// shopping categories, custom smart lists, templates, priorities, flags, alerts).

#pragma once

#include <QDate>
#include <QHash>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include "reminders-api.hpp"

enum class ReminderPriority
{
    None = 0,
    Low = 1,
    Medium = 2,
    High = 3
};

enum class ReminderListType
{
    Standard = 0,
    Groceries = 1
};

enum class ReminderViewLayout
{
    List = 0,
    Columns = 1
};

enum class ReminderSortMode
{
    Manual = 0,
    DueDate = 1,
    Priority = 2,
    Title = 3
};

enum class ReminderRepeat
{
    Never = 0,
    Daily = 1,
    Weekly = 2,
    Monthly = 3,
    Yearly = 4
};

struct ReminderSection
{
    QString id;
    QString name;
    bool collapsed = false;
};

struct ListMeta
{
    QString colorHex = QStringLiteral("#007aff");
    QString iconId = QStringLiteral("list");
    bool pinned = false;
    QString groupId;
    ReminderListType listType = ReminderListType::Standard;
    ReminderViewLayout layout = ReminderViewLayout::List;
    ReminderSortMode sortMode = ReminderSortMode::Manual;
    bool showCompleted = false;
    QVector<ReminderSection> sections;
    QStringList collapsedCategories;
};

struct TaskBucket
{
    QString id;        // manual sectionId, grocery category name, listId (grouped views), or "" ("Others")
    QString title;     // header text (empty for unsectioned flat list)
    QString accentHex; // optional header accent color (e.g. list color in All view)
    bool collapsed = false;
    bool isManualSection = false;
    bool isGroceryCategory = false;
    QList<RemindersApiUtil::Task> tasks; // top-level + subtasks ordered directly under their parent
};

struct ListGroup
{
    QString id;
    QString name;
    bool collapsed = false;
};

struct CustomSmartList
{
    QString id;
    QString name;
    QString colorHex = QStringLiteral("#5856d6");
    QString iconId = QStringLiteral("bolt");
    QString tagFilter;
    bool flaggedOnly = false;
    int minPriority = 0; // 0..3
    int dueFilter = 0;   // 0=Any, 1=Today/Overdue, 2=Next 7 Days, 3=Scheduled
};

struct ListTemplateItem
{
    QString title;
    QString notes;
    QString sectionName;
    ReminderPriority priority = ReminderPriority::None;
    bool flagged = false;
};

struct ListTemplate
{
    QString id;
    QString name;
    QString colorHex = QStringLiteral("#007aff");
    QString iconId = QStringLiteral("list");
    ReminderListType listType = ReminderListType::Standard;
    QVector<ListTemplateItem> items;
};

struct TaskMeta
{
    bool flagged = false;
    ReminderPriority priority = ReminderPriority::None;
    QString dueTime; // "HH:mm" or empty
    ReminderRepeat repeat = ReminderRepeat::Never;
    int earlyReminderMinutes = -1; // -1=None, 0, 5, 15, 30, 60, 1440
    QString url;
    QString sectionId;
};

struct RemindersStoreData
{
    QHash<QString, ListMeta> lists;
    QVector<ListGroup> groups;
    QVector<CustomSmartList> smartLists;
    QVector<ListTemplate> templates;
    QHash<QString, TaskMeta> tasks;

    // Smart-list tile visibility
    bool showTodayTile = true;
    bool showScheduledTile = true;
    bool showAllTile = true;
    bool showFlaggedTile = true;
    bool showCompletedTile = true;

    // UI & preferences
    int windowWidth = 1040;
    int windowHeight = 680;
    int sidebarWidth = 260;
    bool showSidebar = true;
    QString defaultListId;
    int defaultTodayAlertHour = 9;
    int refreshIntervalMinutes = 15;
};

namespace RemindersStoreUtil
{

QString defaultStorePath();
RemindersStoreData loadStore(const QString& path = QString());
bool saveStore(const RemindersStoreData& data, const QString& path = QString());
QString taskKey(const QString& listId, const QString& taskId);
QString newShortId();
bool isSafeReminderUrl(const QString& raw);

QString categorizeGroceryItem(const QString& title);
QStringList groceryCategoryOrder();
bool matchesCustomSmartList(const RemindersApiUtil::Task& task, const TaskMeta& meta,
                            const CustomSmartList& rule, const QDate& today);
QDate nextRepeatDate(const QDate& baseDate, ReminderRepeat repeat);
QStringList allKnownTags(const QList<RemindersApiUtil::Task>& tasks);

QHash<QString, int> countSubtasksByParent(const QList<RemindersApiUtil::Task>& tasks);
QList<RemindersApiUtil::Task> orderTasksWithSubtasks(const QList<RemindersApiUtil::Task>& tasks,
                                                     const QSet<QString>& collapsedParentKeys = {});
QVector<TaskBucket> buildCustomListBuckets(const QList<RemindersApiUtil::Task>& tasks,
                                           const ListMeta& listMeta,
                                           const QHash<QString, TaskMeta>& taskMetas,
                                           const QSet<QString>& collapsedParentKeys = {},
                                           bool forColumns = false);
ListTemplate makeListTemplate(const QString& templateName, const QString& listId,
                              const ListMeta& listMeta,
                              const QList<RemindersApiUtil::Task>& allTasks,
                              const QHash<QString, TaskMeta>& taskMetas);

QVector<QPair<QString, QString>> listColorPalette();
QStringList listIconIds();

} // namespace RemindersStoreUtil

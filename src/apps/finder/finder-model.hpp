#pragma once

#include <QAbstractTableModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QIcon>
#include <QString>
#include <QTimer>
#include <QVector>
#include <atomic>
#include <memory>

class QWidget;

struct MountLocation
{
    QString name;
    QString path;
    QString fsType;
    QString device;
    bool isNetwork = false;
    bool isRemovable = false;

    bool operator==(const MountLocation& other) const
    {
        return name == other.name &&
               path == other.path &&
               fsType == other.fsType &&
               device == other.device &&
               isNetwork == other.isNetwork &&
               isRemovable == other.isRemovable;
    }
};

struct FinderEntry
{
    QString name;
    QString displayName;
    QString fullPath;
    bool isDir = false;
    bool isSymlink = false;
    bool isHidden = false;
    bool isExecutable = false;
    qint64 size = 0;
    QDateTime modified;
    QString kind;
    QString iconName;
    QStringList tags;
};

QString sanitizeDisplayName(const QString& raw);
QString formatDisplayFileName(const QString& rawName, bool isDir, bool showExtensions);
bool isExtensionChange(const QString& oldName,
                       const QString& newName,
                       QString* oldExtOut = nullptr,
                       QString* newExtOut = nullptr);
QVector<MountLocation> parseProcMounts(const QString& procMountsText, const QString& homeDir);
bool isUntrustedDesktopFile(const QString& filePath);
QString formatByteSize(qint64 bytes);
QString formatFinderDate(const QDateTime& dt, bool relative, const QDateTime& now = QDateTime::currentDateTime());
QString folderIconNameForPath(const QString& fullPath, const QString& homeDir);
QString entryKindLabel(const QString& path, bool isDir, bool isSymlink);
void openEntrySafely(const FinderEntry& entry, QWidget* parent);

class FinderDirModel : public QAbstractTableModel
{
    Q_OBJECT

  public:
    enum Column
    {
        ColName = 0,
        ColModified = 1,
        ColSize = 2,
        ColKind = 3,
        ColCount = 4,
    };

    enum Roles
    {
        RolePath = Qt::UserRole + 1,
        RoleIsDir = Qt::UserRole + 2,
        RoleIsSymlink = Qt::UserRole + 3,
        RoleSize = Qt::UserRole + 4,
        RoleKind = Qt::UserRole + 5,
        RoleRawName = Qt::UserRole + 6,
        RoleModified = Qt::UserRole + 7,
        RoleIconName = Qt::UserRole + 8,
        RoleTags = Qt::UserRole + 9,
    };

    explicit FinderDirModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    Qt::DropActions supportedDragActions() const override;
    Qt::DropActions supportedDropActions() const override;
    bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const override;
    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;

    void loadDirectory(const QString& path, bool showHidden);
    void loadTaggedEntries(const QString& tagName, const QStringList& paths);
    void loadRecents();
    void loadApplications(bool utilitiesOnly = false);
    bool isVirtualMode() const { return !m_virtualMode.isEmpty(); }
    QString virtualMode() const { return m_virtualMode; }
    void reloadTags();
    void refresh();
    void setSort(int column, Qt::SortOrder order, bool foldersFirst);
    void setFilterText(const QString& filter);
    void setThumbnailsEnabled(bool enabled);
    void setShowExtensions(bool show);
    void setUseRelativeDates(bool enabled);
    bool useRelativeDates() const { return m_useRelativeDates; }
    void setWarnExtensionChange(bool warn);
    void startRecursiveSearch(const QString& rootPath, const QString& query, bool showHidden);
    void stopRecursiveSearch();
    bool isRecursiveSearchActive() const { return m_recursiveSearchActive; }
    QString activeTag() const { return m_activeTag; }
    void clear();

    QString currentPath() const { return m_currentPath; }
    bool showHidden() const { return m_showHidden; }
    int sortColumn() const { return m_sortColumn; }
    Qt::SortOrder sortOrder() const { return m_sortOrder; }
    bool foldersFirst() const { return m_foldersFirst; }
    qint64 freeBytes() const { return m_freeBytes; }
    int totalItemCount() const { return static_cast<int>(m_entries.size()); }
    FinderEntry entryAt(int row) const;
    int rowForPath(const QString& path) const;
    bool isLoading() const { return m_loading; }
    void notifyIconsChanged();
    static void clearIconCache();
    static void setFolderTint(const QColor& tint, double strength);

  signals:
    void loadFinished(int itemCount, qint64 freeBytes, const QString& errorMessage);
    void filesDropped(const QStringList& sourcePaths, const QString& targetDir, bool isMove);
    void recursiveSearchFinished(int matchCount, bool truncated);
    void renameFailed(const QString& errorMessage);
    void entryRenamed(const QString& oldPath, const QString& newPath);

  private:
    void rebuildView();
    void updateWatcher(const QString& path);
    static QIcon iconForEntry(const FinderEntry& entry);

    QString m_currentPath;
    QString m_activeTag;
    QString m_virtualMode;
    bool m_showHidden = false;
    bool m_thumbnailsEnabled = false;
    bool m_showExtensions = true;
    bool m_useRelativeDates = true;
    bool m_warnExtensionChange = false;
    bool m_recursiveSearchActive = false;
    std::shared_ptr<std::atomic_bool> m_searchCancel;
    int m_sortColumn = ColName;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
    bool m_foldersFirst = true;
    QString m_filterText;
    qint64 m_freeBytes = -1;
    bool m_loading = false;
    quint64 m_generation = 0;

    QVector<FinderEntry> m_allEntries;
    QVector<FinderEntry> m_entries;

    QFileSystemWatcher m_watcher;
    QTimer m_watchDebounce;
};

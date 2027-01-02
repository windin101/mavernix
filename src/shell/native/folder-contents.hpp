// A folder's contents, kept current. Each entry is { name, path, icon,
// genericIcon, isFolder, isLauncher, size, itemCount, infoText, tags,
// modifiedMs, createdMs, addedMs }; an executable .desktop file shows its
// program's name and icon. Hidden files are left out.

#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QVariantList>

class FolderContents : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    // "name", "kind" (A to Z), "added", "modified", "created" (newest first),
    // "size" (largest first), or "tags" (primary tag A to Z, untagged last).
    Q_PROPERTY(QString order READ order WRITE setOrder NOTIFY orderChanged)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)

  public:
    explicit FolderContents(QObject* parent = nullptr);

    QString path() const;
    void setPath(const QString& path);
    QString order() const;
    void setOrder(const QString& order);
    QVariantList entries() const;

    Q_INVOKABLE void refresh();

  signals:
    void pathChanged();
    void orderChanged();
    void entriesChanged();

  private:
    void look();
    void ensureTagsWatched();

    QString folderPath;
    QString tagsJsonPath;
    QString wantedOrder = QStringLiteral("name");
    QVariantList found;
    QFileSystemWatcher watcher;
    QFileSystemWatcher tagsWatcher;
};

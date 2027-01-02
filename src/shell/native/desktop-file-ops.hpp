// Desktop file operations not expressible directly in QML: syncing Finder
// tags (finder-tags.json + user.xdg.tags xattr) and URI clipboard Copy/Paste.

#pragma once

#include <QObject>
#include <QStringList>

class DesktopFileOps : public QObject
{
    Q_OBJECT

  public:
    explicit DesktopFileOps(QObject* parent = nullptr);

    Q_INVOKABLE bool toggleTag(const QStringList& paths, const QString& tagName);
    Q_INVOKABLE QStringList tagsForPath(const QString& path) const;
    Q_INVOKABLE void copyPathsToClipboard(const QStringList& paths);
    Q_INVOKABLE QStringList clipboardFilePaths() const;
    Q_INVOKABLE void pasteClipboardTo(const QString& targetDir);

  signals:
    void tagsChanged();

  private:
    QString m_tagsJsonPath;
};

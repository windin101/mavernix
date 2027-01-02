#pragma once

#include <QListView>
#include <QScrollArea>
#include <QTreeView>
#include <QVector>
#include <QWidget>

#include "finder-model.hpp"
#include "finder-theme.hpp"

class QHBoxLayout;
class QLabel;
class QPushButton;

class FinderIconView : public QListView
{
    Q_OBJECT

  public:
    explicit FinderIconView(QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    void setGridIconSize(int px);
    int gridIconSize() const { return m_iconPx; }
    void setGridSpacing(int px);
    int gridSpacing() const { return m_gridSpacingPx; }
    void setTextSize(int px);
    int textSize() const { return m_textPx; }
    void setLabelPosition(bool right);
    bool isLabelRight() const { return m_labelRight; }
    void setShowItemInfo(bool on);
    bool showItemInfo() const { return m_showItemInfo; }
    bool editSelected();

  signals:
    void entryActivated(const FinderEntry& entry);
    void contextMenuForEntries(const QPoint& globalPos, const QVector<FinderEntry>& entries);
    void quickLookRequested();

  protected:
    void keyPressEvent(QKeyEvent* event) override;

  private:
    void updateGridMetrics();

    int m_iconPx = 64;
    int m_gridSpacingPx = 24;
    int m_textPx = 12;
    bool m_labelRight = false;
    bool m_showItemInfo = false;
};

class FinderListView : public QTreeView
{
    Q_OBJECT

  public:
    explicit FinderListView(QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    bool editSelected();

  signals:
    void entryActivated(const FinderEntry& entry);
    void contextMenuForEntries(const QPoint& globalPos, const QVector<FinderEntry>& entries);
    void quickLookRequested();

  protected:
    void keyPressEvent(QKeyEvent* event) override;
};

class FinderColumnView : public QWidget
{
    Q_OBJECT

  public:
    explicit FinderColumnView(QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    void navigateTo(const QString& path, bool showHidden);
    void refreshAll();
    void setFilterText(const QString& filter);
    void setShowHidden(bool showHidden);
    void setShowExtensions(bool showExtensions);
    void setUseRelativeDates(bool enabled);
    void setWarnExtensionChange(bool warn);
    void setSort(int column, Qt::SortOrder order, bool foldersFirst);
    void notifyIconsChanged();
    void selectAll();
    QString currentPath() const { return m_currentPath; }
    QVector<FinderEntry> selectedEntries() const;
    QVector<FinderEntry> currentColumnEntries() const;
    bool editSelected();

  signals:
    void pathChanged(const QString& path, int itemCount, qint64 freeBytes, const QString& errorMessage);
    void entryActivated(const FinderEntry& entry);
    void contextMenuForEntries(const QPoint& globalPos, const QVector<FinderEntry>& entries);
    void filesDropped(const QStringList& sourcePaths, const QString& targetDir, bool isMove);
    void quickLookRequested();
    void renameFailed(const QString& errorMessage);

  private:
    struct ColumnPane
    {
        QWidget* container = nullptr;
        QListView* view = nullptr;
        FinderDirModel* model = nullptr;
        QWidget* handle = nullptr;
        QString path;
        int width = 220;
    };

    void clearColumnsFrom(int startIndex);
    void appendColumn(const QString& path, const QString& selectChildPath = QString());
    void showFilePreview(const FinderEntry& entry);
    void hideFilePreview();
    void scrollToRight();
    bool eventFilter(QObject* obj, QEvent* event) override;

    FinderThemeSpec m_theme;
    QString m_currentPath;
    bool m_showHidden = false;
    bool m_showExtensions = true;
    bool m_useRelativeDates = true;
    bool m_warnExtensionChange = false;
    QString m_filterText;
    int m_sortColumn = FinderDirModel::ColName;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
    bool m_foldersFirst = true;

    QScrollArea* m_scroll = nullptr;
    QWidget* m_strip = nullptr;
    QHBoxLayout* m_stripLayout = nullptr;
    QVector<ColumnPane> m_columns;

    QWidget* m_previewPane = nullptr;
    QLabel* m_previewImage = nullptr;
    QLabel* m_previewName = nullptr;
    QLabel* m_previewKind = nullptr;
    QLabel* m_previewMeta = nullptr;
    QPushButton* m_previewOpenBtn = nullptr;
    FinderEntry m_previewEntry;
    quint64 m_previewGen = 0;
    int m_activeColumnIndex = -1;
};

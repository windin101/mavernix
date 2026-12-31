#pragma once

#include <QColor>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "finder-theme.hpp"

struct FinderTagDef
{
    QString name;
    QColor color;
    bool hasColor = true;
    bool visibleInSidebar = true;
};

const QVector<FinderTagDef>& finderTagPalette();
QColor finderTagColor(const QString& tagName);
QColor finderTagColorForDefs(const QString& tagName,
                             const QVector<FinderTagDef>& defs,
                             bool* hasColorOut = nullptr);
QString finderTagsJsonPath();

QVector<FinderTagDef> loadTagDefinitions(const QString& jsonPath);
bool saveTagDefinitions(const QString& jsonPath, const QVector<FinderTagDef>& defs);
QStringList loadFavoriteTagNames(const QString& jsonPath);
bool saveFavoriteTagNames(const QString& jsonPath, const QStringList& names);
QVector<FinderTagDef> resolveFavoriteTagDefs(const QString& jsonPath);

QMap<QString, QStringList> loadAllTags(const QString& jsonPath);
bool saveAllTags(const QString& jsonPath, const QMap<QString, QStringList>& map);
QStringList tagsForPath(const QString& path, const QMap<QString, QStringList>& index);
bool toggleTagForPaths(const QString& jsonPath,
                       const QStringList& paths,
                       const QString& tagName,
                       bool* nowAddedOut = nullptr);
bool setTagsForPath(const QString& jsonPath, const QString& path, const QStringList& tags);
QStringList pathsForTag(const QString& jsonPath, const QString& tagName);
QStringList allTaggedPaths(const QString& jsonPath);
void updateTagPathOnRename(const QString& jsonPath, const QString& oldPath, const QString& newPath);

class FinderTagRowWidget : public QWidget
{
    Q_OBJECT

  public:
    FinderTagRowWidget(const QStringList& activeTags,
                       const FinderThemeSpec& spec,
                       const QVector<FinderTagDef>& displayTags = {},
                       QWidget* parent = nullptr);

    QSize sizeHint() const override;

  signals:
    void tagClicked(const QString& tagName);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

  private:
    int hitTestDot(const QPoint& pos) const;
    QRectF dotRect(int index) const;

    QStringList m_activeTags;
    FinderThemeSpec m_theme;
    QVector<FinderTagDef> m_displayTags;
    int m_hoverIndex = -1;
};

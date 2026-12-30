// Visual macOS-style wallpaper chooser: live miniature desktop preview card
// (with menu-bar translucency feedback), category filter tabs (All, Dynamic,
// macOS, Modern, Theme, Imported, Folders, Pictures), rounded thumbnail cards
// with diagonal-split dynamic previews, .heic dynamic wallpaper import, and
// crash-safe async thumbnail decoding.

#pragma once

#include <QMap>
#include <QString>
#include <QWidget>

namespace DynamicWallpaper
{
struct DynamicWallpaperSet;
}

class Choices;
class DesktopPreviewWidget;
class QAction;
class QButtonGroup;
class QComboBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;

class PictureChooser : public QWidget
{
    Q_OBJECT

  public:
    explicit PictureChooser(Choices& choices, QWidget* parent = nullptr);

    void setMenuBarPreview(bool translucent, double opacity);

  protected:
    void showEvent(QShowEvent* event) override;

  private:
    void addPicture(const QString& value, const QString& category, const QString& displayName = QString());
    void addDynamicSet(const DynamicWallpaper::DynamicWallpaperSet& set, const QString& folderPath = QString());
    void markChosen();
    void choose(const QString& value);
    void chooseDynamic(const QString& source, const QString& mode);
    void applyCategoryFilter(const QString& category);
    void updateCategoryButtons();
    void loadThumbnailForItem(QListWidgetItem* item);
    void loadThumbnail(const QString& value);
    void loadDynamicThumbnail(const QString& source, const QString& lightPath, const QString& darkPath);
    void updatePreview(const QString& value);
    void updateDynamicPreview(const QString& source, const QString& mode);
    void importPictures();
    void importHeicQueue(const QStringList& heicFiles);
    void addFolder();
    void manageFolders();
    void loadDynamicPacks();
    void loadImportedPictures();
    void loadUserFolders();
    void reloadUserFolders();
    void showItemContextMenu(const QPoint& pos);
    QStringList userFolders() const;
    QString importedDirPath() const;
    QString dynamicDirPath() const;
    QString resolveDynamicFramePath(const QString& source, const QString& mode) const;
    bool resolvedLocation(double& latOut, double& lonOut) const;
    QListWidgetItem* findItemByValue(const QString& value) const;
    QListWidgetItem* findItemByDynamicSource(const QString& source) const;
    QString fileOf(const QString& value) const;
    QString themeBackground() const;

    Choices& choices;
    DesktopPreviewWidget* preview = nullptr;
    QLabel* current_title = nullptr;
    QLabel* current_subtitle = nullptr;
    QPushButton* add_btn = nullptr;
    QComboBox* dynamic_mode_combo = nullptr;
    QButtonGroup* category_group = nullptr;
    QAction* manage_folders_action = nullptr;
    QMap<QString, QPushButton*> category_buttons;
    QListWidget* list = nullptr;
    QString active_category;
    QString active_dynamic_source;
    QString preview_requested_value;
    bool thumbnails_wanted = false;
    int preview_generation = 0;
};

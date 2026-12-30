// Visual macOS-style wallpaper chooser: live miniature desktop preview card
// (with menu-bar translucency feedback), category filter tabs (All, Modern,
// Theme, Pictures), rounded thumbnail cards with SVG support, and crash-safe
// async thumbnail decoding.

#pragma once

#include <QMap>
#include <QString>
#include <QWidget>

class Choices;
class DesktopPreviewWidget;
class QAction;
class QButtonGroup;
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
    void markChosen();
    void choose(const QString& value);
    void applyCategoryFilter(const QString& category);
    void updateCategoryButtons();
    void loadThumbnail(const QString& value);
    void updatePreview(const QString& value);
    void importPictures();
    void addFolder();
    void manageFolders();
    void loadImportedPictures();
    void loadUserFolders();
    void reloadUserFolders();
    void showItemContextMenu(const QPoint& pos);
    QStringList userFolders() const;
    QString importedDirPath() const;
    QListWidgetItem* findItemByValue(const QString& value) const;
    QString fileOf(const QString& value) const;
    QString themeBackground() const;

    Choices& choices;
    DesktopPreviewWidget* preview = nullptr;
    QLabel* current_title = nullptr;
    QLabel* current_subtitle = nullptr;
    QButtonGroup* category_group = nullptr;
    QAction* manage_folders_action = nullptr;
    QMap<QString, QPushButton*> category_buttons;
    QListWidget* list = nullptr;
    QString active_category;
    QString preview_requested_value;
    bool thumbnails_wanted = false;
    int preview_generation = 0;
};

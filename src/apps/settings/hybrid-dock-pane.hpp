// Big Sur / Monterey hybrid "Dock & Menu Bar" split-sidebar pane:
// left sub-sidebar lists Dock & Menu Bar plus Control Center / Menu Bar
// modules; right side shows either the Dock & Glass controls or the selected
// module's live Menu Bar + Control Center schematic preview.

#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class Choices;
class QCheckBox;
class QFileSystemWatcher;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;
class MenuBarPreview;
class ControlCenterPreview;

namespace SettingsUI
{
class ToggleSwitch;
}

class HybridDockPane : public QWidget
{
    Q_OBJECT

  public:
    explicit HybridDockPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& paneName);

  private:
    struct ModuleDef
    {
        QString key;          // panel.right / panel.hidden key
        QString title;
        QString icon;
        QString group;        // "Control Center", "Other Modules", "Menu Bar Only"
        QString description;
        QString targetPane;   // settings pane to jump to, if any
        QString openLabel;
        bool inControlCenter;
    };

    void buildDockPage(QWidget* page);
    void buildModulePage(QWidget* page);
    void populateSidebar();
    void selectRow(int row);
    void showCurrent();
    void updateModuleView(const ModuleDef& mod);
    void setModuleShown(const QString& key, bool shown);
    bool isModuleShown(const QString& key) const;
    QStringList effectivePanelDefaults() const;
    int currentIconSize() const;

    Choices& choices;
    QList<ModuleDef> modules;
    QString active_module_key;

    QListWidget* sidebar_list = nullptr;
    QStackedWidget* detail_stack = nullptr;

    // Dock controls
    QSlider* size = nullptr;
    QSlider* magnified_size = nullptr;
    SettingsUI::ToggleSwitch* magnification = nullptr;
    SettingsUI::ToggleSwitch* hides = nullptr;
    SettingsUI::ToggleSwitch* click_minimizes = nullptr;
    SettingsUI::ToggleSwitch* minimize_into_icon = nullptr;
    SettingsUI::ToggleSwitch* show_badges = nullptr;
    SettingsUI::ToggleSwitch* reflections = nullptr;
    QSlider* reflection_strength = nullptr;
    QWidget* reflection_row = nullptr;
    SettingsUI::ToggleSwitch* dock_blur = nullptr;
    SettingsUI::ToggleSwitch* menu_bar_blur = nullptr;
    QSlider* blur_amount = nullptr;
    QWidget* blur_row = nullptr;

    // Module detail controls
    MenuBarPreview* bar_preview = nullptr;
    ControlCenterPreview* cc_preview = nullptr;
    QLabel* mod_title = nullptr;
    QLabel* mod_desc = nullptr;
    QCheckBox* mod_show_check = nullptr;
    QPushButton* mod_open_btn = nullptr;
    QString mod_target_pane;

    QFileSystemWatcher* watcher = nullptr;
};

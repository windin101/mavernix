// The settings of the dock: how large its icons are, whether they grow
// under the pointer and how large they get then.

#pragma once

#include <QWidget>

class Choices;
class QFileSystemWatcher;
class QListWidget;
class QPushButton;
class QSlider;

namespace SettingsUI
{
class ToggleSwitch;
}

class DockPane : public QWidget
{
    Q_OBJECT

  public:
    DockPane(Choices& choices, QWidget* parent = nullptr);

  private:
    // The user's or the config's, else the theme's for this screen.
    int currentIconSize() const;
    // The dock's settings as the user's file holds them now: the dock's own
    // menu and divider change them too, while this window is open.
    void showCurrent();
    void populateMenuBarList();
    void updateMenuBarMoveButtons();
    void moveMenuBarItem(int delta);
    void saveMenuBarOrder();
    void saveMenuBarHidden();

    Choices& choices;
    QSlider* size = nullptr;
    SettingsUI::ToggleSwitch* magnification = nullptr;
    QSlider* magnified_size = nullptr;
    SettingsUI::ToggleSwitch* hides = nullptr;
    SettingsUI::ToggleSwitch* click_minimizes = nullptr;
    SettingsUI::ToggleSwitch* minimize_into_icon = nullptr;
    SettingsUI::ToggleSwitch* show_badges = nullptr;
    QListWidget* menu_bar_list = nullptr;
    QPushButton* menu_bar_up = nullptr;
    QPushButton* menu_bar_down = nullptr;
    QFileSystemWatcher* watcher = nullptr;
};

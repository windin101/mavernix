// The Accessibility pane: Golden Gate grouped cards covering Display & Pointer
// (cursor size, shake to locate, reduce transparency, reduce motion), Audio &
// Alerts (screen flash, UI/volume sounds), and Keyboard (repeat delay/speed).

#pragma once

#include <QWidget>

class Choices;
class QFileSystemWatcher;
class QSlider;

namespace SettingsUI
{
class ToggleSwitch;
}

class AccessibilityPane : public QWidget
{
    Q_OBJECT

  public:
    explicit AccessibilityPane(Choices& choices, QWidget* parent = nullptr);

  private:
    void showCurrent();

    Choices& choices;
    QSlider* cursor_slider = nullptr;
    SettingsUI::ToggleSwitch* shake_box = nullptr;
    QSlider* shake_slider = nullptr;
    SettingsUI::ToggleSwitch* reduce_transparency = nullptr;
    SettingsUI::ToggleSwitch* reduce_motion = nullptr;
    SettingsUI::ToggleSwitch* flash_box = nullptr;
    SettingsUI::ToggleSwitch* ui_sounds_box = nullptr;
    SettingsUI::ToggleSwitch* volume_feedback_box = nullptr;
    QSlider* repeat_delay_slider = nullptr;
    QSlider* repeat_rate_slider = nullptr;
    QFileSystemWatcher* watcher = nullptr;
};

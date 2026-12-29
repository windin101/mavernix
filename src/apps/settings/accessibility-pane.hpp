// The Accessibility pane: macOS two-column layout covering Display & Pointer
// (cursor size, shake to locate, reduce transparency, reduce motion), Audio &
// Alerts (screen flash, UI/volume sounds), and Keyboard (repeat delay/speed).

#pragma once

#include <QWidget>

class Choices;
class QCheckBox;
class QFileSystemWatcher;
class QSlider;

class AccessibilityPane : public QWidget
{
    Q_OBJECT

  public:
    explicit AccessibilityPane(Choices& choices, QWidget* parent = nullptr);

  private:
    void showCurrent();

    Choices& choices;
    QSlider* cursor_slider = nullptr;
    QCheckBox* shake_box = nullptr;
    QSlider* shake_slider = nullptr;
    QCheckBox* reduce_transparency = nullptr;
    QCheckBox* reduce_motion = nullptr;
    QCheckBox* flash_box = nullptr;
    QCheckBox* ui_sounds_box = nullptr;
    QCheckBox* volume_feedback_box = nullptr;
    QSlider* repeat_delay_slider = nullptr;
    QSlider* repeat_rate_slider = nullptr;
    QFileSystemWatcher* watcher = nullptr;
};

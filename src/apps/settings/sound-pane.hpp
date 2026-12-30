// Golden Gate-style Sound Settings pane: grouped Sound Effects card above an
// Output & Input card with a SegmentedControl switcher.

#pragma once

#include <QStringList>
#include <QWidget>

class Choices;
class QComboBox;
class QLabel;
class QSlider;

namespace SettingsUI
{
class ToggleSwitch;
}

class SoundPane : public QWidget
{
    Q_OBJECT

  public:
    SoundPane(Choices& choices, QWidget* parent = nullptr);

  private:
    static QStringList packs();
    static QStringList alertsOf(const QString& pack);

    void refreshAlerts(const QString& packName);
    void refreshVolumeControl(
        const QString& target, QSlider* slider, QLabel* percentLabel, SettingsUI::ToggleSwitch* muteSwitch);

    Choices& choices;
    QString default_alert_label;
    QComboBox* alert_combo = nullptr;
    QSlider* output_slider = nullptr;
    QLabel* output_percent = nullptr;
    SettingsUI::ToggleSwitch* output_mute = nullptr;
    QSlider* input_slider = nullptr;
    QLabel* input_percent = nullptr;
    SettingsUI::ToggleSwitch* input_mute = nullptr;
};

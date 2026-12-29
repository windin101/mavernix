// The Date & Time pane: analog clock + system time/NTP/time zone via
// timedatectl, and menu bar clock formatting with a Mojave menu-bar preview.

#pragma once

#include <QStringList>
#include <QWidget>

class AnalogClockWidget;
class Choices;
class QCheckBox;
class QComboBox;
class QFileSystemWatcher;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

class DateTimePane : public QWidget
{
    Q_OBJECT

  public:
    explicit DateTimePane(Choices& choices, QWidget* parent = nullptr);

  private:
    void readSystemState();
    void loadTimeZones();
    void filterTimeZones(const QString& text);
    void updateSetZoneButton();
    void updateLiveLabels();
    void updateClockFromChoices();
    void writeClockFormat();

    Choices& choices;
    QString system_timezone;
    QStringList all_timezones;
    QString clock_format;

    AnalogClockWidget* analog_clock = nullptr;
    QLabel* current_time_label = nullptr;
    QCheckBox* auto_time = nullptr;
    QLabel* ntp_status_label = nullptr;
    QLineEdit* zone_filter = nullptr;
    QComboBox* zone_combo = nullptr;
    QPushButton* set_zone_button = nullptr;
    QLabel* problem_label = nullptr;

    QLabel* clock_preview = nullptr;
    QCheckBox* show_in_bar = nullptr;
    QCheckBox* use_24_hour = nullptr;
    QCheckBox* show_seconds = nullptr;
    QCheckBox* show_day = nullptr;
    QCheckBox* show_date = nullptr;

    QTimer* tick = nullptr;
    QFileSystemWatcher* watcher = nullptr;
};

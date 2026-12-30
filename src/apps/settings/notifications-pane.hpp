// The Notifications pane: Golden Gate grouped cards for Do Not Disturb,
// banner timing, sound alerts, and per-application alert style cards.

#pragma once

#include <QSet>
#include <QString>
#include <QWidget>

class AlertStyleCard;
class Choices;
class QFileSystemWatcher;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QSlider;
class QTimeEdit;

namespace SettingsUI
{
class ToggleSwitch;
}

class NotificationsPane : public QWidget
{
    Q_OBJECT

  public:
    explicit NotificationsPane(Choices& choices, QWidget* parent = nullptr);

  private:
    void showCurrent();
    void updateSelection(QListWidgetItem* item);
    void updateAppRowText(const QString& appName, bool muted);
    void setAppMuted(const QString& appName, bool muted);
    void writeMutedApps();

    Choices& choices;
    QSet<QString> muted_apps;
    QString selected_app;

    QListWidget* source_list = nullptr;

    // Do Not Disturb & global controls
    SettingsUI::ToggleSwitch* dnd_enabled = nullptr;
    SettingsUI::ToggleSwitch* dnd_schedule = nullptr;
    QTimeEdit* dnd_from = nullptr;
    QTimeEdit* dnd_until = nullptr;
    SettingsUI::ToggleSwitch* play_sound = nullptr;
    QSlider* banner_slider = nullptr;

    // Per-app alert style
    QLabel* app_icon_label = nullptr;
    QLabel* app_name_label = nullptr;
    AlertStyleCard* card_none = nullptr;
    AlertStyleCard* card_banners = nullptr;
    QLabel* app_style_note = nullptr;

    QFileSystemWatcher* watcher = nullptr;
};

// The Notifications pane: macOS Mojave two-column source list with
// Do Not Disturb (manual and scheduled), global banners/sound controls,
// and per-application alert style cards (None / Banners).

#pragma once

#include <QSet>
#include <QString>
#include <QWidget>

class AlertStyleCard;
class Choices;
class QCheckBox;
class QFileSystemWatcher;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QSlider;
class QStackedWidget;
class QTimeEdit;

class NotificationsPane : public QWidget
{
    Q_OBJECT

  public:
    explicit NotificationsPane(Choices& choices, QWidget* parent = nullptr);

  private:
    void showCurrent();
    void updateSelection(QListWidgetItem* item);
    void updateDndSidebarRow();
    void updateAppRowText(const QString& appName, bool muted);
    void setAppMuted(const QString& appName, bool muted);
    void writeMutedApps();

    Choices& choices;
    QSet<QString> muted_apps;
    QString selected_app;

    QListWidget* source_list = nullptr;
    QListWidgetItem* dnd_item = nullptr;
    QStackedWidget* pages = nullptr;

    // Page 0: Do Not Disturb & global controls
    QCheckBox* dnd_enabled = nullptr;
    QCheckBox* dnd_schedule = nullptr;
    QTimeEdit* dnd_from = nullptr;
    QTimeEdit* dnd_until = nullptr;
    QCheckBox* play_sound = nullptr;
    QSlider* banner_slider = nullptr;

    // Page 1: Per-app alert style
    QLabel* app_icon_label = nullptr;
    QLabel* app_name_label = nullptr;
    AlertStyleCard* card_none = nullptr;
    AlertStyleCard* card_banners = nullptr;
    QLabel* app_style_note = nullptr;

    QFileSystemWatcher* watcher = nullptr;
};

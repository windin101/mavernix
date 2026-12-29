// The Notifications pane: Do Not Disturb (manual and scheduled), banner
// duration, notification sound, and per-app mute list.

#pragma once

#include <QWidget>

class Choices;
class QCheckBox;
class QFileSystemWatcher;
class QListWidget;
class QTimeEdit;

class NotificationsPane : public QWidget
{
    Q_OBJECT

  public:
    explicit NotificationsPane(Choices& choices, QWidget* parent = nullptr);

  private:
    void showCurrent();

    Choices& choices;
    QCheckBox* dnd_enabled = nullptr;
    QCheckBox* dnd_schedule = nullptr;
    QTimeEdit* dnd_from = nullptr;
    QTimeEdit* dnd_until = nullptr;
    QCheckBox* play_sound = nullptr;
    QListWidget* muted_list = nullptr;
    QFileSystemWatcher* watcher = nullptr;
};

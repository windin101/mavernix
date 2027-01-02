// Ventura–Sequoia style grouped left sidebar for mavernix-settings:
// live search filter, clickable user profile card, colored rounded-square
// icon badges, group hairlines, and Reset All Settings button.

#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>
#include <QWidget>

#include "app-theme.hpp"

class QFileSystemWatcher;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class SettingsSidebar : public QWidget
{
    Q_OBJECT

  public:
    struct Entry
    {
        QString name;
        QString title;
        QString icon;
        QString keywords;
    };

    SettingsSidebar(const QList<QList<Entry>>& groups, const QVariantMap& words, QWidget* parent = nullptr);

    void selectPane(const QString& name);
    void focusSearch();
    void setIconStyle(const QString& style, const QString& tone, const QColor& accent);
    void setUpdateCount(int count);
    void applyThemePalette();
    void applyUnifiedChrome(const AppThemeSpec& spec);
    QString firstPaneName() const;
    QLineEdit* searchEdit() const { return search_edit; }

  signals:
    void paneSelected(const QString& name);
    void optionSelected(const QString& paneName, const QString& highlightText);
    void resetAllRequested();

  private:
    void loadUserInfo();
    void refreshProfileCard();
    void updateProfileCardStyle();
    void filterItems(const QString& text);

    QString first_pane_name;
    QString username;
    QString full_name;
    QString home_dir;
    QString account_type;
    bool profile_selected = false;

    QLineEdit* search_edit = nullptr;
    QAction* search_icon_action = nullptr;
    QPushButton* profile_button = nullptr;
    QLabel* profile_avatar = nullptr;
    QLabel* profile_name = nullptr;
    QLabel* profile_role = nullptr;
    QPushButton* updates_banner_btn = nullptr;
    QLabel* updates_banner_badge = nullptr;
    int update_count = 0;
    QListWidget* list = nullptr;
    QFileSystemWatcher* face_watcher = nullptr;
    QWidget* traffic_row = nullptr;
    QWidget* traffic_lights = nullptr;
};

// The settings window: an overview of the panes (overview.hpp) and one pane
// at a time, with back and forward and a search field, and the View and
// Window menus a Mac's System Preferences has. The config's [settings] panes
// and [settings.words] say which panes there are.

#pragma once

#include <QMainWindow>
#include <QMap>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include "app-theme.hpp"

namespace UnifiedChrome
{
class TrafficLightsWidget;
class UnifiedTitleDragFilter;
} // namespace UnifiedChrome

class Choices;
class Overview;
class SettingsSidebar;
class QAction;
class QCloseEvent;
class QFrame;
class QLabel;
class QLineEdit;
class QPixmap;
class QResizeEvent;
class QScrollArea;
class QTimer;
class QVariantAnimation;
class QStackedWidget;
class QToolButton;

class SettingsWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit SettingsWindow(Choices& choices);

    // Does nothing for a name the window has no pane for.
    void showPane(const QString& name);
    void showPaneAndHighlight(const QString& name, const QString& targetText);
    void showOverview();
    void applyLiveTheme(const AppThemeSpec& spec);

  protected:
    // A pane that grows or shrinks while shown (a row appearing later) refits the window.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

  private:
    void saveSidebarHeight();
    // The window takes the shown page's height.
    void fitHeight();
    // With [animation.settings_page] "resize", a change of page grows or
    // shrinks the window to the new page, as a Mac's System Preferences
    // does, while the page left behind fades out over it.
    void changePage(const QPixmap& leftPage, int leftHeight);
    void endTransition();
    // Null for a name this program does not know.
    QWidget* makePane(const QString& name);
    QWidget* makeKeyboardPane();
    void makeMenus(const QVariantMap& words);
    void restyleChrome();

    // Restore Defaults… on a pane, and Reset All Settings… under the
    // overview: each asks first (pane-resets.hpp lists what a pane takes
    // back), then makes the panes anew, so they show the desktop's values.
    void restoreDefaults(const QString& name);
    void resetAll();
    void remakePane(const QString& name);
    bool askFirst(const QString& question, const QString& note, const QString& button);
    QString word(const char* key, const char* fallback) const;

    Choices& choices;
    QString program_name;
    // [animation.settings_page]: { kind: "resize" | "none", duration_ms }.
    QVariantMap page_motion;
    QVariantAnimation* resizing = nullptr;
    // While pages change: pictures of both over the real pages.
    QPointer<QWidget> transition;
    QStackedWidget* pages = nullptr;
    QMap<QString, int> pane_pages;
    QMap<QString, QString> pane_titles;
    // The pane in each page, to be made anew after a reset.
    QMap<QString, QPointer<QWidget>> pane_widgets;
    // [settings.words].
    QVariantMap words;

    // "" is the overview.
    void visit(const QString& name);
    // Back (-1) or forward (1).
    void stepInHistory(int by);
    void showPlace();

    Overview* overview = nullptr;
    SettingsSidebar* sidebar = nullptr;
    QScrollArea* scroll_area = nullptr;
    QLabel* sidebar_header_title = nullptr;
    QLabel* hybrid_header_title = nullptr;
    QToolButton* show_all_button = nullptr;
    QLabel* hybrid_profile_avatar = nullptr;
    QLabel* hybrid_profile_name = nullptr;
    QLabel* hybrid_profile_subtitle = nullptr;
    QFrame* sidebar_divider = nullptr;
    QFrame* nav_capsule = nullptr;
    QFrame* nav_capsule_divider = nullptr;
    QFrame* sidebar_header_line = nullptr;
    QWidget* hybrid_header = nullptr;
    QFrame* hybrid_header_line = nullptr;
    QAction* hybrid_search_icon = nullptr;
    QFrame* hybrid_banner_line = nullptr;
    QString last_live_desktop;
    bool last_live_dark = false;
    bool live_theme_initialized = false;
    bool sidebar_mode = false;
    bool hybrid_mode = false;
    QTimer* sidebar_save_timer = nullptr;
    QMap<QString, QPointer<QScrollArea>> pane_scrolls;
    QToolButton* back_button = nullptr;
    QToolButton* forward_button = nullptr;
    QAction* back_action = nullptr;
    QAction* forward_action = nullptr;
    QLineEdit* search = nullptr;
    UnifiedChrome::TrafficLightsWidget* header_traffic_lights = nullptr;
    QList<UnifiedChrome::UnifiedTitleDragFilter*> header_drag_filters;
    QStringList history;
    int history_place = -1;
};

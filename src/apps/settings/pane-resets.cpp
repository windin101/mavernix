#include "pane-resets.hpp"

#include <QMap>

QList<Choices::Key> pane_choices(const QString& pane)
{
    // { table, { keys } }; no keys is the whole table.
    using Tables = QList<QPair<QString, QStringList>>;
    static const QMap<QString, Tables> panes = {
        {QStringLiteral("dock"),
            {{QStringLiteral("dock"),
                 {QStringLiteral("icon_size"), QStringLiteral("largest_icon_size"), QStringLiteral("magnification"),
                     QStringLiteral("autohide"), QStringLiteral("click_minimizes"),
                     QStringLiteral("minimize_into_app_icon"), QStringLiteral("show_badges"),
                     QStringLiteral("window_reflections"),
                     QStringLiteral("window_reflection_opacity")}},
                {QStringLiteral("blur"),
                    {QStringLiteral("dock_shelf"), QStringLiteral("menu_bar"), QStringLiteral("offset")}},
                {QStringLiteral("panel"), {QStringLiteral("hidden"), QStringLiteral("right")}}}},
        {QStringLiteral("notifications"),
            {{QStringLiteral("notifications"),
                {QStringLiteral("banner_seconds"), QStringLiteral("sound"), QStringLiteral("do_not_disturb"),
                    QStringLiteral("dnd_schedule"), QStringLiteral("dnd_from"), QStringLiteral("dnd_until"),
                    QStringLiteral("muted_apps")}}}},
        {QStringLiteral("datetime"), {{QStringLiteral("panel"), {QStringLiteral("clock_format")}}}},
        {QStringLiteral("search"),
            {{QStringLiteral("search"),
                {QStringLiteral("folders"), QStringLiteral("depth"), QStringLiteral("most_of_a_kind"),
                    QStringLiteral("show_calculator"), QStringLiteral("show_applications"),
                    QStringLiteral("show_settings"), QStringLiteral("show_files"), QStringLiteral("show_folders"),
                    QStringLiteral("show_web"), QStringLiteral("excluded_folders")}}}},
        {QStringLiteral("desktop"), {{QStringLiteral("panel"), {QStringLiteral("translucent_menu_bar")}},
                                        {QStringLiteral("blur"), {QStringLiteral("panel_opacity")}},
                                        {QStringLiteral("desktop_files"), {QStringLiteral("show"),
                                            QStringLiteral("show_hard_disks"), QStringLiteral("show_external_disks"),
                                            QStringLiteral("show_optical_disks"),
                                            QStringLiteral("show_connected_servers")}},
                                        {QStringLiteral("desktop_menus"), {QStringLiteral("name")}},
                                        {QStringLiteral("desktop"), {QStringLiteral("picture"),
                                            QStringLiteral("dynamic_source"), QStringLiteral("dynamic_mode")}}}},
        {QStringLiteral("icons"), {{QStringLiteral("app_icons"), {}}, {QStringLiteral("app_names"), {}},
                                      {QStringLiteral("app_grid"), {QStringLiteral("hidden")}}}},
        {QStringLiteral("sound"),
            {{QStringLiteral("sounds"), {QStringLiteral("alert"), QStringLiteral("enabled"), QStringLiteral("pack"),
                                            QStringLiteral("volume_feedback")}}}},
        {QStringLiteral("trackpad"),
            {{QStringLiteral("input"),
                {QStringLiteral("tap_to_click"), QStringLiteral("natural_scroll"), QStringLiteral("touchpad_speed"),
                    QStringLiteral("touchpad_acceleration"), QStringLiteral("secondary_click")}}}},
        {QStringLiteral("mouse"),
            {{QStringLiteral("input"), {QStringLiteral("mouse_speed"), QStringLiteral("mouse_acceleration"),
                                           QStringLiteral("mouse_natural_scroll"), QStringLiteral("mouse_scroll_speed"),
                                           QStringLiteral("left_handed"), QStringLiteral("middle_click_paste"),
                                           QStringLiteral("shake_to_find"), QStringLiteral("shake_sensitivity")}}}},
        {QStringLiteral("energy"),
            {{QStringLiteral("idle"), {QStringLiteral("lock_before_sleep"), QStringLiteral("screen_off_after_seconds"),
                                          QStringLiteral("sleep_after_seconds")}},
                {QStringLiteral("power"), {QStringLiteral("lid_closed"), QStringLiteral("lid_turns_off_screen")}}}},
        {QStringLiteral("display"),
            {{QStringLiteral("display"), {QStringLiteral("scale"), QStringLiteral("screens"),
                                             QStringLiteral("main_screen"), QStringLiteral("sharp_x11")}}}},
        {QStringLiteral("theme"),
            {{QStringLiteral("theme_schedule"),
                 {QStringLiteral("enabled"), QStringLiteral("day"), QStringLiteral("night"),
                     QStringLiteral("night_from"), QStringLiteral("day_from")}},
                {QStringLiteral("appearance"), {QStringLiteral("accent"), QStringLiteral("font"),
                     QStringLiteral("glass_opacity"), QStringLiteral("icon_style"),
                     QStringLiteral("icon_style_tone")}},
                {QStringLiteral("icons"), {QStringLiteral("programs"), QStringLiteral("dock_and_menu_bar")}},
                {QStringLiteral("settings"), {QStringLiteral("layout")}}}},
        {QStringLiteral("desktops"),
            {{QStringLiteral("desktops"),
                 {QStringLiteral("count"), QStringLiteral("drag_to_edge_ms"), QStringLiteral("swipe_fingers")}},
                {QStringLiteral("window_overview"), {QStringLiteral("show_group_icons")}},
                {QStringLiteral("hot_corners"),
                    {QStringLiteral("top_left"), QStringLiteral("top_right"),
                        QStringLiteral("bottom_left"), QStringLiteral("bottom_right")}}}},
        {QStringLiteral("windows"),
            {{QStringLiteral("window"),
                 {QStringLiteral("snap_to_edges"), QStringLiteral("quit_closes_app"),
                     QStringLiteral("switcher_windows"), QStringLiteral("borderless_full_screen"),
                     QStringLiteral("snap_distance"), QStringLiteral("tile_margins"), QStringLiteral("tile_margin_px"),
                     QStringLiteral("resize_reach"), QStringLiteral("drag_key"),
                     QStringLiteral("title_double_click"), QStringLiteral("button_side"),
                     QStringLiteral("button_order")}},
                {QStringLiteral("gtk"), {QStringLiteral("button_side"), QStringLiteral("button_order")}}}},
        {QStringLiteral("toolkits"),
            {{QStringLiteral("gtk"), {QStringLiteral("use_theme")}},
                {QStringLiteral("qt"), {QStringLiteral("use_theme")}},
                {QStringLiteral("icons"), {QStringLiteral("programs"), QStringLiteral("dock_and_menu_bar")}}}},
        {QStringLiteral("keyboard"),
            {{QStringLiteral("shortcuts"), {}}, {QStringLiteral("commands"), {}},
                {QStringLiteral("game_keys"), {QStringLiteral("all_x11")}},
                {QStringLiteral("input"), {QStringLiteral("keyboard_layout"), QStringLiteral("keyboard_variant"),
                                              QStringLiteral("keyboard_switch_key")}}}},
        {QStringLiteral("startup"), {{QStringLiteral("session"), {QStringLiteral("users_autostart")}}}},
        {QStringLiteral("accessibility"),
            {{QStringLiteral("input"),
                 {QStringLiteral("cursor_size"), QStringLiteral("shake_to_find"), QStringLiteral("shake_sensitivity"),
                     QStringLiteral("key_repeat_delay_ms"), QStringLiteral("key_repeat_per_second")}},
                {QStringLiteral("window"), {QStringLiteral("reduce_motion")}},
                {QStringLiteral("screenshot"), {QStringLiteral("flash")}}}},
    };

    QList<Choices::Key> keys;
    for (const auto& [table, names] : panes.value(pane))
    {
        if (names.isEmpty())
        {
            keys.append({table, QString()});
        }
        for (const QString& name : names)
        {
            keys.append({table, name});
        }
    }
    return keys;
}

# Mavernix Detailed Technical Design

This document describes how Mavernix (`0.8.2`) is engineered end to end: its boot and session lifecycle, Wayfire compositor plugins, Quickshell UI and `Shell.Native` C++ module, shared platform/security libraries, all 11 native Qt 6 applications, IPC/D-Bus/filesystem contracts, theming and icon pipelines, security threat model, and build/test layout.

For shorter task-oriented guides, see [architecture.md](architecture.md), [configuration.md](configuration.md), [themes/README.md](themes/README.md), [panel-items.md](panel-items.md), [extensions.md](extensions.md), [app-store.md](app-store.md), [looks.md](looks.md), and [building.md](building.md).

---

## 1. Overview & Architectural Principles

Mavernix is a macOS-inspired Wayland desktop environment targeting Arch Linux and Manjaro. Rather than writing a display server or web runtime from scratch, it composes established Linux components and supplies the missing integration, theming, compositor behaviors, shell UI, and companion applications:

- **Compositor:** Wayfire `>=0.11.0` extended by **25 custom C++17 plugins** (`src/compositor/`).
- **Shell runtime:** Quickshell executing QML UI (`src/shell/`) backed by the **`Shell.Native 1.0`** C++ QML module (`src/shell/native/`: **31 registered QML types** and **5 `QQuickImageProvider`s**).
- **Native applications:** **11 Qt 6 apps** (`src/apps/` — 9 Qt Widgets, 2 Qt Quick/QML), **7** of which share `FinderThemeEngine` for live era styling.
- **Session orchestrator:** POSIX shell scripts and Python 3 modules (`src/session/`) compiling TOML configs and themes into runtime configuration files for Wayfire, Quickshell, GTK, Qt/Kvantum, KDE, portals, and SDDM.
- **Build & test:** Meson `>=1.3.0`, C++17 (`warning_level=2`, `buildtype=debugoptimized`), **41 automated Meson test targets** (39 C++ QtTest + 2 Python `unittest`).

### Core Design Rules

1. **Three-layer separation:**
   - **Code** implements generic desktop mechanisms (panel, dock, frames, effects, widgets, apps) with no hardcoded visual identity.
   - **Themes** (`data/themes/<name>/theme.toml` + assets, or user imports under `~/.local/share/mavernix/themes/<name>/`) define all visuals: sizes, colors, fonts, 9-slice images, sounds, and animation curves/durations.
   - **Desktop configs** (`data/config/<name>.toml` + user deltas in `~/.config/mavernix/<root-desktop>.json`) define layout and behavior: panel items, window button placement, keybindings, gestures, dock pins, and default apps.
2. **Zero copyrighted assets in Git:** The repository ships only clean-room procedural SVGs/PNGs (e.g., `tools/generate_retro_themes.py`) and TOML definitions. All Apple-derived themes, icons, cursors, and sounds are built locally from user-owned installers or local extraction tools and written outside the repository under `~/.local/share/`.
3. **Graceful degradation & strict containment:** Subsystems avoid silent secret downgrade, isolate untrusted parsing (`bubblewrap`, `prlimit`, `libarchive` over `O_NOFOLLOW`), validate outbound URLs against SSRF, and provide crash-safe fallbacks (`notice/shell.qml`, `log_guard.py`, `keep-running`).

### System Architecture

![Mavernix desktop running Golden Gate Dark with widgets, mounted volumes, and Dock](images/desktop-golden-gate.jpg)

```mermaid
flowchart TD
    subgraph Session["Session Layer (src/session/)"]
        SD["start-desktop"]
        CD["configure-desktop"]
        AL["at_login.py & after-session"]
        SD --> CD
        CD -->|"session.ini, shell.json, app-theme"| RT["$XDG_RUNTIME_DIR/mavernix/"]
    end

    subgraph Compositor["Wayfire Compositor (src/compositor/)"]
        WF["Wayfire 0.11+ Core"]
        PL["25 Custom C++ Plugins"]
        WF --- PL
    end

    subgraph Shell["Quickshell UI (src/shell/)"]
        QS["shell.qml (Panel, Dock, Overlays, 17 Widgets)"]
        SN["Shell.Native 1.0 (31 QML Types, 5 Image Providers)"]
        QS --- SN
    end

    subgraph Apps["Native Qt 6 Apps (src/apps/)"]
        CM["src/apps/common/ (OAuth, SecretStore, UrlSafety, Pkg, DynamicWallpaper, WindowState)"]
        A9["9 Qt Widgets Apps (Finder, Notes, News, Calendar, Reminders, Contacts, Settings, App Store, Setup)"]
        A2["2 Qt Quick Apps (About, Theme Installer)"]
        A9 --> CM
        A2 --> CM
    end

    subgraph Services["Linux System & Desktop Services"]
        DB["Session & System D-Bus"]
        SS["Secret Service (libsecret)"]
        PW["PipeWire / BlueZ / NetworkManager / UPower / logind"]
        SDDM["SDDM Greeter (/var/lib/mavernix-greeter/)"]
        CLOUD["Google / Microsoft / Open-Meteo / OSM / RSS / Arch+Flatpak"]
    end

    SD -->|"exec wayfire -c session.ini"| WF
    WF -->|"autostart: keep-running + log_guard"| QS
    WF -->|"autostart"| AL
    SN <-->|"WAYFIRE_SOCKET (4B LE + JSON) & overview-gesture.sock"| PL
    QS <-->|"UserChoices.qml & mavernix-reconfigure / SIGHUP"| CD
    CM <-->|"user_choices_file (plain.json) & shell.json"| QS
    CD -->|"sync_greeter.py"| SDDM
    SN <--> DB
    SN <--> PW
    SN <--> SS
    A9 <--> DB
    A9 <--> SS
    A9 <--> CLOUD
    SN <--> CLOUD
```

---

## 2. Session Lifecycle, Configuration & Theme Pipeline (`src/session/`)

`src/session/` contains 5 shell scripts, 19 Python modules/scripts, 5 build/template files (`paths.sh.in`, `paths.py.in`, `mavernix.desktop.in`, `kded6rc`, `meson.build`), 9 CLI helpers in `src/session/bin/`, `portals/wayfire-portals.conf`, and `notice/shell.qml`.

### 2.1 Boot & Login Sequence

```mermaid
sequenceDiagram
    participant DM as Login Manager (SDDM)
    participant SD as start-desktop
    participant CD as configure-desktop
    participant WF as Wayfire
    participant KR as keep-running / log_guard
    participant QS as Quickshell (shell.qml)
    participant AL as at_login.py / after-session

    DM->>SD: Exec start-desktop [NAME]
    SD->>SD: refresh_desktops.py & refresh_themes.py
    SD->>SD: pick_desktop.py (+ theme_schedule.py day/night)
    SD->>SD: Snapshot DESKTOP_BEFORE_* env, write dconf-profile & current
    SD->>CD: configure-desktop all "$state_dir"
    CD-->>SD: session.ini, shell.json, extensions.json, app-theme, desktop.env, theme-share
    SD->>SD: Export PATH, XDG_DATA_DIRS, XDG_CONFIG_DIRS, WAYFIRE_PLUGIN_PATH, QML_IMPORT_PATH
    SD->>WF: exec wayfire -c session.ini
    WF->>KR: Autostart shell
    KR->>QS: exec env --default-signal=HUP qs -p "$shell_dir"
    WF->>AL: Autostart at_login.py shell.json
    AL->>AL: place_once launchers, pam_kwallet_init, spawn mavernix-after-<pid>
    AL->>AL: dbus-update-activation-environment --systemd
    AL->>AL: Restart portals, stop conflicting kded6/file-manager daemons
    AL->>AL: [session] autostart, dex, mavernix-setup (first login), whats-new
```

Detailed steps inside `start-desktop`:

1. Sources generated `paths.sh` (`library_dir`, `data_dir`, `session_dir`, `program_dir`, `compositor_plugin_dir`, `compositor_metadata_dir`, `qml_module_dir`, `shell_dir`, `config_dir`, `user_config_dir`).
2. Runs `refresh_desktops.py` (syncs `~/.local/share/mavernix/config/*.toml` against `$LIBRARY_DIR/theme-installer/looks/*/look.toml`, backing up modified files to `*.before-update`) and `refresh_themes.py` (runs `$LIBRARY_DIR/theme-installer/updates.py` on `~/.local/share/mavernix/themes`).
3. Resolves the desktop config via explicit argument or `pick_desktop.py`: checks `~/.config/mavernix/desktop`, then newest `~/.local/share/mavernix/config/*.toml`, else `plain`. Applies `[theme_schedule]` day/night switching via `theme_schedule.py` when enabled. Lookup order: `$XDG_DATA_HOME/mavernix/config/<name>.toml` then `$DATA_DIR/config/<name>.toml`.
4. Initializes `state_dir = ${DESKTOP_STATE_DIR:-$XDG_RUNTIME_DIR/mavernix}`. Non-TTY runs capture stderr to `$state_dir/start-messages.log` and trap non-zero exit to display a bare Wayfire + `src/session/notice/shell.qml` diagnostic window (`$state_dir/notice.{ini,pid,log}`).
5. Sets `DESKTOP_NESTED=1` if `WAYLAND_DISPLAY` or `DISPLAY` is already set. Rotates `session.log`/`login.log` to `previous-{session,login}.log`.
6. Creates `$state_dir/dconf-profile` (`user-db:mavernix`) and exports `DCONF_PROFILE` so GNOME/GTK settings never leak into or from other desktop sessions.
7. Writes `$state_dir/current` (`config`, `extra_ini`, `extra_plugins`) and snapshots pre-session `GTK_THEME`, `GTK_MODULES`, `QT_STYLE_OVERRIDE`, `QT_QPA_SYSTEM_ICON_THEME`, `XCURSOR_THEME`, and `XCURSOR_SIZE` into `DESKTOP_BEFORE_*`.
8. Invokes `configure-desktop all "$state_dir"` and sources `$state_dir/desktop.env`.
9. Exports `DESKTOP_SHELL_SETTINGS="$state_dir/shell.json"`, prepends `XDG_DATA_DIRS` (`$state_dir/app-theme/share`, `$state_dir/share`, `$state_dir/theme-share`), `XDG_CONFIG_DIRS` (`$state_dir/app-theme/xdg`, `$state_dir/settings`, `$state_dir/default-programs`), and `PATH` (`$program_dir`, `$session_dir/bin`, `$state_dir/bin` including generated `mavernix-sound`), sets `XCURSOR_PATH`, `WAYFIRE_PLUGIN_PATH`, `WAYFIRE_PLUGIN_XML_PATH`, `QML_IMPORT_PATH`, `XDG_CURRENT_DESKTOP=wayfire`, and `DESKTOP_SESSION_PID=$$`.
10. Replaces itself with `exec wayfire -c "$state_dir/session.ini"`.

### 2.2 `configure-desktop` Verbs & Generators

`configure-desktop` supports three verbs:

- **`all`** (initial login) and **`switch`** (live desktop change) execute `configure_everything`:
  1. **`make_shell_config.py`:** Walks config `based_on` inheritance, overlays `~/.config/mavernix/<root-stem>.json` via `user_choices.py`, resolves `preferred_picture` in `$XDG_DATA_HOME/mavernix/wallpapers/`, resolves the theme chain via `themes.find_theme()`, applies accent (`ACCENT_COLORS`, 8 colors light/dark) and font overrides, selects icon themes (`programs` and `dock_and_menu_bar`) and sound packs, discovers extensions from `~/.config/mavernix/extensions` and `$DATA_DIR/extensions`, and writes `$state_dir/shell.json`. Then `refresh_extensions.py` links content-hashed `$state_dir/extension-versions/<name>-<sha16>` directories and atomically writes `$state_dir/extensions.json`.
  2. **`make_wayfire_config.py`:** Atomically writes `$state_dir/session.ini` (`session.ini.<pid>.new` → `os.replace`). Enables 36 `BASE_PLUGINS` (including 18 custom Mavernix plugins) plus conditional plugins (`blur`, `themed-minimize`, `themed-open-close`, `shake-to-find`, `game-vrr`, `touchpad-gestures`, `still-surfaces`, `vswipe`, `dock-window-reflections`, `closed-programs`, `--extra-plugins`, and plugins referenced in `~/.config/mavernix/wayfire.ini`). Appends `--extra` and user `~/.config/mavernix/wayfire.ini` last so user overrides win.
  3. **`make_app_theme.py`:** When the theme defines `[controls]`, generates `$state_dir/app-theme/`:
     - Kvantum theme: `share/themes/DesktopTheme/Kvantum/DesktopTheme.{svg,kvconfig}` + `xdg/Kvantum/kvantum.kvconfig` (cloned/patched from `/usr/share/Kvantum/<kvantum_base>`).
     - GTK 3/4 theme: `share/themes/DesktopTheme/gtk-{3.0,4.0}/{gtk.css,assets/*}` + `xdg/gtk-{3.0,4.0}/settings.ini`.
     - KDE colors & Dolphin integration: `xdg/kdeglobals`, `share/color-schemes/{DesktopTheme,BreezeLight,BreezeDark}.colors`, `share/kxmlgui5/dolphin/dolphinui.rc`, `xdg/dolphinrc`.
     - Outside nested sessions, symlinks `~/.config/Kvantum/DesktopTheme` to the generated Kvantum folder.
  4. **`write_interface_settings.py`:** Writes `org.gnome.desktop.interface`, `org.gnome.desktop.sound`, and `org.gnome.desktop.wm.preferences` (`button-layout`) into the isolated `DCONF_PROFILE`.
  5. **`make_default_programs.py`:** Writes `$state_dir/default-programs/mimeapps.list` from `[[default_programs]]`.
  6. **`write_program_entries`:** Generates `$state_dir/share/applications/mavernix-{settings,theme-installer,about,app-store,app-grid}.desktop` and updates `mimeinfo.cache`.
  7. **`themes.py --link-share`:** Builds merged `$state_dir/theme-share.d.<pid>/{icons,sounds}` across active + user/system themes and atomically flips the `$state_dir/theme-share` symlink.
  8. **`write_environment`:** Writes `$state_dir/desktop.env` (`GTK_THEME=DesktopTheme`, `GTK_MODULES` including `appmenu-gtk-module` when installed, `QT_STYLE_OVERRIDE=kvantum`, `QT_QPA_SYSTEM_ICON_THEME`, `XCURSOR_THEME`, `XCURSOR_SIZE`).
  9. **`sync_greeter.py`:** If `/var/lib/mavernix-greeter` exists and is writable, atomically copies wallpaper (`wallpaper.<ext>`, `0644`, max 64 MiB, `O_NOFOLLOW`), avatar (`face`), `.sync-meta.json`, and writes `/var/lib/mavernix-greeter/theme.conf.user` (`wallpaper`, `bgColor`, `face`, `desktop`, `era`=`modern|classic`, `dark`, `accent`, `font`, `clockFormat`).
- **`switch STATE_DIR NAME`:** Calls `user_choices.py --reset-visual-on-switch` (clears `VISUAL_OVERRIDE_KEYS` when switching between distinct theme families, while preserving them across Light ↔ Dark toggles within the same family), updates `current` and `~/.config/mavernix/desktop`, runs `configure_everything`, pushes updated env to systemd/D-Bus (`tell_services`), sends `SIGHUP` to `$state_dir/shell.pid`, and re-runs `write_compositor_settings` after 1 second for scaled cursor sizes.
- **`choices STATE_DIR`:** Fast path rewriting `session.ini`, refreshing a temporary `shell.json`, and calling `write_interface_settings.py --window-buttons-only`.

### 2.3 Theme Resolution & User-Local Theme Overrides (`themes.py`)

- Theme search order: `$XDG_DATA_HOME/mavernix/themes/<name>` → `$DATA_DIR/themes/<name>`.
- Asset override layer: `$XDG_DATA_HOME/mavernix/theme-overrides/<theme-name>/` is interleaved directly ahead of its matching theme in the `based_on` inheritance chain (`asset_layers_for_chain`) without shadowing `theme.toml`. Child themes and child overrides still take precedence over base layers.
- Joined cache: When `len(layers) > 1`, `themes.py` merges `theme.toml` according to `DATA_DIR/theme-keys.json`, hashes the merged TOML plus all non-TOML layer file mtimes/sizes into a 12-hex digest, and materializes symlinks + merged `theme.toml` atomically under `$XDG_CACHE_HOME/mavernix/joined-themes/<digest>/<name>/` (pruning stale digests).

### 2.4 Fault Tolerance, Portal/KDE Isolation & Cleanup

- **`keep-running` + `run-shell`:** `run-shell` exports `QS_DISABLE_CRASH_HANDLER=1`, records its PID in `$state_dir/shell.pid`, and executes `qs -p "$shell_dir"` with default `HUP` handling. `keep-running` treats exit code `129` (`SIGHUP`) as an intentional reload/switch; for unexpected exits it restarts automatically, capping at **5 crashes within 60 seconds** before launching `src/session/notice/shell.qml` with the last 12 lines of the newest Quickshell log.
- **`log_guard.py`:** Deduplicates repeated log lines (reporting counts every 60s) and kills runaway `qs` (`SIGTERM`, then `SIGKILL` after 3s) if output reaches **>= 5000 lines in 5 seconds**.
- **`src/session/portals/wayfire-portals.conf`:** Sets `[preferred] default=gtk`, `Screenshot=wlr`, `ScreenCast=wlr`.
- **`src/session/kded6rc`:** Symlinked into `$state_dir/settings/kded6rc` to disable 20 conflicting Plasma `kded6` modules; `at_login.py` also stops early `kded6`, `thunar.service`, and `org.xfce.Thunar`/`org.gnome.Nautilus` D-Bus services, and restarts `xdg-desktop-portal{,-gtk,-wlr}.service`.
- **`after-session`:** Spawned as transient unit `mavernix-after-<compositor_pid>`. Polls compositor PID every 2s; on exit, forwards the last 100 lines of `session.log`/`login.log` to `systemd-cat -t mavernix-session` (if `note_session_ends`), and restores/unsets all 10 `SESSION_SETTINGS_FOR_SERVICES` in systemd and D-Bus (pointing `DCONF_PROFILE` to `$XDG_RUNTIME_DIR/dconf-standard-profile` with `user-db:user`).

### 2.5 Session CLI Helpers (`src/session/bin/`)

| Helper | Role |
|---|---|
| `mavernix-switch` | Calls `configure-desktop switch` to change active desktop/theme live. |
| `mavernix-reconfigure` | Calls `configure-desktop choices`; with `--restart-shell`, verifies `/proc/<shell.pid>/comm == qs` and sends `SIGHUP`. |
| `mavernix-dock-geometry` | Reads newline-delimited JSON on stdin and maintains a persistent `WAYFIRE_SOCKET` IPC stream calling `dock-window-reflections/configure` (zeros rect on exit). |
| `mavernix-extensions-changed` | Invokes `refresh_extensions.py` against `$DESKTOP_SHELL_SETTINGS`; supports `--enable NAME` via `qs ipc call extensions switchOn`. |
| `mavernix-file-action` | Implements `new-folder`, `move-into`, and `duplicate` with collision-free naming (`"NAME 2"`, `"base copy.ext"`) via `gio` / `cp -a`. |
| `mavernix-start-program` | Launches apps as `systemd-run --user` transient units (`app-mavernix-<id>@<uuid>.service`, `ExitType=cgroup`, journal limit `100/30s`, `--ended` syslog hook to `mavernix-programs`), falling back to `os.execvp` if systemd is absent or `note_program_ends = false`. |
| `mavernix-check-theme` | Wraps `check_theme.py` to validate themes against build-time `theme-keys.json`. |
| `mavernix-sync-greeter` | Wraps `sync_greeter.py` to update `/var/lib/mavernix-greeter/`. |
| `mavernix-import-heic` | Wraps `import_dynamic_heic.py` (`heif-convert` + Apple XMP binary plist `solar`/`h24`/`apr` → `frame-XX.jpg` + `dynamic.json`). |

---

## 3. Wayfire Compositor Layer (`src/compositor/` — 25 Plugins)

All 25 plugin directories are compiled with `-DWLR_USE_UNSTABLE -DWAYFIRE_PLUGIN`, installed to `PREFIX/lib/mavernix/wayfire/`, and paired with XML option metadata in `PREFIX/share/mavernix/wayfire/`. Three directories rename their shared library (`decoration` → `libthemed-decoration.so`, `minimize` → `libthemed-minimize.so`, `open-close` → `libthemed-open-close.so`).

### 3.1 Complete Plugin Inventory

| # | Subdirectory | Library (`.so`) | Key Hooks / Signals | IPC Methods / Events | Config / State Files |
|---|---|---|---|---|---|
| 1 | `closed-programs` | `libclosed-programs.so` | Client created/destroy, `WL_DISPLAY_ERROR` logger, `view_mapped_signal`, `POLLRDHUP` | — | `/proc/<pid>/comm`; syslog `mavernix-compositor` (30/min cap) |
| 2 | `decoration` | `libthemed-decoration.so` | `new_transaction_signal`, `view_decoration_state_updated`, `view_tiled`, `reload_config`, custom scene node + `corner_clip_transformer_t` | — | `themed-decoration/*`; `<theme>/theme.toml` + PNG/`@2x`; `.desktop` `X-Mavernix-JoinedToolBar` |
| 3 | `desktop-aside` | `libdesktop-aside.so` | `OUTPUT_EFFECT_PRE`, pointer button signal, `client_disconnected`, `translation_node_t` wrapper on 4 layers | `desktop-aside/move`; event `desktop-aside-pressed` | — |
| 4 | `desktop-focus` | `libdesktop-focus.so` | `keyboard_focus_changed_signal` | — | — |
| 5 | `dock-window-reflections` | `libdock-window-reflections.so` | `view_mapped`, `OUTPUT_EFFECT_DAMAGE`, GLES2 `transformer_base_node_t` at `TRANSFORMER_BLUR+1` | `dock-window-reflections/configure`, `dock-window-reflections/stats` | `dock-window-reflections/blur` (default `9.0`) |
| 6 | `game-keys` | `libgame-keys.so` | Pre/post `wlr_keyboard_key_event` | — | `game-keys/{keys,programs,all_x11}` |
| 7 | `game-vrr` | `libgame-vrr.so` | Output/view fullscreen, minimize, workspace, map/unmap signals | — | `game-vrr/screens` |
| 8 | `held-modifiers` | `libheld-modifiers.so` | On-demand `seat->get_keyboard_modifiers()` | `held-modifiers/get` | — |
| 9 | `minimize` | `libthemed-minimize.so` | `animate_effects_registry_t` (`"genie"`, `"scale"`), GLES2 `warp_transformer_t` | — | `themed-minimize/{genie_duration,scale_duration}` |
| 10 | `open-close` | `libthemed-open-close.so` | `animate_effects_registry_t` (`"pop"`), `view_2d_transformer_t` | — | `themed-open-close/pop_duration` |
| 11 | `reachable-title-bars` | `libreachable-title-bars.so` | `view_mapped`, `view_change_workspace`, `workarea_changed` | — | — |
| 12 | `screen-edges` | `libscreen-edges.so` | `OUTPUT_EFFECT_OVERLAY` | — | — |
| 13 | `screen-modes` | `libscreen-modes.so` | Enumerates `output_layout` & `wlr_output->modes` | `screen-modes/list` | — |
| 14 | `scroll-momentum` | `libscroll-momentum.so` | Post axis, hold/swipe/pinch/button/key, pointer focus, 8ms `wl_timer` | — | `scroll-momentum/{deceleration_ms,min_start_velocity}`; `/proc/<pid>/{comm,maps}` |
| 15 | `shake-to-find` | `libshake-to-find.so` | Post motion/button, `output_pre_remove`, 16ms timer, `wlr_xcursor_manager` | — | `shake-to-find/sensitivity` (1–5), `input/cursor_{theme,size}` |
| 16 | `shared-edges` | `libshared-edges.so` | Replaces `default_wm`, `input_grab_t`, atomic `wf::txn::transaction_t` | — | `shared-edges/{enabled,tolerance,min_size}` |
| 17 | `shortcut-capture` | `libshortcut-capture.so` | `client_disconnected`, `wl_timer`, `bindings->set_enabled()` | `shortcut-capture/start`, `shortcut-capture/stop` | `shortcut-capture/timeout_ms` (default `30000`) |
| 18 | `snap-keys` | `libsnap-keys.so` | 4 `wf::ipc_activator_t` handlers | `snap-keys/{left,right,up,down}` | `snap-keys/{left,right,up,down}` |
| 19 | `still-surfaces` | `libstill-surfaces.so` | `output_plugin_activated_changed`, `OUTPUT_EFFECT_POST`, `take_snapshot()` | — | `still-surfaces/{names,sliding,during}`, reads `vswitch/{gap,duration}` |
| 20 | `touchpad-gestures` | `libtouchpad-gestures.so` | `wlr_pointer_swipe_*`, `wlr_pointer_pinch_*` (3 & 4 fingers) | Runtime `AF_UNIX` `SOCK_DGRAM`: `overview-gesture.sock` | `touchpad-gestures/*`, presence file `overview-open` |
| 21 | `window-attention` | `libwindow-attention.so` | `view_hints_changed`, `view_unmapped`, `client_disconnected` | `window-attention/watch`; event `window-attention` | — |
| 22 | `window-memory` | `libwindow-memory.so` | `view_mapped`, `view_change_workspace`, `view_pre_unmap`, `view_unmapped` | — | `$XDG_STATE_HOME/mavernix/window-positions.tsv` |
| 23 | `window-pictures` | `libwindow-pictures.so` | `view->take_snapshot()` + GPU ping-pong downsample | `window-pictures/write` | Caller-supplied `.rgba` / `.png` path |
| 24 | `x11-settings` | `libx11-settings.so` | `output_layout_configuration_changed`, non-blocking XCB/RandR (`xcb`, `xcb-randr`) | `x11-settings/{xwayland-ready,main-screen,window-id}` | `x11-settings/{primary_screen,dpi}` |
| 25 | `x11-windows` | `libx11-windows.so` | `new_xwayland_surface`, `view_mapped`, button/touch events, `request_{configure,move,resize}` | — | `x11-windows/{games,moves_need_button}` |

### 3.2 Deep-Dive on Key Plugins

- **`decoration` (`libthemed-decoration.so`):** Derived from Wayfire 0.11.0 `plugins/decor/` and refactored so visuals come solely from `<theme>/theme.toml`.
  - *Pre-map negotiation:* Hooks `wf::txn::new_transaction_signal` and inspects `wlr_xdg_toplevel_decoration_v1` directly (`current.mode` then `requested_mode` vs `core/preferred_decoration_mode`) so CSD apps (e.g., Discord started in tray) never flash server-side frames.
  - *Strict theme parsing (`theme-file.cpp`):* Uses `toml++` with `reject_unknown_keys()`, falling back to a flat grey window theme on error and caching by `theme.toml` mtime. Supports `[fonts.window_title]`, `[window.titlebar]` (normal/inactive/joined backgrounds, 1px line stacks for `separator`/`highlight`), `[window.buttons]` (including `hover_together` macOS traffic-light group hover), `[window.frame]` (`border_*`, `corner_radius`, `bottom_corner_radius`, 3-color exterior `rim`, resize grips), and `[window.shadow]`.
  - *Fills & text (`fill-painter.cpp`, `deco-theme.cpp`):* Fills take one of `{color}`, `{gradient, [positions]}`, or `{image, [slice=[t,r,b,l]]}` (9-slice PNG with `@2x` chosen at `scale >= 1.5`), plus optional `radius`, `border`, and repeating texture `overlay`. Titles render with Cairo + Pango (`PANGO_ELLIPSIZE_END`).
  - *Analytical Gaussian shadows:* Computed from separable 2D `std::erf` integrals (reach = `ceil(3*sigma + max(|dx|,|dy|))`), split into 4 outer bands (+ 2 bottom corner squares) so nothing draws behind translucent client surfaces. Frames `>= 2*reach + 1` 9-slice each band to avoid re-rasterizing during resize.
  - *Bottom rounded corners (`corner-clip.cpp`):* GLES2 `corner_clip_transformer_t` (z-order 0; disabled in fullscreen for direct scanout) excludes only the two `ceil(radius)` bottom corner squares from child scheduling, renders the uncut frame into `frame_buffers[2]`, renders the window into `window_buffers[2]`, and composites with an SDF circle anti-aliasing shader.
  - *Joined toolbars:* Matches `joined_views` or `.desktop` entries containing `X-Mavernix-JoinedToolBar=true` to select joined titlebar/separator art.

- **`dock-window-reflections`:** Pure GPU (GLES2) reflections with zero CPU readback. Attaches a `transformer_base_node_t` (`TRANSFORMER_BLUR + 1`) to `mavernix-dock-shelf` views and raises `mavernix-dock` above the shelf. On `OUTPUT_EFFECT_DAMAGE`, captures only the thin source strip above the shelf into cached `auxilliary_buffer_t` textures, generates a `glBlitFramebuffer(..., GL_LINEAR)` mip chain (`levelsX <= 3`, `levelsY <= 4`), and renders with a trapezoidal perspective (`slant`, `compression`), 32-tap (16-pair) golden-angle disk Gaussian blur, dark-reflection silver lift, and depth/proximity fade shader.

- **`window-pictures`:** Captures on-demand snapshots via `view->take_snapshot()` — it writes files to disk rather than exporting dmabufs or Wayland shm buffers. Crops out decoration shadows, progressively downsamples on GPU via ping-pong `wf::render_pass_t` bilinear blits (CPU box-filter fallback if offscreen allocation fails), and writes either fast premultiplied `.rgba` (`WINDOWPICTURE_P <w> <h>\n` header) or unpremultiplied `.png`.

- **`minimize` & `open-close`:** `minimize` registers `"genie"` (default `500ms linear`, 4 px horizontal mesh rows with phased cosine-eased funneling and slide toward `toplevel->get_minimize_hint()`; falls back to `"scale"` if the icon is not below the window) and `"scale"` (`200ms linear`). Its GLES2 `warp_transformer_t` uses a 48-tap (`12x4`) `dFdx`/`dFdy` box-averaging shader when `GL_OES_standard_derivatives` is present to suppress shimmer. `open-close` registers `"pop"` (`200ms circle`, scale `0.85 → 1.0`, alpha `0.0 → 1.0`).

- **`snap-keys` & `shared-edges`:** `snap-keys` maps Left/Right/Up/Down `wf::ipc_activator_t` calls through a pure `WLR_EDGE_*` bitmask state machine (`next_snap_step`) dispatching `tile_request()` / `minimize_request()`. `shared-edges` replaces `wf::get_core().default_wm`, intercepts single-edge drags on tiled windows, flood-fills contiguous seam neighbors within `tolerance` px (default 4 px) on both sides (`find_seam()`), clamps deltas with `limit_move()` honoring min/max hints and `min_size` (default 120 px), and commits all participating windows in a single atomic `wf::txn::transaction_t`.

- **`window-memory`:** Persists top-level window `(x, y)` positions (never `width`/`height`) in `$XDG_STATE_HOME/mavernix/window-positions.tsv` (`# app_id\toutput\tx\ty\n`, capped at 256 entries / 256 KiB). Uses hardened POSIX I/O (`O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC`, `fstat` uid/regular-file checks, `0700` dir, `O_CREAT|O_EXCL` `0600` temp + `fsync` + `rename`). On map, clamps to workarea, cascades `+28px` (up to 8 attempts) if another same-`app_id` window sits within 16 px, sets `event->is_positioned = true`, and re-checks on `wl_idle_call`.

- **`desktop-aside` & `desktop-focus`:** `desktop-aside` dynamically wraps `BACKGROUND`, `BOTTOM`, `WORKSPACE`, and `UNMANAGED` layers in `translation_node_t` so `TOP` and `OVERLAY` remain fixed while Notification Center pushes the desktop aside; eats clicks on shifted layers (emitting `desktop-aside-pressed`) and snaps home immediately if the mover IPC client disconnects. `desktop-focus` clears active toplevel focus (`focus_view(nullptr)`) whenever keyboard focus moves onto the `BACKGROUND` layer so clicking the desktop switches the global menu bar to desktop menus.

- **`touchpad-gestures` & `shortcut-capture`:** `touchpad-gestures` handles 3- and 4-finger swipes/pinches. For configured shell commands it triggers once past `swipe_distance` (`80.0`) or `pinch_change` (`0.25`). When `swipe_up_<N>` invokes `window_overview` and `$XDG_RUNTIME_DIR/mavernix/overview-gesture.sock` exists, vertical swipes stream continuous scrub updates (`"B"`, `"U <0..1000>"`, `"E <0|1>"`) over `AF_UNIX`/`SOCK_DGRAM`. `shortcut-capture` guards Wayfire's refcounted `bindings->set_enabled()` with strict alternation and auto-releases on client disconnect, `timeout_ms` (`30000` ms), or plugin `fini()`.

---

## 4. Desktop Shell & Native QML Module (`src/shell/` & `src/shell/native/`)

### 4.1 `shell.qml` Bootstrap & IPC Handlers

`src/shell/shell.qml` is a Quickshell `ShellRoot` that synchronously reads `$DESKTOP_SHELL_SETTINGS`, selects `mainScreen` (`[display] main_screen` or `Quickshell.screens[0]`, published to Xwayland via `MainScreen`), spawns per-screen `DesktopBackground` and `Panel` instances via `Variants`, mounts single-screen overlays on `mainScreen`, and exposes two `IpcHandler`s (plus a third in `Extensions.qml`):

- **`shell.run(action)` (22 actions):** `app_grid`, `volume_up`, `volume_down`, `volume_mute`, `brightness_up`, `brightness_down`, `media_play_pause`, `media_next`, `media_previous`, `lock`, `notification_list`, `search`, `quick_note` (`mavernix-notes --quick-note`), `window_overview`, `app_expose`, `switch_program`, `switch_program_back`, `empty_trash`, `quit_app`, `force_quit`, `center_window`, `edit_widgets`.
- **`sounds.play(event)`:** Plays theme/pack sound via `Sounds.qml`; triggers `ScreenFlash` on `"screen-capture"` when `[screenshot] flash` is enabled.
- **`extensions.switchOn(name)`:** Exposed by `Extensions.qml` so `refresh_extensions.py` can enable installed extensions through `UserChoices`.

### 4.2 Core Shell Surfaces

- **Panel & Global Menu** (`Panel.qml`, `PanelItems.qml`, `PanelTitle.qml`, `MenuOverlay.qml`, `HelpMenuPopover.qml`, `ClockPopover.qml`): Per-screen `PanelWindow` (`namespace: "desktop-panel"`), dims inactive monitors (`foregroundOpacity: 0.62`), conceals with empty input `Region` during `appGrid.open || windowOverview.showing` while keeping struts reserved. Built-in left/right items: `logo` (dynamic `dock` & `recent_items`), `app_name` (active app menu + `Hide`/`Hide Others`/`Show All`/`Quit`), `menus`, `clock` (`ClockPopover`), plus status `.qml` items (auto-inserts `control_center` before `clock`).
  - *Global menu transport:* Wayland apps expose `kde-appmenu-service-name` / `kde-appmenu-object-path`; X11 apps register with `MenuRegistrar` (`com.canonical.AppMenu.Registrar`) and are fetched via `com.canonical.dbusmenu`. There is **no** native `org.gtk.Menus`/`org.gtk.Actions` client; GTK apps participate via `appmenu-gtk-module`.
  - *Synthetic menus & Help:* Switches to `[desktop_menus]` when no toplevel is focused. Synthesizes a macOS-style `Window` menu (Minimize, Zoom, Full Screen, **Move & Resize** tiling submenu, Bring All to Front, window list) when absent, and provides live searchable `HelpMenuPopover` across menu items.
- **Bento Control Center** (`ControlCenterPopover.qml`, `ControlCenterGlyph.qml`, `status/control_center.qml`): Self-framed frosted/liquid-glass popover (`cardWidth: 296`) with connectivity card (Wi-Fi, Bluetooth, Ethernet drill-downs), Focus/DND, Light/Dark mode switch (`mavernix-switch`), Screen Settings, full-width Display & Sound sliders, MPRIS `Now Playing`, and compact utility pills. Wi-Fi scanning and BlueZ discovery activate only while their sub-pages are open.
- **Notification Center** (`NotificationList.qml`, `Banners.qml`): Right-anchored `WlrLayer.Top` drawer supporting `"slide"` (overlay) and `"push"` (`DesktopAside` shifting desktop left). Includes DND toggle bar, `Clear All`, app-grouped dismissible cards, and scaled medium **"Today" Widgets** (`notification_widgets.items`, default `["clock", "calendar", "system_monitor"]`).
- **Dock** (`Dock.qml`, `DockTile.qml`, `DockLayout.js`, `DockDrag.qml`, `DockFolders.qml`, `DockMenus.qml`, `FolderOverlay.qml`, `FolderGrid.qml`, `FolderFan.qml`): Bottom `PanelWindow` (`namespace: "mavernix-dock"`). Runs on `WlrLayer.Overlay` when raised or when `window_reflections` is active without a fullscreen app (streaming shelf geometry to `mavernix-dock-geometry`), dropping to `WlrLayer.Top` for fullscreen apps. Features grouped pins, drag reorder/remove, drag-in from `AppGrid`, magnification, autohide, minimized window previews (`WindowPictures`), live Calendar icon (`image://live-calendar/<YYYY-MM-DD>`), folder stacks with `QuickLook`, and **4-tier `LauncherBadges` priority**:
  1. `com.canonical.Unity.LauncherEntry` (`hasEntry()` is authoritative even at `0`).
  2. `mavernix-reminders` overdue/due-today count from `GoogleWorkspace`.
  3. `MailCraft` SNI tray tooltip / window title unread regex (`parseTitleUnread()`).
  4. Unread `Banners` notifications matched by `desktopEntry` or `appName`.
- **App Grid** (`AppGrid.qml`): Full-screen `WlrLayer.Top` launcher with responsive `gridScale` (`0.6–1.55`), horizontal paging (`pullShareThatTurns: 0.12`), drag-to-dock, `ApplicationMatch.js` filtering (hides `noDisplay` and `app_grid.hidden`), and 60s lazy wake caching.
- **Window Overview & Active-App Exposé** (`WindowOverview.qml`, `WindowOverviewLayout.js`): Displays `WindowPictures.takeOverview()` snapshots (max 1280 px) plus a workspace strip (`Desktops`). Supports `toggle()` (Mission Control), `toggleApp(appId)` (Exposé), and 1:1 touchpad scrubbing via `OverviewGesture`.
- **Spotlight Search** (`Search.qml`, `SearchMath.js`): `WlrLayer.Overlay` launcher searching inline math (`SearchMath.evaluate`, Enter copies), apps, 24 built-in `mavernix-settings` panes, files/folders (debounced 250 ms `find`, skipping dotfiles, `>= 2` chars), and web searches.
- **Quick Look** (`QuickLook.qml`): Centered `WlrLayer.Overlay` (`Exclusive` keyboard focus) shared by Desktop and Dock folder grids. Renders images directly, PDF page 1 via `pdftocairo -png -singlefile -f 1 -l 1 -scale-to 900` into `$XDG_RUNTIME_DIR/mavernix-ql-<gen>.png`, text/code via `head -c 32768`, and metadata via `stat`.
- **Lock Screen** (`LockScreen.qml`, `Idle.qml`): Uses Wayland `ext-session-lock` (`WlSessionLock`/`WlSessionLockSurface`), persisting `$XDG_RUNTIME_DIR/mavernix-locked` to re-lock after shell restarts. Authenticates via Quickshell `PamContext` (`lock.pam_service`, default `"login"`).
- **Hot Corners** (`HotCorners.qml`): Four 3×3 px `WlrLayer.Overlay` corner triggers with 160 ms dwell and 800 ms cooldown, suppressed on fullscreen apps.
- **Window Tiling** (`shell.qml`, `native/active-window.cpp`, `native/window-tile-math.cpp`): 11 presets (`left`, `right`, `top`, `bottom`, `top_left`, `top_right`, `bottom_left`, `bottom_right`, `fill`, `center`, `restore`). Uses Wayfire IPC `grid/slot_*` / `grid/restore` when `tile_margin_px <= 0`; otherwise computes exact `QRect` via `compute_tile_rect()` against `workarea`, caches prior geometry in `savedGeometries[viewId]`, and calls `window-rules/configure-view`.
- **`UserChoices.qml`:** Overlays sparse user JSON (`settings.user_choices_file`, e.g., `~/.config/mavernix/plain.json`) onto `default_config`, watching changes via `FileView { watchChanges: true }`. `tellCompositor()` hashes 11 compositor-owned tables (`input`, `idle`, `commands`, `shortcuts`, `gestures`, `display`, `window`, `desktops`, `blur`, `power`, `game_keys`) plus `panel.translucent_menu_bar` and `dock.window_reflections`, triggering `mavernix-reconfigure` (or `--restart-shell` when blurred surfaces, panel translucency, or dock reflections change).
- **Extension Host** (`Extensions.qml`): Watches `settings.extensions_file`, loads enabled extension backgrounds via content-hashed `load_directory` symlinks (passing `{ extension, extensions, settings, shell, screen }`), merges panel items (`panelItems(end)`), and exposes extension widgets normalized as `ext:<extName>:<type>`.

### 4.3 Desktop Surface, Widget Collision Avoidance & Mounted Volumes

- **`DesktopBackground.qml`:** Per-screen `WlrLayer.Background` `PanelWindow` (`WlrKeyboardFocus.OnDemand` so clicking clears active window focus). Cross-fades wallpapers over 900 ms (instant if `window.reduce_motion`), integrates `DynamicWallpaper` (manual coords → first Weather widget coords → clock fallback; writes frame to `desktop.picture` and debounces `mavernix-sync-greeter` by 500 ms), mounts `DesktopIcons` on `mainScreen` and `DesktopWidgets` on every screen, and provides a fallback right-click menu when icons are hidden.
- **`DesktopIcons.qml` + `DesktopVolumes` (`src/shell/native/desktop-volumes.{hpp,cpp}`):**
  - Displays `~/Desktop` (`FolderContents`) prepended with mounted volumes from `DesktopVolumes`, filtered live by `desktop_files.{show_hard_disks, show_external_disks, show_optical_disks, show_connected_servers}` (defaults in `data/config/plain.toml`: `false`, `true`, `true`, `false`). `DesktopIcons` stays visible if either files or any volume category is enabled.
  - `DesktopVolumes` polls `/proc/mounts` every 3s, scans `/run/user/<uid>/gvfs`, and watches `~/.config/mavernix/finder.json` for `custom_labels` overrides. Classifies:
    - `hard_disk`: root `/` (`Macintosh HD` default, icon `drive-harddisk-root`) plus non-removable `/mnt/*` mounts (`ejectable = false`).
    - `external_disk`: `/media/*`, `/run/media/*`, or block devices whose `/sys/block/<parent>/removable == 1` or canonical sysfs path contains `/usb` (catches external USB SSDs reporting `removable == 0`, `ejectable = true`).
    - `optical_disk`: `iso9660`/`udf`/`/dev/sr*` and GVFS `mtp:`/`gphoto2:`/`afc:` devices (`ejectable = true`).
    - `connected_server`: `cifs`, `smb3`, `smbfs`, `nfs`, `nfs4`, `sshfs`, `fuse.sshfs`, `davfs`, `fuse.davfs`, `afpfs`, `9p`, `ceph`, `glusterfs`, user `fuse.rclone` (excluding `<home>/Google Drive` & `<home>/OneDrive`), and GVFS `smb-share:`/`sftp:`/`ftp:`/`dav:`/`davs:`/`nfs:`/`afp:` (`ejectable = true`).
  - Volume entries key `desktop_files.places` by `"vol:" + path` (never colliding with Desktop filenames), offer only **Open** and **Eject “<name>”** (for ejectable volumes) in context menus, and block Trash, Rename, Duplicate, Quick Look, and dropping a volume icon into a desktop folder. `eject()` runs `udisksctl unmount -b <device>` (+ `eject` for `/dev/sr*`) or `gio mount -u <mountPath>`.
  - **Widget collision avoidance:** Computes `widgetRects` from `desktop_widgets.items` for the current `screen.name` (when `desktop_widgets.enabled !== false`) using `WidgetLayout.widgetDimensions(size)` padded by 8 px. `boxOverlapsWidget()` and `slotOverlapsWidget()` block widget-covered grid slots during auto-placement and `cleanUp()`, reflow hand-placed icons covered by a moved widget to `findNearestFreeSlot()`, and snap icons dropped onto a widget to the nearest free non-overlapping slot.

### 4.4 Desktop Widgets (`src/shell/widgets/` — 17 Built-in Widgets)

`WidgetLayout.js` defines the grid: `CELL = 170`, `GUTTER = 16`, `STEP = 186`, `EDGE_MARGIN = 22`, `CORNER_RADIUS = 22`, snapping to half-step (`93 px`) inside `usableArea()`. Dimensions: `small` = `170×170` (1×1), `medium` = `356×170` (2×1), `large` = `356×356` (2×2). State persists in `user_choices_file` (`plain.json`) under `desktop_widgets.{enabled, style, items}` where each item is `{ id, type, size, screen, x, y, config }`.

| # | `type` | QML File | Category | Sizes (`default`) | Configurable |
|---|---|---|---|---|---|
| 1 | `clock` | `ClockWidget.qml` | Time | `small`, `medium` (`small`) | No |
| 2 | `calendar` | `CalendarWidget.qml` | Time | `small`, `medium`, `large` (`small`) | No |
| 3 | `system_monitor` | `SystemMonitorWidget.qml` | System | `small`, `medium` (`medium`) | No |
| 4 | `storage` | `StorageWidget.qml` | System | `small`, `medium`, `large` (`medium`) | No |
| 5 | `weather` | `WeatherWidget.qml` | Info | `small`, `medium`, `large` (`medium`) | Yes |
| 6 | `now_playing` | `NowPlayingWidget.qml` | Media | `small`, `medium` (`medium`) | No |
| 7 | `sticky_note` | `StickyNoteWidget.qml` | Notes | `small`, `medium`, `large` (`small`) | Yes |
| 8 | `photos` | `PhotosWidget.qml` | Media | `small`, `medium`, `large` (`small`) | Yes |
| 9 | `home_assistant` | `HomeAssistantWidget.qml` | Home | `small`, `medium`, `large` (`medium`) | Yes |
| 10 | `find_my` | `FindMyWidget.qml` | Home | `small`, `medium`, `large` (`medium`) | Yes |
| 11 | `screen_time` | `ScreenTimeWidget.qml` | System | `small`, `medium`, `large` (`medium`) | No |
| 12 | `tips` | `TipsWidget.qml` | Info | `small`, `medium` (`medium`) | No |
| 13 | `stocks` | `StocksWidget.qml` | Info | `small`, `medium`, `large` (`medium`) | Yes |
| 14 | `news` | `NewsWidget.qml` | Info | `small`, `medium`, `large` (`medium`) | Yes |
| 15 | `podcasts` | `PodcastsWidget.qml` | Media | `small`, `medium`, `large` (`medium`) | Yes |
| 16 | `reminders` | `RemindersWidget.qml` | Notes | `small`, `medium`, `large` (`medium`) | Yes |
| 17 | `contacts` | `ContactsWidget.qml` | Info | `small`, `medium`, `large` (`medium`) | Yes |

`DesktopWidgets.qml` shares one `SystemStats` instance (2000 ms poll, active only when `system_monitor` or `storage` is mounted) and wraps each widget in `WidgetFrame.qml` (glass card, `icon_style` tinting via `MultiEffect`, drag-to-snap ghost, edit-mode remove badge, right-click menu). `WidgetGallery.qml` scans free spots starting from the left edge (`findFreeSpot()`) to avoid right-aligned desktop icons. `WidgetConfigDialog.qml` saves non-secret fields to `desktop_widgets.items` and stores Home Assistant bearer tokens exclusively in `SecretVault`.

### 4.5 Panel Status Items (`src/shell/status/` — 8 Items)

| File | Monitors / Controls |
|---|---|
| `battery.qml` | `UPower.displayDevice` laptop battery (`%`, time remaining, Energy Settings link, low/critical dialogs at `10%`/`5%`). |
| `bluetooth.qml` | `Quickshell.Bluetooth.defaultAdapter` (power toggle, paired devices, discovery only while menu open, pairing via `BluetoothAgent`). |
| `control_center.qml` | Tinted `control-center.svg` trigger opening `ControlCenterPopover`. |
| `network.qml` | `Quickshell.Networking` wired + Wi-Fi (scanning only while open, PSK prompt, Join Other Network, optional `tray_program` delegation). |
| `notifications.qml` | Notification Center toggle (dimmed at `0.45` opacity during DND; Alt-click toggles DND). |
| `search.qml` | Spotlight Search toggle (`held` while open). |
| `tray.qml` | `Quickshell.Services.SystemTray` host rendering untinted SNI items via recursive `TrayMenu.qml` (5 levels, 64 items/level). |
| `volume.qml` | Shared `outputVolume` + PipeWire sinks/sources (scroll wheel steps by `sounds.volume_step`, default `0.05`). |

*(Helpers: `StatusItem.qml`, `StatusFromConfig.qml`, `status/TrayMenu.qml`, `status/control-center.svg`.)*

### 4.6 `Shell.Native 1.0` Module (`src/shell/native/`)

On registration (`plugin.cpp`), `use_shell_icon_theme()` reads `shell_icon_theme` from `$DESKTOP_SHELL_SETTINGS` and applies `QIcon::setThemeName()` before QML loads icons, keeping `QT_QPA_SYSTEM_ICON_THEME` untouched for launched programs.

#### Registered QML Types (31)

| # | QML Type | Header | Role |
|---|---|---|---|
| 1 | `ActiveWindow` | `active-window.hpp` | Focused Wayfire view, app menu resolution, `tile(preset, marginPx)`. |
| 2 | `ApplicationMenu` | `application-menu.hpp` | `com.canonical.dbusmenu` client (`GetLayout`, `AboutToShow`, `Event`, coalesced updates). |
| 3 | `BluetoothAgent` | `bluetooth-agent.hpp` | BlueZ D-Bus pairing agent bridging PIN/passkey confirmation to QML. |
| 4 | `DesktopAside` | `desktop-aside.hpp` | Wayfire `desktop-aside` IPC bridge for Notification Center push mode. |
| 5 | `DesktopVolumes` | `desktop-volumes.hpp` | `/proc/mounts` + GVFS + `finder.json` labels monitor and `eject()`. |
| 6 | `Desktops` | `desktops.hpp` | Workspace count/switching and window relocation before shrinking workspaces. |
| 7 | `DynamicWallpaper` | `dynamic-wallpaper-controller.hpp` | 30s solar/clock dynamic wallpaper frame selector. |
| 8 | `FeedReader` | `feed-reader.hpp` | SSRF-hardened RSS 2.0/Atom/Podcast fetcher (`UrlSafety`, `kMaxRedirects=5`, 2 MiB caps, XML entity limit 1024, local artwork cache in `~/.cache/mavernix/shell/podcasts`, 64 files / 32 MiB). |
| 9 | `FileKind` | `file-kind.hpp` | MIME icon/generic icon and date-sort timestamp lookup. |
| 10 | `FolderContents` | `folder-contents.hpp` | Directory watcher exposing non-hidden entries (resolving `.desktop` launchers). |
| 11 | `FolderWatch` | `folder-watch.hpp` | Watches whether a directory (e.g., Trash) is non-empty. |
| 12 | `GoogleCalendar` | `google-calendar.hpp` | Dual-provider (Google Calendar v3 + MS Graph) sync, quick-add, 60s alert timer. |
| 13 | `GoogleWorkspace` | `google-workspace.hpp` | Dual-provider Tasks/To Do + People/Contacts sync and clipboard copy. |
| 14 | `HeldKeys` | `held-keys.hpp` | Polls `held-modifiers/get` for `ProgramSwitcher`. |
| 15 | `IconFiles` | `icon-files.hpp` | Main-thread `QIconLoader` index + `QFileSystemWatcher` + midnight `todayKey`. |
| 16 | `LauncherBadges` | `launcher-badges.hpp` | `com.canonical.Unity.LauncherEntry::Update` listener (cap 256 entries, 999999 count) + `parseTitleUnread()`. |
| 17 | `LidWatch` | `lid-watch.hpp` | UPower lid watcher + `systemd-logind` `handle-lid-switch` inhibitor. |
| 18 | `MainScreen` | `main-screen.hpp` | Calls `x11-settings/main-screen` for Xwayland primary output. |
| 19 | `MapTileCache` | `map-tile-cache.hpp` | OSM tile fetcher (24h cache in `~/.cache/mavernix/map-tiles/osm/`, HSL dark mode, alternating `composed-*.png`), `fitPoints()`, `distanceKm()`. |
| 20 | `MenuRegistrar` | `menu-registrar.hpp` | Owns `com.canonical.AppMenu.Registrar` (`kMaxTotalWindows=512`, `kMaxPerService=64`, service-exit purge). |
| 21 | `OverviewGesture` | `overview-gesture.hpp` | Receives `AF_UNIX`/`SOCK_DGRAM` touchpad scrub messages from `touchpad-gestures`. |
| 22 | `RecentItems` | `recent-items.hpp` | Watches `recently-used.xbel` for the Apple menu. |
| 23 | `RunningApps` | `running-apps.hpp` | Enumerates mapped Wayfire toplevels and terminates user-owned PIDs (`ForceQuitDialog`). |
| 24 | `ScreenTime` | `screen-time.hpp` | 5s focused-app tracker (pauses on lock/120s idle), 14-day JSON history in `~/.local/share/mavernix/screen-time.json`. |
| 25 | `SecretVault` | `secret-vault.hpp` | `SecretStore` bridge for Home Assistant tokens with one-way legacy file migration. |
| 26 | `SessionWatch` | `session-watch.hpp` | `systemd-logind` sleep/lock watcher holding delay inhibitor until `readyToSleep()`. |
| 27 | `ShortcutPause` | `shortcut-pause.hpp` | Calls `shortcut-capture/{start,stop}` for `ProgramSwitcher`. |
| 28 | `SoundPack` | `sound-pack.hpp` | Locates `.wav`/`.oga`/`.ogg` sound theme assets across XDG data dirs. |
| 29 | `SystemStats` | `system-stats.hpp` | Polls `/proc/stat`, `/proc/meminfo`, `/sys/class/hwmon`, `/sys/class/drm`, and deduplicated `QStorageInfo` volumes (15s storage interval). |
| 30 | `WindowAttention` | `window-attention.hpp` | Subscribes to `window-attention/watch` for Dock bounce alerts. |
| 31 | `WindowPictures` | `window-pictures.hpp` | Calls `window-pictures/write` for Dock minimized tiles and Overview snapshots. |

#### Image Providers (5)

| Provider ID | C++ Class | Function |
|---|---|---|
| `window-picture` | `WindowPictureProvider` | Loads `WINDOWPICTURE` / `WINDOWPICTURE_P` raw snapshots from `$XDG_RUNTIME_DIR/mavernix/` (strict canonical containment, no symlinks, max 16384 px). |
| `svg-icon` | `SvgIconProvider` | Renders `.svg`/`.svgz` via `librsvg` + Cairo (1–1024 px) restricted to canonical XDG/Mavernix directory allowlist. |
| `theme-icon` | `ThemeIconProvider` | Serves `image://theme-icon/<rev>/<name>` from `IconFiles` thread-safe cache (`librsvg` for SVG, `QImageReader` for `.icns`/`.ico`/PNG, delegates `"__live_calendar__"`). |
| `fitted-icon` | `FittedIconProvider` | Serves `image://fitted-icon/<fill>/<rev>/<name>`; trims alpha `< 24` margins and scales oversized third-party icons to match the theme's visual weight. |
| `live-calendar` | `LiveCalendarIconProvider` | Procedurally renders `image://live-calendar/<YYYY-MM-DD>` macOS squircle calendar icon (weekday band + day number). |

*(Internal helpers compiled into `libshellnative.so`: `compositor-socket` [4-byte little-endian `quint32` length prefix + compact JSON over `$WAYFIRE_SOCKET` with FIFO request queue and interleaved `"event"` dispatch], `file-moment`, `window-tile-math`.)*

---

## 5. Shared Application Platform (`src/apps/common/` & `FinderThemeEngine`)

`src/apps/common/` (22 files, including `controls.qrc` and 3 combo-chevron SVGs) provides core platform services shared across apps and, for Qt Core/Network-only units, `libshellnative.so`:

- **`FinderThemeEngine` (`src/apps/finder/finder-theme.{hpp,cpp}`):** Shared by **7 apps** (`finder`, `notes`, `calendar`, `reminders`, `contacts`, `news`, `app-store`). Watches `DESKTOP_SHELL_SETTINGS` (`shell.json`, 150 ms debounce) and maps the active desktop onto 8 `FinderEra` profiles (`Cheetah`, `TigerMetal`, `TigerAqua`, `SnowLeopard`, `MountainLion`, `Yosemite`, `BigSur`, `LiquidGlass`), applying icon themes, `@2x` textures, accent colors, sidebar icon modes, and era stylesheets.
- **`oauth-common.{hpp,cpp}` + `secret-store.{hpp,cpp}` + `google-token.{hpp,cpp}` + `microsoft-token.{hpp,cpp}`:**
  - `SecretStore` wraps `libsecret-1` (`org.freedesktop.secrets`) using schema `org.mavernix.Credentials` (`service`, `account` attributes, `SECRET_COLLECTION_DEFAULT`), honoring `MAVERNIX_DISABLE_SECRET_SERVICE=1` in tests.
  - `ScopedFileLock` takes advisory exclusive `flock(LOCK_EX|LOCK_NB)` on `<path>.lock` (`O_NOFOLLOW|O_CLOEXEC`, `0600`, 2000 ms retry).
  - `saveOAuthStateProtected` / `loadOAuthStateMerged` auto-migrate plaintext tokens into the keyring and **refuse silent downgrade to plaintext** when `secret_storage == "secret-service"` or keyring storage fails.
  - `GoogleTokenStore` (`google-oauth.json`, pins `oauth2.googleapis.com` / `accounts.google.com`) and `MicrosoftTokenStore` (`microsoft-oauth.json`, validates tenant, pins `login.microsoftonline.com/<tenant>/oauth2/v2.0/token`) watch config files (250 ms debounce), coalesce concurrent refreshes, use `ManualRedirectPolicy`, 256 KiB response caps, and 60s expiry margins.
  - `writeEncryptedRcloneConfig` stages a `0600` file in `$XDG_RUNTIME_DIR/mavernix`, encrypts it via `rclone config encryption set` + `secret-tool`, verifies `RCLONE_ENCRYPT_V0`, zeroes and unlinks the stage file, and refuses plaintext fallback.

```mermaid
flowchart LR
    UI["Settings / Setup (PKCE Loopback)"] -->|"OAuth exchange"| OC["oauth-common (ScopedFileLock + 0600 atomic write)"]
    OC -->|"tokens & client secrets"| SS["Secret Service (org.mavernix.Credentials)"]
    OC -->|"metadata only"| JSON["~/.config/mavernix/{google,microsoft}-oauth.json"]
    JSON -->|"QFileSystemWatcher"| TS["GoogleTokenStore / MicrosoftTokenStore"]
    SS -->|"merge secrets"| TS
    TS -->|"coalesced HTTPS refresh (ManualRedirectPolicy)"| ID["Google / Microsoft Token Endpoints"]
    TS --> APPS["Calendar, Reminders, Contacts, Shell Widgets"]
    OC -->|"RCLONE_ENCRYPT_V0 + secret-tool"| RC["~/.config/mavernix/rclone-*.conf"]
    RC --> FUSE["~/Google Drive & ~/OneDrive (FUSE)"]
```

- **`url-safety.hpp`:** Header-only anti-SSRF validator blocking non-public IPv4 (`0/8`, `10/8`, `100.64/10`, `127/8`, `169.254/16`, `172.16/12`, `192.0.0/24`, `192.168/16`, `198.18/15`, `>=224`), non-public IPv6 (`::`, `fe80::/10`, `fec0::/10`, `fc00::/7`, `ff00::/8`), disallowed hostnames (`localhost`, `.local`, `.internal`, `.home.arpa`, `.lan`, `.localdomain`, single-label names), userinfo, and control chars. `validateHostPublicAsync()` verifies every resolved address from `QHostInfo::lookupHost`. Callers enforce `ManualRedirectPolicy`, timeouts, and byte caps.
- **`window-state.{hpp,cpp}`:** Persists `{width, height, maximized}` in `~/.config/mavernix/window-state.json` (1 MiB cap, `O_NOFOLLOW`, `QLockFile`, `QSaveFile` `0600`, `0700` dir), clamping `[100..16384]` to `availableGeometry()` with 350 ms debounce and flush on `QEvent::Close`.
- **`dynamic-wallpaper.{hpp,cpp}`:** NOAA/Spencer UTC solar math (`computeSolarPosition`), directory auto-grouping (`dawn/day/dusk/night`, `day/night`, `light/dark`, `base/dark`), and `dynamic.json` pack loader (`solar`, `h24`, `phases`, `pair`, 1 MiB cap, canonical containment, extension allowlist) with local-clock fallbacks.
- **`pkg-backend.{hpp,cpp}` (`PkgUpdateManager`):** Argv-only updates for Arch/Manjaro repos (`pamac` preferred → `checkupdates` → `pacman -Qu`; upgrade via `pamac` or `pkexec /usr/bin/pacman -Syu --noconfirm`), opt-in AUR (`pamac`), Flatpak system+user, and firmware (`fwupdmgr`). Enforces `findTrustedSystemBinary()`, strict regex validators, kernel mismatch detection (`uname`), and 512 KiB output caps.
- **`pkg-catalog.{hpp,cpp}` (`PkgCatalogManager`):** Parses Arch/Manjaro and Flathub AppStream XML (96 MiB decompression cap), caches to `~/.cache/mavernix/appstore-catalog-v1.json` (32 MiB cap, mtime-fingerprinted), queries live installed state, searches AUR via `pamac`, and fetches the ArtCraft Suite OCI index (`https://getartcraft.com/index/static`, 8 MiB cap, 6h cache).

---

## 6. Native Era-Themed Applications (`src/apps/` — 11 Binaries)

All 11 binaries install into `PREFIX/lib/mavernix/bin/`.

| Binary | UI Toolkit | `FinderThemeEngine` | Primary Storage | Sync / IPC Highlights |
|---|---|---|---|---|
| `mavernix-finder` | Qt Widgets | Yes | `~/.config/mavernix/finder{,-tags}.json`, `plain.json` (`desktop_files`) | `/proc/mounts`, `udisksctl`, `prlimit` thumbs, `bsdtar` validation |
| `mavernix-notes` | Qt Widgets | Yes | `~/Google Drive/Notes`, `~/OneDrive/Notes`, `~/.local/share/mavernix/notes` | `libsodium` v2 lock, `libarchive` Keep import, OCR/PDF/audio |
| `mavernix-news` | Qt Widgets | Yes | `~/.local/share/mavernix/news/state.json`, `~/.cache/mavernix/news/images/` | 47 feeds (6 regions), Sports hub, `SafeAudioProxy`, D-Bus alerts |
| `mavernix-calendar` | Qt Widgets | Yes | `~/.config/mavernix/calendar.json` | Google Calendar v3 + MS Graph (`ms:`), ICS, D-Bus alerts |
| `mavernix-reminders` | Qt Widgets | Yes | `~/.config/mavernix/reminders.json` | Google Tasks + MS To Do (`ms:`/`mschk:`), Unity dock badge D-Bus |
| `mavernix-contacts` | Qt Widgets | Yes | `~/.config/mavernix/contacts.json` | Google People + MS Graph (`ms:`), vCard, allowlisted photo URLs |
| `mavernix-settings` | Qt Widgets | No (session Qt theme) | `plain.json` via `Choices`, `updates.json`, OAuth JSONs | 27 panes, Wayfire IPC, `Accounts`, `pkexec`, Howdy GUI |
| `mavernix-app-store` | Qt Widgets | Yes | `~/.cache/mavernix/appstore-catalog-v1.json`, `~/.local/share/mavernix/apps/` | `PkgCatalogManager`, ArtCraft OCI, Python `app_store.py` |
| `mavernix-theme-installer` | Qt Quick/QML | No (`[theme_installer]`) | `~/.local/share/mavernix/{themes,config}/` | `bubblewrap` Python backend, `apple_lzfse.py`, 7 looks |
| `mavernix-setup` | Qt Widgets | No (accent/font) | `~/.config/mavernix/{plain.json,setup-complete}` | 6-step wizard, Google PKCE, SHA-256 `MailcraftInstaller` |
| `mavernix-about` | Qt Quick/QML | No (`[about]`) | Read-only `/proc`, `/sys`, udev, `/etc/os-release` | `--facts` CLI mode, unprivileged hardware summary |

### Key App Technical Details

- **Finder (`mavernix-finder`):** Icon (`QListView`), List (`QTreeView`), and Miller Column (`FinderColumnView`) views, tabs, path/status bars, Quick Look, Get Info, Checksums, tags (up to 7 favorite tags), and Freedesktop Trash. **Finder Settings → General** renders *"Show these items on the desktop:"* checkboxes (`Hard disks`, `External disks`, `CDs, DVDs, and iPods`, `Connected servers`) writing atomically (`QSaveFile`, `0600`) to `desktop_files` in `DESKTOP_SHELL_SETTINGS` → `user_choices_file` (fallback `~/.config/mavernix/plain.json`), synced live with `DesktopIcons.qml` and System Preferences → Desktop. All file ops use `lstat`, `O_NOFOLLOW`, and `openat(..., O_DIRECTORY|O_NOFOLLOW)`; thumbnails cap subprocesses via `prlimit` (`pdftoppm` 512 MiB, `ffmpeg` 768 MiB, `ffprobe` 256 MiB, `bsdtar` 300s). Archive extraction pre-validates `bsdtar` listings (max 50,000 entries, rejects `..`/special types/escaping symlinks, checks `lstat` inode stability).
- **Notes (`mavernix-notes`):** Three-column Markdown editor (`--quick-note` mode), checklists, tables, pure-C++ `NotesMath` inline evaluator, gallery view, `.notes-meta.json` sidecar, 30-day `.Trash/`. Auto-selects `~/Google Drive/Notes` or `~/OneDrive/Notes` from `/proc/mounts` (mounting OneDrive as a concurrent second `NotesStore` when both are mounted).
  - *Encryption (`notes-crypto.cpp`):* `mavernix-note-enc-v2` (reads legacy v1) using `libsodium` Argon2id (`OPSLIMIT_INTERACTIVE`, `MEMLIMIT_INTERACTIVE`; decrypt bounds `<= 256 MiB` / `MODERATE`, min password 8 chars) + `XChaCha20-Poly1305-IETF` binding header fields (`format`, `kdf`, `opslimit`, `memlimit`, `saltB64`, `nonceB64`, `titleHint`) into AEAD AAD. `ScopedZeroBytes`/`sodium_memzero` scrub sensitive buffers; OCR index purges on lock.
  - *Keep Takeout import (`notes-keep-import.cpp`):* In-process `libarchive` ZIP extraction on a single `O_NOFOLLOW` descriptor (max 10,000 entries, 512 MiB total, 5 MiB/JSON, regular/dir only, `0700`/`0600` atomic writes).
  - *Media/OCR:* `QPdfDocument`/`QPdfView`, `ImageMarkupDialog`, `AudioRecorderBar`/`AudioPlayerCard` (optional local `whisper-cli` disabled for locked notes), async `tesseract`/`pdftotext`/`pdftoppm` OCR (64 KiB cap).
- **News (`mavernix-news`):** 6 regions (`NZ`, `AU`, `CA`, `UK`, `IE`, `INTL`), 47 built-in RSS/Atom/audio channels, OPML import/export, local affinity ranking (`rankArticlesForYou`), 10-league Sports hub, Reader Mode (`sanitizeReaderBodyHtml`, light/sepia/dark, serif/sans, 13–24 px), offline `offlineReader` storage, and D-Bus breaking-news alerts. Audio streams play exclusively through **`SafeAudioProxy`**: a `QTcpServer` bound to `127.0.0.1` ephemeral port with constant-time 128-bit hex token verification, loopback peer enforcement, max 4 concurrent sockets, 8 KiB header cap (5s timeout), 256 MiB stream cap, validated `Range` forwarding, `ManualRedirectPolicy`, and per-hop `UrlSafety::validateHostPublicAsync()`.
- **Calendar, Reminders & Contacts:** All three share dual-provider sync over `GoogleTokenStore` and `MicrosoftTokenStore` (prefixing Microsoft IDs with `ms:`, and To Do checklist items with `mschk:`). Calendar supports ICS import/export and `org.freedesktop.Notifications` alerts; Reminders supports subtasks, smart lists, `#tags`, Groceries auto-categorization, due alerts, and `com.canonical.Unity.LauncherEntry` dock badge publishing; Contacts supports vCard import/export, duplicate merge, Smart Lists, My Card, and strict HTTPS photo host allowlists (`*.googleusercontent.com`/`*.ggpht.com` or Graph `/photo/$value`).
- **System Settings (`mavernix-settings`):** 3 layout modes driven by `[settings].layout` (`classic` icon grid, `hybrid` Big Sur/Monterey banner + grid, `sidebar` Ventura+). **`Choices`** reads `DESKTOP_SHELL_SETTINGS`, merges `user_choices_file` (`plain.json`), writes single-key diffs via `QSaveFile`, and backs up on reset. Exact **27 panes**: `about`, `updates`, `dock` (`HybridDockPane` in hybrid mode), `notifications`, `search`, `datetime`, `users`, `accounts`, `printers`, `accessibility`, `icons`, `theme`, `desktop`, `sound`, `trackpad`, `mouse`, `energy`, `display`, `desktops`, `windows`, `extensions`, `toolkits`, `network`, `bluetooth`, `keyboard` (Shortcuts + Input Sources), `defaults`, `startup`.
  - *Users & Groups (`users-admin`):* `org.freedesktop.Accounts` + `/usr/bin/pkexec` + `/usr/bin/usermod` (blocks removing/demoting last admin), `libcrypt` **`$y$` yescrypt** password hashing (fallback `$6$` SHA-512) with `explicit_bzero()`, plus live **Howdy GUI** reading `/etc/howdy/config.ini` & `/etc/howdy/models/<user>.dat`, enumerating `/dev/video*`, and running unbuffered `/usr/lib/howdy/cli.py` or `/usr/bin/howdy` via `pkexec`.
  - *Software Update (`updates-pane`):* Wraps `PkgUpdateManager`, drives the sidebar update badge, highlights kernel mismatch reboots, and exposes copyable verbatim logs.
  - *Internet Accounts (`accounts-pane`):* Loopback PKCE OAuth servers (IPv4 Google, IPv4+IPv6 Microsoft), storage quota bars, service toggles, encrypted `rclone` setup, systemd user mount units, and Dolphin `user-places.xbel` integration.
  - *Desktop & Dynamic Wallpapers (`desktop-pane`):* Manages desktop file/volume toggles (matching Finder Settings), widget style/toggle, `Edit Widgets…` IPC button, dynamic wallpaper packs (`.heic` via `mavernix-import-heic`), and solar location overrides.
- **App Store (`mavernix-app-store`):** Built and linked as **Qt 6 Widgets** (`AppStoreWindow`; legacy `src/apps/app-store/qml/` files are unused and not installed). Unifies `PkgCatalogManager` (Arch/Manjaro + Flathub + AUR), ArtCraft Suite OCI index, `PkgUpdateManager`, and Python backend `backend/app_store.py` (JSON-lines stdout, GitHub org `mavernix-app` discovery, HTTPS allowlist `api.github.com`/`github.com`/`*.githubusercontent.com`, `_SafeRedirectHandler`, ETag cache, 512 MiB cap). Installs bundles to `~/.local/share/mavernix/apps/<name>/` and extensions to `~/.config/mavernix/extensions/<name>/` (notifying `mavernix-extensions-changed`).
- **Theme Installer (`mavernix-theme-installer`):** Qt Quick/QML frontend spawning `python3 backend/import_theme.py` in its own process group (`setpgid(0,0)` so cancel kills the whole tree). Runs extraction/decoding inside **`bubblewrap` (`bwrap`)** when available (`--unshare-all --die-with-parent --new-session`, read-only system/installer/backend binds, `--tmpfs /home /tmp /run`, writable staging dir only). Includes pure-Python `apple_lzfse.py` (LZFSE/LZVN port supporting `bvx-`/`bvxn`/`bvx1`/`bvx2`/`bvx$`), `carfile.py`, `artfile.py`, `sartfile.py`, `rsrcfile.py`, `macho.py`, `coreui_colors.py`. **9-stage pipeline:** `open` → `unpack` → `decode` → `theme` → `icons` → `cursors` → `sounds` → `dark` → `install` across **7 looks**: `sea-lion` (10.9), `yosemite` (10.10), `el-capitan` (10.11), `sierra` (10.12), `high-sierra` (10.13), `mojave` (10.14), `catalina` (10.15).
- **Setup Assistant (`mavernix-setup`):** 6-step wizard (Welcome, Appearance, Companion Apps, Google Account PKCE, Dock & Widgets presets, Summary) writing atomically (`O_NOFOLLOW`, `fsync`, `rename`) to `plain.json` + `setup-complete` and running `mavernix-switch`. `MailcraftInstaller` downloads MailCraft v0.46.0 (200 MiB cap), enforces SHA-256 checksum verification (256 KiB sums cap), and validates `tar -tvzf` listings (regular files & dirs only, no symlinks/hardlinks/devices/`..`).
- **About This Computer (`mavernix-about`):** Qt Quick/QML app (plus `--facts` CLI mode) reading hardware/OS data purely from unprivileged `/proc`, `/sys`, udev, and `/etc/os-release` (reused by Settings `AboutPane`).

---

## 7. IPC, D-Bus, Socket & Filesystem Contract Map

### 7.1 Wayfire IPC Methods & Events (over `$WAYFIRE_SOCKET`)

Framing: 4-byte little-endian `quint32` byte length + UTF-8 JSON object (`{"method":"...","data":{...}}`).

| Direction | Name | Provider / Consumer |
|---|---|---|
| Call | `desktop-aside/move` | `desktop-aside` ← `DesktopAside` (`NotificationList`) |
| Event | `desktop-aside-pressed` | `desktop-aside` → `DesktopAside` |
| Call | `dock-window-reflections/configure`, `.../stats` | `dock-window-reflections` ← `mavernix-dock-geometry` |
| Call | `held-modifiers/get` | `held-modifiers` ← `HeldKeys` (`ProgramSwitcher`) |
| Call | `screen-modes/list` | `screen-modes` ← `mavernix-settings` (`DisplayPane`) |
| Call | `shortcut-capture/start`, `.../stop` | `shortcut-capture` ← `ShortcutPause`, `compositor-link` |
| Call | `snap-keys/{left,right,up,down}` | `snap-keys` (IPC activators) |
| Call | `window-attention/watch` | `window-attention` ← `WindowAttention` |
| Event | `window-attention` | `window-attention` → `WindowAttention` (`Dock`) |
| Call | `window-pictures/write` | `window-pictures` ← `WindowPictures` (`Dock`, `WindowOverview`) |
| Call | `x11-settings/{xwayland-ready,main-screen,window-id}` | `x11-settings` ← `MainScreen`, `ActiveWindow` |
| Call | `grid/slot_{l,r,t,b,tl,tr,bl,br,c}`, `grid/restore` | Wayfire `grid` ← `ActiveWindow::tile()` |
| Call | `window-rules/{view-info,output-info,configure-view}` | Wayfire `window-rules` ← `ActiveWindow::tile()` |
| Event | `view-focused` | Wayfire core → `ActiveWindow` |

### 7.2 D-Bus Interfaces

| Bus | Interface | Role | Component |
|---|---|---|---|
| Session | `com.canonical.AppMenu.Registrar` (`/com/canonical/AppMenu/Registrar`) | Owned | `MenuRegistrar` |
| Session | `com.canonical.dbusmenu` | Consumed | `ApplicationMenu` |
| Session | `com.canonical.Unity.LauncherEntry` (`Update`) | Consumed / Emitted | `LauncherBadges` / `RemindersClient` |
| Session | `org.freedesktop.Notifications` | Consumed | `Banners`, `GoogleCalendar`, `CalendarAlertDispatcher`, `RemindersAlertDispatcher`, `News` |
| Session | `org.freedesktop.secrets` (`libsecret`) | Consumed | `SecretStore`, `SecretVault`, `GoogleTokenStore`, `MicrosoftTokenStore` |
| System | `org.freedesktop.Accounts` | Consumed | `UsersPane` (`mavernix-settings`) |
| System | `org.freedesktop.login1` | Consumed | `SessionWatch`, `LidWatch` (delay & lid inhibitors) |
| System | `org.bluez` | Consumed | `BluetoothAgent`, `status/bluetooth.qml`, `ControlCenterPopover`, `BluetoothPane` |
| System | `org.freedesktop.UPower` | Consumed | `LidWatch`, `status/battery.qml` |

### 7.3 Key Runtime & Persistent Paths

| Scope | Path | Purpose |
|---|---|---|
| Runtime | `$XDG_RUNTIME_DIR/mavernix/{shell.json,session.ini,desktop.env,current,dconf-profile,shell.pid}` | Generated session config & runtime state |
| Runtime | `$XDG_RUNTIME_DIR/mavernix/{extensions.json,extension-versions/,app-theme/,default-programs/,settings/,share/,bin/,theme-share}` | Generated overlays & symlinked assets |
| Runtime | `$XDG_RUNTIME_DIR/mavernix/overview-gesture.sock` & `overview-open` | `AF_UNIX` `SOCK_DGRAM` touchpad scrub bridge |
| Runtime | `$XDG_RUNTIME_DIR/mavernix-{locked,ql-<gen>.png}` | Session lock marker & Quick Look PDF preview temp |
| Runtime | `$XDG_RUNTIME_DIR/mavernix/{session,login,previous-session,previous-login,start-messages,notice}.log` | Session logs |
| Config | `~/.config/mavernix/{desktop,<root-desktop>.json,wayfire.ini,placed-on-desktop,setup-complete}` | Desktop choice, user deltas, overrides |
| Config | `~/.config/mavernix/{finder,finder-tags,notes-prefs,calendar,reminders,contacts,updates,window-state}.json` | Native app preferences & saved window sizes |
| Config | `~/.config/mavernix/{google,microsoft}-oauth.json` & `rclone-*.conf` | OAuth metadata (tokens in keyring) & encrypted rclone |
| Config | `~/.config/mavernix/extensions/` | User-installed shell extensions |
| Data | `~/.local/share/mavernix/{config,themes,theme-overrides,wallpapers}/` | User desktops, imported looks, overrides, dynamic packs |
| Data | `~/.local/share/mavernix/{apps,notes,news,screen-time.json}` | App Store bundles, local Notes, News state, Screen Time |
| State | `~/.local/state/mavernix/window-positions.tsv` | `window-memory` compositor window positions |
| Cache | `~/.cache/mavernix/{joined-themes,appstore-catalog-v1.json,artcraft-oci-index.json,artcraft-icons,updates-status.json,theme-installer.log,app-store.log}` | Build/fetch caches & backend logs |
| Cache | `~/.cache/mavernix/{shell/podcasts,map-tiles/osm,news/images}/` | Validated artwork, OSM tiles, News thumbnails |
| System | `/var/lib/mavernix-greeter/{theme.conf.user,wallpaper.<ext>,face,.sync-meta.json}` | SDDM greeter live theme & avatar sync |

---

## 8. Theming, Asset Pipeline & Icon Tooling (`data/`, `tools/`, `scripts/`)

### 8.1 Built-in Themes (`data/themes/` — 20) & Configs (`data/config/` — 20)

- **Standalone / Classic (6):** `plain` (baseline, 4 SVGs), `cheetah` (117 images), `tiger` (115 images), `tiger-metal` (Brushed Metal, 10 images), `snow-leopard` (117 images), `mountain-lion` (119 images).
- **Modern light/dark pairs (14, inheriting user-imported `mojave`/`mojave-dark`):** `yosemite{,-dark}`, `big-sur{,-dark}`, `monterey{,-dark}`, `sonoma{,-dark}`, `sequoia{,-dark}`, `tahoe{,-dark}`, `golden-gate{,-dark}` (each ships `wallpaper.svg` and inherits `[controls]` from `mojave`).
- **Sound packs:** Zero audio files ship in `data/`; packs are generated locally during Theme Installer imports or via `tools/extract_osx_assets.py`.
- **SDDM theme (`data/sddm/mavernix/`):** `Main.qml` (930-line Qt 6 greeter), `metadata.desktop` (Theme-API `2.0`, `QtVersion=6`), `theme.conf`, and symlink `theme.conf.user -> /var/lib/mavernix-greeter/theme.conf.user`.

### 8.2 Offline Asset & Icon Tooling (`tools/` & `scripts/`)

| Script | Role |
|---|---|
| `tools/extract_osx_assets.py` | Extracts `.icns`/`.aif`/`.caf` from user-owned local OS X installers (`tiger`, `snow-leopard`, `mountain-lion`, `big-sur`) into `~/.local/share/{icons,sounds}/` using `theme-installer/backend/{make_icons,make_sounds}.py`. |
| `tools/generate_retro_themes.py` | Clean-room 4× supersampled Pillow generator producing shipped `data/themes/{cheetah,tiger,snow-leopard,mountain-lion}/images/`. |
| `tools/generate_retro_panel_logos.py` | Derives period-styled retro Apple menu bar buttons locally from user's Mojave `panel-logo@2x.png` into `~/.local/share/mavernix/theme-overrides/`. |
| `tools/import_macos27_icons.py` | Clones/reads `macOS-27-Icons` (`Beta 1..7`, `27.2/27.3`, `Apple apps`, `Creator Studio`), maps stems to freedesktop names (`48/128/256`), and installs into `~/.local/share/icons/GoldenGate{,-dark}`. |
| `tools/generate_missing_era_icons.py` | Clean-room SVG generator (`rsvg-convert` + Pillow) filling gaps across Tier 2 (retro Dock + Big Sur Settings), Tier 3 (GoldenGate Settings/apps/places/devices/status), and Tier 4 (56-stem mimetype catalog). |
| `tools/generate_thirdparty_icons.py` | Clean-room 6-era icon generator for 18 third-party apps (ArtCraft suite, Steam, Copilot, Stability Matrix, VSCode, Antigravity, Mavernix News, Google Chrome, NordVPN, Filelight, KDE Connect) plus `launchpad-retro` (`view-app-grid`). |
| `scripts/install-mavernix.sh` | Non-interactive Meson configure/compile/install bootstrapper (`--dry-run` supported). |

---

## 9. Security Architecture & Threat Model

| Threat Surface | Concrete Mitigations |
|---|---|
| **OAuth & rclone secrets** | Stored in Secret Service (`org.mavernix.Credentials`); `flock` cross-process locking; `0600`/`0700` atomic writes; refuses silent downgrade to plaintext; `rclone` encrypted with `RCLONE_ENCRYPT_V0` + `secret-tool`, staging file zeroed & unlinked. |
| **Locked Notes at rest & in memory** | `libsodium` `mavernix-note-enc-v2` (Argon2id + `XChaCha20-Poly1305-IETF`), full header bound into AEAD AAD, 8-char password floor, decryption parameter bounds (`<=256 MiB`, `<=MODERATE`), `sodium_memzero` buffer scrubbing, OCR index purged on lock, local transcription disabled when locked. |
| **Untrusted macOS installers** | `mavernix-theme-installer` isolates parsing in `bubblewrap` (`--unshare-all --die-with-parent --new-session`, read-only mounts, no `/home`, no network); process-group `SIGTERM` cleanup. |
| **Archive extraction & symlink traversal** | Keep Takeout ZIPs extracted in-process via `libarchive` over single `O_NOFOLLOW` fd (10,000 entries, 512 MiB cap, regular/dir only). Finder pre-validates `bsdtar` listings (50,000 entries, rejects `..`/special types/escaping symlinks, checks `lstat` inode stability). MailCraft verifies SHA-256 + `tar -tvzf` listing. All Finder/Notes/window-memory ops enforce `O_NOFOLLOW` and `0600`/`0700`. |
| **SSRF, redirects & malicious feeds/media** | `UrlSafety` blocks loopback/RFC1918/CGNAT/link-local/ULA/multicast/internal hostnames and checks every resolved DNS IP asynchronously. Callers enforce `ManualRedirectPolicy`, timeouts, and byte caps. `FeedReader` sets XML entity expansion limit `1024` and caches validated artwork locally. News audio routes through loopback token-gated `SafeAudioProxy`. App Store enforces GitHub HTTPS allowlists & `_SafeRedirectHandler`. |
| **Subprocess DoS & privilege escalation** | Finder thumbnails run under `prlimit` memory/CPU caps. `PkgUpdateManager` executes argv-only binaries via `findTrustedSystemBinary()` with strict package/Flatpak ID regexes. `users-admin` hashes passwords with `yescrypt` (`explicit_bzero`), guards against deleting/demoting the last admin, and invokes `pkexec` with fixed system paths. Untrusted titles/labels/notifications render as `Qt::PlainText` / HTML-escaped. |
| **Shell stability & compositor input** | `log_guard.py` kills runaway log loops; `keep-running` caps crashes at 5/60s. `MenuRegistrar` caps total windows (512) and per-service registrations (64). `ShortcutPause`/`shortcut-capture` auto-restores bindings on client exit or timeout. `SvgIconProvider` and `WindowPictureProvider` enforce strict canonical path allowlists. |

---

## 10. Build System, Install Layout & Verification

### 10.1 Meson Build & Dependencies

- Root `meson.build`: `mavernix` `0.8.2`, C++17, `warning_level=2`, `buildtype=debugoptimized`, `meson_version >= 1.3.0`, license `GPL-3.0-or-later`.
- Dependencies: `wayfire >=0.11.0`, `tomlplusplus`, `gio-unix-2.0`, `librsvg-2.0`, `libsecret-1`, `libsodium`, `libarchive`, `libcrypt` (`users-admin`), `xcb` + `xcb-randr` (`x11-settings`), and `qt6` (`Core`, `Gui`, `Qml`, `Quick`, `Widgets`, `DBus`, `Network`, `Multimedia`, `Pdf`, `PdfWidgets`, `PrintSupport`, `Concurrent`, `Test`).

### 10.2 Install Layout

- **`PREFIX/lib/mavernix/`:** `bin/` (11 apps), `session/` (5 shell scripts, 19 Python scripts, `paths.{sh,py}`, `kded6rc`, `bin/` 9 helpers, `notice/shell.qml`, `portals/wayfire-portals.conf`), `wayfire/` (25 `.so` plugins), `qml/Shell/Native/` (`libshellnative.so` + `qmldir`), `app-store/` (Python backend), `theme-installer/` (Python backend + 7 looks).
- **`PREFIX/share/mavernix/`:** `shell/` (QML UI), `config/` (20 `.toml`), `themes/` (20 dirs), `theme-keys.json` (generated by `check_theme.py --collect docs/themes/`), `wayfire/` (25 XML metadata files), `apps/{about,theme-installer}/qml/`.
- **System share paths under `PREFIX/share/`:** `wayland-sessions/mavernix.desktop`, `sddm/themes/mavernix/`, `applications/` (7 `.desktop` files), `icons/hicolor/{scalable,16x16,22x22,24x24,32x32}/apps/`.

### 10.3 Automated Test Suite (41 Meson Targets)

`tests/meson.build` registers **40 targets** (38 C++ with `MAVERNIX_DISABLE_SECRET_SERVICE=1` + 2 Python `unittest` suites); `src/apps/finder/meson.build` registers **1 additional C++ target** (`finder-logic`), totaling **41 targets**:

- **Compositor (5 C++):** `snap-keys`, `shared-edges`, `shake-to-find`, `theme-file`, `window-memory`.
- **Shell Native (10 C++):** `window-tile`, `system-stats`, `screen-time`, `feed-reader`, `map-tile-cache`, `google-calendar`, `google-workspace`, `launcher-badges`, `desktop-volumes`, `live-calendar-icon`.
- **Settings (10 C++):** `keyboard`, `panel-modes`, `icon-theme-names`, `clock-format`, `screen-layout`, `network-ip-utils`, `google-account`, `microsoft-account`, `users-admin`, `settings-controls`.
- **Common / Packaging / OAuth (6 C++):** `window-state`, `oauth-common`, `secret-store`, `dynamic-wallpaper`, `pkg-backend`, `pkg-catalog`.
- **Companion Apps (8 C++):** `reminders-api`, `contacts-api`, `calendar-api`, `news-store`, `notes-store`, `setup-state`, `machine`, `finder-logic`.
- **Python (2 targets):**
  - `session-config` (`tests/test_session_config.py`, **114** test methods): validates session scripts, configs, themes, docs, and Theme Installer looks.
  - `app-store` (`tests/test_app_store.py`, **70** test methods, `timeout: 180`): tests `src/apps/app-store/backend`.

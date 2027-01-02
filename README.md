<p align="center">
  <img src="data/icons/mavernix.svg" alt="Mavernix" width="160">
</p>

<h1 align="center">Mavernix</h1>

<p align="center">
  <b>A macOS-inspired Wayland desktop built on Wayfire, Quickshell, and Qt 6.</b><br>
  <a href="docs/building.md">Install</a> · <a href="docs/usage.md">Use</a> · <a href="docs/themes/README.md">Themes</a> · <a href="CONTRIBUTING.md">Contribute</a>
</p>

<p align="center">
  <a href="https://discord.gg/9JC4cWKzjT"><img src="https://img.shields.io/badge/Discord-Join-5865F2?logo=discord&logoColor=white" alt="Join the Discord"></a>
</p>

Mavernix is a complete Linux desktop environment with a global menu bar, bento Control Center, Notification Center, floating Dock, desktop widgets, a suite of 11 era-themed native Qt 6 apps, and a sandboxed Theme Installer. Under the hood it runs on [Wayfire](https://github.com/WayfireWM/wayfire) and [Quickshell](https://quickshell.org) and targets Arch-based Linux distributions (built and tested on Arch Linux and Manjaro).

<p align="center">
  <img src="docs/images/desktop-golden-gate.jpg" alt="Mavernix desktop running the Golden Gate Dark theme with widgets, mounted volumes, and Dock">
</p>

## Screenshots

| | |
|---|---|
| ![Classic OS X Snow Leopard era](docs/images/era-snow-leopard.jpg)<br><sub>OS X Snow Leopard era (desktop, widgets & Finder)</sub> | ![macOS Sequoia era](docs/images/era-sequoia.jpg)<br><sub>macOS Sequoia era (light theme, widgets & Finder)</sub> |
| ![Sea Lion look, dark and light](docs/images/sea-lion.jpg)<br><sub>Sea Lion look (OS X 10.9 Mavericks, dark & light)</sub> | ![Window Overview / Mission Control](docs/images/window-overview.jpg)<br><sub>Window Overview / Mission Control</sub> |
| ![Finder](docs/images/finder.jpg)<br><sub>Finder (`mavernix-finder`)</sub> | ![News](docs/images/news.jpg)<br><sub>News (`mavernix-news`)</sub> |
| ![App Store](docs/images/app-store.jpg)<br><sub>App Store (`mavernix-app-store`)</sub> | ![System Settings](docs/images/settings.jpg)<br><sub>System Settings (`mavernix-settings`)</sub> |
| ![Notification Center & Today Widgets](docs/images/notification-center.jpg)<br><sub>Notification Center & Today widgets</sub> | ![App Grid](docs/images/app-grid.jpg)<br><sub>App Grid / Launchpad</sub> |

## Themes, Eras & Theme Installer

Mavernix includes **20 built-in theme definitions** spanning classic OS X through modern Liquid Glass, with era-matched scrollbars, period-accurate icons (Finder, Notes, News, Google Chrome, and Launchpad / App Grid), Kvantum/GTK theming, a matching SDDM login theme with live wallpaper and avatar sync, and dynamic solar/clock wallpapers (including `.heic` import and a 6K wallpaper gallery):

- **Classic & Retro OS X:** `cheetah`, `tiger`, `tiger-metal` (Brushed Metal), `snow-leopard`, `mountain-lion`
- **Flat & Modern macOS (light & dark):** `yosemite`, `big-sur`, `monterey`, `sonoma`, `sequoia`, `tahoe`, `golden-gate` (Liquid Glass)
- **Baseline:** `plain`

Hand your own OS X / macOS installer to the Theme Installer (`mavernix-theme-installer`) to extract and build the full theme locally inside a `bubblewrap` sandbox:

| Installer | Look | Status |
|---|---|---|
| OS X 10.9 Mavericks | Sea Lion (light & dark) | supported |
| OS X 10.10 Yosemite | Yosemite | supported |
| OS X 10.11 El Capitan | El Capitan | supported |
| macOS 10.12 Sierra | Sierra | supported |
| macOS 10.13 High Sierra | High Sierra | supported |
| macOS 10.14 Mojave | Mojave (light & dark) | supported |
| macOS 10.15 Catalina | Catalina | supported |

Mavernix doesn't ship any of Apple's files. Every imported look is built from your own copy of the installer.

## Desktop Shell, Compositor & Widgets

- **Top bar & Global Menu:** Multi-monitor panels, overflow guard, lazy submenus with icons and radio marks, Help search, synthetic App/Window menus, reorderable status items, and a Clock calendar popover.
- **Control Center & Notifications:** Bento-layout Control Center with subviews and Notification Center Today view with live Do Not Disturb.
- **Dock & Switching:** Floating era-themed Dock with live Calendar icon, `LauncherBadges` D-Bus notification badges, Quick Look in Dock folder grids, Active-App Exposé, Hot Corners, and Sequoia-style window tiling presets.
- **Desktop & Icons:** Mounted desktop volumes (hard disks, external disks, CDs/DVDs/iPods, connected servers) synced with Finder Settings, plus widget-icon grid collision avoidance.
- **Spotlight & Quick Look:** Instant search with calculator and System Settings jumping, plus desktop file Quick Look preview.
- **Compositor plugins:** Custom Wayfire plugins including `window-memory` (persisting per-app window positions across launches alongside native app size persistence), window reflections, rounded/shadowed decorations, snap keys, shake-to-find, touchpad gestures, and more.
- **17 Native Desktop Widgets:** Calendar, Clock, Contacts, Find My (cached OpenStreetMap tiles), Home Assistant, News, Now Playing, Photos, Podcasts (with safe local artwork caching), Reminders, Screen Time, Sticky Note, Stocks, Storage, System Monitor, Tips, and Weather.

## Native Era-Themed Apps

All 11 native Qt 6 apps live in `src/apps/`, share era-aware styling across every theme, and remember their window dimensions and positions:

| Binary | Description |
|---|---|
| `mavernix-finder` | Icon, List, and Miller Column views, drag-and-drop, reorderable Favorites and tier-sorted Locations, tags, Quick Look, Get Info, freedesktop thumbnails, recursive search, Trash, and archives. |
| `mavernix-notes` | Three-column Markdown editor, rich formatting, checklists (with auto-sort), tables, Math Notes inline evaluator, attachments, image markup, PDF viewer, audio recording/transcription, OCR search, Google Keep Takeout importer (`libarchive`), Google Drive / OneDrive sync, and libsodium-encrypted locked notes. |
| `mavernix-calendar` | Day, Week, Month, and Year views, rich event editor, recurrence, `.ics` import/export, desktop alerts, and Google / Microsoft Graph sync. |
| `mavernix-reminders` | Lists, smart lists, subtasks, due dates, priorities, alerts, and Google Tasks / Microsoft To Do sync. |
| `mavernix-contacts` | Card editor, groups/folders, smart lists, duplicate detection & merge, vCard import/export, photos, and Google People / Microsoft Graph sync. |
| `mavernix-news` | Multi-country open RSS/Atom news aggregator (NZ, AU, CA, UK, IE, International), clean Reader Mode, offline saved stories, OPML import/export, Sports hub, D-Bus notifications, and Audio briefings via a local loopback proxy. |
| `mavernix-app-store` | Era-themed Qt 6 frontend for Arch/AUR packages, Flatpak apps, and the ArtCraft Suite OCI Flatpak remote, plus Mavernix GitHub app bundles and extensions. |
| `mavernix-settings` | System Settings / Preferences with 27 panes including Appearance, Desktop & Dynamic Wallpapers, Dock, Displays, Sound, Network, Bluetooth, Printers & Scanners, Accessibility, Keyboard/Mouse/Trackpad, Internet Accounts, Software Update (Arch repo/AUR split, Flatpak, Firmware), Users & Groups (with Howdy face recognition GUI), and Extensions. |
| `mavernix-setup` | First-login Setup Assistant and bootstrapper. |
| `mavernix-about` | Hardware summary, display refresh rate, multi-drive storage, and Memory tab. |
| `mavernix-theme-installer` | Sandboxed GUI installer for building classic OS X and macOS looks from your own installer images. |

## Internet Accounts & Cloud Sync

- **Google OAuth 2.0 (PKCE):** Google Drive (rclone FUSE mount), Calendar, Tasks, Contacts, and Notes.
- **Microsoft OAuth 2.0 (PKCE):** OneDrive (rclone FUSE mount), Calendar, To Do, Contacts, and Notes via Microsoft Graph.
- Unified OAuth layer (`oauth-common`) with cross-process file locking, refresh coalescing, live config watchers, hardened loopback OAuth callbacks, and Secret Service keyring storage.

## Security & Testing

- **Keyring & cloud secrets:** Tokens live in Secret Service (`libsecret`) with no silent downgrade to plaintext on existing keyring-backed configs; `rclone` configs use `RCLONE_ENCRYPT_V0` encryption with verified output.
- **Locked notes:** `libsodium` Argon2id + XChaCha20-Poly1305-IETF (`mavernix-note-enc-v2`) binding KDF/salt/nonce/title header fields into AEAD AAD, 8-char minimum password, off-UI-thread decryption, `sodium_memzero` buffer scrubbing, OCR index purging on lock, and blocked direct execution of active/executable attachments.
- **Safe archives & files:** In-process `libarchive` Keep Takeout ZIP extraction over a single `O_NOFOLLOW` descriptor, symlink/root-containment checks across `NotesStore` and `Finder`, and `0600`/`0700` private atomic writes.
- **Network & SSRF protection:** Shared `UrlSafety` public-IP validator with `ManualRedirectPolicy` and per-hop async DNS verification, wall-clock timeouts, streaming byte caps, loopback `SafeAudioProxy` for News audio, and locally cached `FeedReader` podcast artwork.
- **Privileged helpers & dialogs:** Hardened Polkit dialogs, CLI argument validation, `yescrypt` password hashing in Users & Groups, and Qt `PlainText` escaping on untrusted labels and desktop notifications.
- **Automated tests:** 41 Meson unit tests (`meson test -C build`) covering compositor plugins, theme/window state, OAuth, keyring, cloud APIs, Notes, News, `FeedReader`, Finder, package management, App Store, and Users admin.

## Install

On Arch Linux / Manjaro, Mavernix is in the AUR as [`mavernix`](https://aur.archlinux.org/packages/mavernix):

```sh
yay -S mavernix
```

To build from this repository (see [docs/building.md](docs/building.md) for the full dependency list):

```sh
sudo pacman -S --needed base-devel meson ninja wayfire glm vulkan-headers tomlplusplus \
    qt6-base qt6-declarative qt6-multimedia qt6-wayland qt6-webengine librsvg glib2 \
    libsecret libsodium libarchive libxcrypt

meson setup build --prefix=/usr
meson compile -C build
meson test -C build
sudo meson install -C build
```

Then pick Mavernix on your login screen.

Just want to look around first? `dev/run-in-container` runs it in a Podman container, no install needed.

## Contributing

Bug reports, themes and docs fixes are all welcome, and you don't need to know any C++. See [CONTRIBUTING.md](CONTRIBUTING.md).

## Docs

[Design](docs/design.md) · [Architecture](docs/architecture.md) · [Usage](docs/usage.md) · [Configuration](docs/configuration.md) · [Themes](docs/themes/README.md) · [Looks](docs/looks.md) · [Panel items](docs/panel-items.md) · [Extensions](docs/extensions.md) · [App Store](docs/app-store.md) · [Sound packs](docs/sound-packs.md)

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Two compositor plugins are based on Wayfire's and keep its MIT license too (`src/compositor/*/LICENSE-wayfire`). The Theme Installer's LZFSE decoder is a port of Apple's [lzfse](https://github.com/lzfse/lzfse) and keeps its BSD-3-Clause license too (at the top of `src/apps/theme-installer/backend/apple_lzfse.py`).

Mavernix is not affiliated with or endorsed by Apple Inc. Mac, macOS and OS X are trademarks of Apple Inc.

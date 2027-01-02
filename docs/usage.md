# Using the desktop

Here's how to get around. "Super" is the key with the Windows logo on it.

The keys aren't the same on every desktop, so the table below has one column for `plain` and one for `sea-lion`. Don't like a key? You can change any of them in Settings, Keyboard.

## Where things are

| What | Where |
|---|---|
| Your programs | The dock at the bottom. Click a program to start it, or to bring it up if it's already open. Right-click it for "Keep in Dock" and "Quit". |
| All programs | The app grid. Open it from its tile in the dock, with its key, or with a four-finger pinch. |
| All open windows side by side | The window overview. Use its key, or swipe up with three fingers. |
| Find a program or file by name | Search. Click the magnifying glass in the panel, or press Super+Space. |
| Notifications you missed | The icon at the right end of the panel, alongside the bento Control Center and Notification Center Today view. |
| Settings | "Settings…" in the menu at the end of the panel, or in the dock's right-click menu. |
| Your files | The Finder tile in the dock opens `mavernix-finder` (with Icon, List, and Miller Column views, tags, Quick Look, and reorderable Favorites / tier-sorted Locations). |
| What's in a folder | Click its tile in the dock (Downloads is there to start with). Right-click it to change how it opens. |
| Log out, restart, shut down | The menu at the end of the panel. It always asks first. |

## Keys

| | `plain` | `sea-lion` |
|---|---|---|
| search | Super+Space | Super+Space |
| all programs | Super+A | F4, or the Launchpad key |
| all windows | Super+W | F3, the Mission Control key, or Ctrl+Up |
| show the desktop | Super+D | F11, or Super+Mission Control key |
| program switcher | Super+Tab | Super+Tab |
| next window | Alt+Tab | Super+` |
| close the window | Alt+F4 | Super+Q |
| minimise | Super+H | Super+M |
| full screen | F11 | Ctrl+Super+F |
| left or right half, then a quarter; whole screen; back | Super+arrows | Super+arrows |
| the desktop to the left or right | Ctrl+Alt+Left, Right | Ctrl+Left, Right |
| screenshot of the screen, of a part | Print, Shift+Print | Super+Shift+3, Super+Shift+4 (add Ctrl to only copy it) |
| lock | Super+L | Ctrl+Super+L |
| a terminal | Super+Enter | Super+Enter |
| end the session right away | Ctrl+Alt+Backspace | Ctrl+Alt+Backspace |

In a game, F3, F4 and F11 are the game's. Sea Lion's function keys go to the window in front when it's full screen or an X11 program (Minecraft, Wine and Steam games); Ctrl+Up still opens all windows there.

Screenshots are saved to the desktop and also copied, so you can paste them right away. The screenshot keys need `grim`, `slurp` and `wl-clipboard`. If pressing them does nothing, one of those is probably missing.

The program switcher works like it does elsewhere. Hold Super, press Tab until the program you want is highlighted, then let go. Shift+Tab goes backwards, the arrow keys and the pointer work too, Escape closes it without switching, and a quick tap takes you back to the program you used last. With many programs open the icons get smaller so they all fit.

To pick one window of a program, for example one of several browser windows, press Down while its icon is highlighted. Its windows appear in a row below, the most recently used first. Tab, Shift+Tab or the arrow keys move between them, Up goes back to the programs, and letting go brings the highlighted window forward. For the program in front, which is the first icon (Shift+Tab gets back to it), its next window is highlighted, since you're in its front one already.

## Touchpad

| Gesture | What it does |
|---|---|
| three fingers up | all windows side by side |
| four fingers together | all programs |
| four fingers apart | show the desktop |
| three fingers left or right | the next desktop |

On `sea-lion`, tapping doesn't click and scrolling is "natural". You can change both in Settings, Trackpad. If a gesture fires too easily, or not at all, tweak `swipe_distance` and `pinch_change` under `[gestures]` in the config.

## Windows

- Drag a window by its title bar to the left or right edge of the screen and it fills that half. Drag it into a corner for a quarter, or to the top for the whole screen. Drag it away again and it goes back to its old size.
- Super with the arrow keys works step by step: Left puts a window on the left half, then Up moves it to the top-left quarter.
- When two tiled windows sit side by side, they share the edge between them. Drag that edge and one grows while the other shrinks.
- Hold Super and drag anywhere on a window to move it. Use the right mouse button instead to resize it.
- Double-click a title bar to make the window fill the screen. Double-click again to go back.

You can change all of this in Settings, Windows, or under `[window]` in the config.

## Several desktops

Open the window overview. Your desktops are along the top. To add one, move the pointer to the top right corner and click the tile with the plus. Click a desktop to go there.

To move a window to another desktop, drag its picture onto that desktop. You can also drag the window itself to the side of the screen and hold it there for a moment.

To remove a desktop, click its round button. Its windows move to the desktop before it.

## The desktop and the dock

- Whatever's in your Desktop folder shows up on the desktop. Put the icons wherever you like. "Clean Up" / "Tidy Up" in the right-click menu lines them up on the grid again.
- **Mounted volumes:** Hard disks, external disks, CDs/DVDs/iPods, and connected servers can be shown right on the desktop alongside your files. Toggle each category live from **Finder Settings → General** or **Settings → Desktop**. Volumes reuse custom drive labels from Finder, open in Finder on double-click, and offer safe **Open** / **Eject** context menus (never Trash or Rename).
- **Widgets & icons share the desktop:** Auto-placed icons, drag-and-drop, and **Tidy Up** automatically route around desktop widgets, and icons covered by a moved widget reflow to the nearest free grid slot so nothing hides behind a widget.
- Drag a tile along the dock to move it, or pull it up and out to remove it. To keep a file or folder in the dock, drag it there from the file manager.
- Drag files onto the Trash in the dock to throw them away. Right-click the Trash to empty it.
- The dock can hide until you move the pointer to the bottom edge of the screen. Turn that on in Settings, Dock.
- A minimised window waits at the end of the dock as a small picture of itself. Click it to bring the window back.

![Mavernix desktop with widgets, mounted volumes, and Dock](images/desktop-golden-gate.jpg)

## Control Center, Notification Center & Desktop Widgets

- **Control Center:** Click the Control Center icon at the right end of the panel for a bento layout with quick toggles and subviews (Wi-Fi, Bluetooth, Sound, Display, Do Not Disturb, and more).
- **Notification Center:** Shows missed notifications alongside the Today view widgets.
- **Desktop Widgets:** 17 native widgets can be added from the Widget Gallery: Calendar, Clock, Contacts, Find My (cached OpenStreetMap tiles), Home Assistant, News, Now Playing, Photos, Podcasts, Reminders, Screen Time, Sticky Note, Stocks, Storage, System Monitor, Tips, and Weather.

| | |
|---|---|
| ![Notification Center and Today widgets](images/notification-center.jpg)<br><sub>Notification Center with Today view widgets</sub> | ![App Grid](images/app-grid.jpg)<br><sub>App Grid / Launchpad</sub> |

![Window Overview / Mission Control](images/window-overview.jpg)

## Spotlight, Quick Look & Window Persistence

- **Spotlight:** Click the magnifying glass in the panel or press Super+Space to search apps, files, System Settings panes, and inline calculator expressions.
- **Quick Look:** Preview desktop files and Finder items instantly without opening the full app.
- **Window Persistence:** Native Qt 6 apps remember their dimensions and positions, and the `window-memory` Wayfire plugin remembers per-app top-level positions across launches.

## Native Apps

Mavernix ships 11 era-themed Qt 6 apps that adapt to every desktop look:

- **Finder (`mavernix-finder`):** Icon, List, and Miller Column views, drag-and-drop, Favorites & tier-sorted Locations, tags, Quick Look, Get Info, thumbnails, recursive search, Trash, and archives.
- **Notes (`mavernix-notes`):** Three-column Markdown editor, rich formatting, checklists, tables, inline Math Notes, attachments, image markup, PDF viewer, audio recording/transcription, OCR search, Google Keep Takeout ZIP import, Google Drive / OneDrive sync, and encrypted locked notes.
- **Calendar (`mavernix-calendar`):** Day, Week, Month, and Year views, recurrence, `.ics` import/export, alerts, and Google / Microsoft Graph sync.
- **Reminders (`mavernix-reminders`):** Lists, smart lists, subtasks, due dates, priorities, alerts, and Google Tasks / Microsoft To Do sync.
- **Contacts (`mavernix-contacts`):** Card editor, groups/folders, smart lists, duplicate merge, vCard import/export, photos, and Google People / Microsoft Graph sync.
- **News (`mavernix-news`):** Open multi-country RSS/Atom news aggregator (NZ, AU, CA, UK, IE, International), Reader Mode, offline saved stories, OPML import/export, Sports hub, and Audio briefings.
- **App Store (`mavernix-app-store`):** Frontend for Arch repo/AUR packages, Flatpak apps, the ArtCraft Suite OCI Flatpak remote, and Mavernix GitHub app bundles & extensions.
- **Setup Assistant (`mavernix-setup`):** First-login setup flow and account bootstrapper.

## Themes, Eras & the Theme Installer

Mavernix includes **20 built-in theme definitions** spanning classic OS X through modern Liquid Glass (`cheetah`, `tiger`, `tiger-metal`, `snow-leopard`, `mountain-lion`, light/dark `yosemite`, `big-sur`, `monterey`, `sonoma`, `sequoia`, `tahoe`, `golden-gate`, plus `plain`).

For full Apple artwork, the **Theme Installer** (`mavernix-theme-installer`) builds classic and modern looks locally inside a `bubblewrap` sandbox from an OS X / macOS installer you already own: OS X 10.9 Mavericks (`sea-lion`), 10.10 Yosemite, 10.11 El Capitan, macOS 10.12 Sierra, 10.13 High Sierra, 10.14 Mojave, and 10.15 Catalina. The result contains Apple's artwork, so please keep it to yourself and don't share it.

These Mavericks installers work for Sea Lion:

| OS X | Build | What to give the Theme Installer |
|---|---|---|
| 10.9.5 | 13F34 | `Install OS X Mavericks.app`, the `InstallESD.dmg` inside it, or a disk image (`.dmg`, `.iso`) made from either |
| 10.9 to 10.9.4 | | These should work too. The artwork files Sea Lion uses are the same as in 10.9.5, at least in 10.9 (13A603). Nobody has tried Apple's own installers for these versions yet. |

Modified installers, such as the ones from hackintosh distributions, won't be accepted.

1. Open the Theme Installer. After your first login its icon is on the desktop. You can delete that icon if you like, since the Theme Installer is in the app grid too.
2. Drop the installer onto its icon or into its window, or pick it there. If the installer's artwork files don't match 10.9.5's, it's turned away. If only some pictures or sounds are different, the theme is built with them as they are, and the window tells you how many.
3. Wait a few minutes. While it runs, the import needs about 4.5 GB of free space. The window shows each step and how far along it is.
4. When it's done, click "Use Sea Lion" to switch to the Sea Lion desktop. Later on, you can switch back and forth in Settings, Theme.

The import needs a few tools. If one is missing, the Theme Installer tells you which: `7zip`, `cpio`, `bzip2`, `libicns`, `ffmpeg`, `poppler` and `python-pillow`. Two more are worth having. With `bubblewrap` installed, it reads the installer in a sandbox with no network access. With `lbzip2`, it unpacks on all your processor cores, which is several times faster.

The themes are saved in `~/.local/share/mavernix/themes/`. Importing again replaces them.

## Settings

The Settings window has 27 panes and adapts its layout to the active era (classic icon grid, Big Sur/Monterey hybrid, Ventura–Sequoia sidebar, and Golden Gate Liquid Glass cards). To jump straight to a pane, type its name into the search field.

Beyond dock, displays, sound, Bluetooth, mouse/trackpad, keyboard layouts/shortcuts, default apps, energy saving, windows, workspaces, and icon packs, Settings also includes **Internet Accounts** (Google & Microsoft OAuth 2.0), **Software Update** (Arch repo/AUR split, Flatpak, and firmware updates), **Desktop & Dynamic Wallpapers** (solar/clock schedule, `.heic` import, 6K gallery), and **Users & Groups** (user management and Howdy face recognition GUI). Changes apply right away.

Anything that isn't in Settings is in the desktop's config. See [configuration](configuration.md).

## If something goes wrong

- **Nothing reacts:** press Ctrl+Alt+Backspace to end the session.
- **The screen is locked and won't take your password:** press Ctrl+Alt+F3 to get a text console and log in there. Then either run `loginctl unlock-session` with the session's number (`loginctl` lists it), or run `pkill wayfire` to end the desktop.
- **The panel or the dock is gone:** give it a few seconds, they restart on their own. If they keep failing, a notice tells you.
- **The desktop won't start at all:** a notice tells you why, and a key takes you back to the login screen.
- **Logs:** `$XDG_RUNTIME_DIR/mavernix/session.log` has the compositor's log. `login.log` next to it has the shell and everything started at login. Please include the end of both when you report a bug. The last session's are next to them as `previous-session.log` and `previous-login.log`, and the end of each session's logs goes to the journal too: `journalctl --user -t mavernix-session` (switch it off with `[session] note_session_ends = false`).
- **A program closed by itself:** `journalctl --user -t mavernix-compositor` has a line for each program with a window that went away. It says whether the program closed its connection (it quit, crashed or was killed) or the compositor cut it off, how many windows were still open, and the error the compositor sent it, if any. `[session] note_closed_programs = false` turns these lines off.
- **How a program ended:** programs started from the Dock, the app grid and the search run as their own systemd services. `journalctl --user -t mavernix-programs` says when each started and whether it quit, ended with an error, was ended by a signal or crashed. `journalctl --user -u 'app-mavernix-*'` has what the programs wrote themselves, at most 100 lines every 30 seconds each. `[session] note_program_ends = false` starts them as before, without the lines.

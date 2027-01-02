"""Does what has to happen once when a session has come up.

    python at_login.py SHELL-SETTINGS.json

Run by the compositor once it is up. Opens KDE's wallet with the login,
tells on-demand services (D-Bus, systemd) about the session's display and
settings (after-session takes them back later), starts the config's and the
user's autostart programs, places [desktop_files] place_once launchers once
per user, and lets the Theme Installer offer a new import of a look when this
version brings it something. Does nothing when nested in another desktop.
"""

import json
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys

from paths import LIBRARY_DIR

ENVIRONMENT_FOR_SERVICES = ["WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP", "XDG_SESSION_TYPE"]

# Taken back out after the session (after-session). Without the look's names
# and XDG_DATA_DIRS (the theme's icons and pointers, the toolkit themes) a
# program started on demand, such as the file manager, gets the stock look.
# configure-desktop updates the look's names on a switch.
SESSION_SETTINGS_FOR_SERVICES = ["XDG_CONFIG_DIRS", "XDG_DATA_DIRS", "DCONF_PROFILE", "XCURSOR_PATH",
                                 "GTK_THEME", "GTK_MODULES", "QT_STYLE_OVERRIDE", "QT_QPA_SYSTEM_ICON_THEME",
                                 "XCURSOR_THEME", "XCURSOR_SIZE"]

# File managers that stay running as services between windows (Thunar's
# daemon, Nautilus): one started before the session keeps its look and finds
# none of the theme's icons. They come back on demand.
EARLY_FILE_MANAGER_SERVICES = ["thunar.service", "dbus-*-org.xfce.Thunar@*.service",
                               "dbus-*-org.gnome.Nautilus@*.service"]

# Sends the login to the wallet that KDE's PAM module started. Run here, not
# via dex, because programs started earlier would hit a still-closed wallet.
# Arch keeps it in /usr/lib, Fedora in /usr/libexec.
WALLET_LOGIN_HELPERS = ["/usr/lib/pam_kwallet_init", "/usr/libexec/pam_kwallet_init"]

# The autostart helper: dex on Arch, dex-autostart on Fedora.
DEX_NAMES = ["dex", "dex-autostart"]

# Says which imported looks a new import would bring something to.
THEME_IMPORT_BACKEND = LIBRARY_DIR / "theme-installer" / "import_theme.py"

PORTAL_SERVICE = "xdg-desktop-portal.service"
PORTAL_HELPERS = ["xdg-desktop-portal-gtk.service", "xdg-desktop-portal-wlr.service"]

def say(message):
    print(f"at_login: {message}", file=sys.stderr)


def ensure_secret_service():
    """Starts a Secret Service provider (org.freedesktop.secrets) if none is running.

    KDE Frameworks 6 provides org.freedesktop.secrets via ksecretd, whose D-Bus
    activation file is org.kde.secretservicecompat.service rather than
    org.freedesktop.secrets.service.
    """
    busctl = shutil.which("busctl")
    if busctl:
        status = subprocess.run([busctl, "--user", "status", "org.freedesktop.secrets"],
                                capture_output=True, text=True)
        if status.returncode == 0:
            return "already-running"
        for service in ("org.freedesktop.secrets", "org.kde.secretservicecompat"):
            res = subprocess.run(
                [busctl, "--user", "call", "org.freedesktop.DBus", "/org/freedesktop/DBus",
                 "org.freedesktop.DBus", "StartServiceByName", "su", service, "0"],
                capture_output=True, text=True)
            if res.returncode == 0:
                return service

    if shutil.which("ksecretd"):
        start(["ksecretd"])
        return "ksecretd"
    if shutil.which("gnome-keyring-daemon"):
        start(["gnome-keyring-daemon", "--start", "--components=secrets"])
        return "gnome-keyring-daemon"
    if shutil.which("kwalletd6"):
        start(["kwalletd6"])
        return "kwalletd6"

    say("no Secret Service provider (ksecretd, gnome-keyring-daemon, or kwalletd6) is installed")
    return None


def hand_login_to_wallet():
    if not os.environ.get("PAM_KWALLET5_LOGIN"):
        return
    helper = next((path for path in WALLET_LOGIN_HELPERS if os.access(path, os.X_OK)), None)
    if helper is None:
        say("the login screen opened KDE's wallet socket, but pam_kwallet_init is missing; "
            "the wallet will ask for the password")
        return
    result = subprocess.run([helper], capture_output=True, text=True)
    if result.returncode != 0:
        say(f"could not hand the login to KDE's wallet: {result.stderr.strip()}")


def services_environment():
    """systemd's user environment as a dict; empty without a user manager."""
    result = subprocess.run(["systemctl", "--user", "show-environment"], capture_output=True, text=True)
    if result.returncode != 0:
        return {}
    environment = {}
    for line in result.stdout.splitlines():
        name, _, value = line.partition("=")
        environment[name] = value
    return environment


def arrange_taking_settings_back(config, state_dir):
    """Starts after-session with the values the services had before. With
    [session] note_session_ends, it also hands the end of the session's logs
    to the journal once the session is over."""
    before = services_environment()
    settings = []
    for name in SESSION_SETTINGS_FOR_SERVICES:
        # A value naming our state folder or toolkit theme is left over from
        # a crashed session.
        value = before.get(name)
        if value is None or "/mavernix/" in value or value.startswith("DesktopTheme"):
            settings.append(name)
        else:
            settings.append(f"{name}={value}")
    compositor = os.environ.get("DESKTOP_SESSION_PID")
    if not compositor:
        say("DESKTOP_SESSION_PID is not set; this session's settings will stay with the services after it")
        return False
    script = os.path.join(os.path.dirname(os.path.abspath(__file__)), "after-session")
    logs = []
    if config.get("session", {}).get("note_session_ends", True):
        logs = [f"--setenv=DESKTOP_STATE_DIR={state_dir}"]
    result = subprocess.run(
        ["systemd-run", "--user", "--collect", "--quiet",
         "--unit", f"mavernix-after-{compositor}",
         "--description", "Takes the desktop session's settings back out after it",
         *logs, script, compositor] + settings,
        capture_output=True, text=True)
    if result.returncode != 0:
        say(f"could not arrange taking this session's settings back out: {result.stderr.strip()}")
        return False
    return True


def tell_services(config, state_dir):
    names = [name for name in ENVIRONMENT_FOR_SERVICES if name in os.environ]
    if shutil.which("dbus-update-activation-environment") is None:
        say("dbus-update-activation-environment is not installed; services started on demand "
            "will not find this session's display")
        return
    command = ["dbus-update-activation-environment"]
    # The session's settings go out only where they can be taken back:
    # through systemd.
    runtime_directory = os.environ.get("XDG_RUNTIME_DIR", "")
    if os.path.exists(os.path.join(runtime_directory, "systemd", "private")):
        command.append("--systemd")
        if arrange_taking_settings_back(config, state_dir):
            names += [name for name in SESSION_SETTINGS_FOR_SERVICES if name in os.environ]
    result = subprocess.run(command + names, capture_output=True, text=True)
    if result.returncode != 0:
        say(f"could not tell services about the session: {result.stderr.strip()}")
        return
    if "--systemd" in command:
        restart_early_portals()
        stop_early_kde_service()
        stop_early_file_managers()


def restart_early_portals():
    """Restarts portal services that came up before the environment was set.

    A portal activated early keeps an environment without WAYLAND_DISPLAY or
    XDG_CURRENT_DESKTOP, so it offers no ScreenCast, and the GTK helper hits
    systemd's start limit.
    """
    # try-restart touches only running services, starting nothing unasked.
    subprocess.run(["systemctl", "--user", "reset-failed"] + PORTAL_HELPERS,
                   capture_output=True)
    result = subprocess.run(["systemctl", "--user", "try-restart", PORTAL_SERVICE] + PORTAL_HELPERS,
                            capture_output=True, text=True)
    if result.returncode != 0:
        say(f"could not restart the portal services: {result.stderr.strip()}")


def stop_early_kde_service():
    """Stops a kded6 started before the environment was set, so it would
    miss the session's kded6rc. It is D-Bus activated and comes back on demand.
    """
    subprocess.run(["systemctl", "--user", "stop", "dbus-*-org.kde.kded6@*.service"],
                   capture_output=True)


def stop_early_file_managers():
    """Stops file managers kept running from before the session (see
    EARLY_FILE_MANAGER_SERVICES). At login none has a window of this session."""
    subprocess.run(["systemctl", "--user", "stop"] + EARLY_FILE_MANAGER_SERVICES, capture_output=True)


def start(command):
    """Starts a program on its own, not waiting for it."""
    subprocess.Popen(command, stdin=subprocess.DEVNULL, start_new_session=True)


def start_listed_programs(config):
    for command in config.get("session", {}).get("autostart", []):
        if shutil.which(command[0]) is None:
            # Not an error: not every machine has every listed program.
            say(f"not starting {command[0]}: it is not installed")
            continue
        start(command)


_DROPPED_EXEC_CODES = {"%f", "%F", "%u", "%U", "%d", "%D", "%n", "%N", "%v", "%m"}


def _parse_desktop_entry(path):
    """Parse [Desktop Entry] key/value pairs from a .desktop file."""
    entry = {}
    in_section = False
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            for raw_line in f:
                line = raw_line.strip()
                if not line or line.startswith("#"):
                    continue
                if line.startswith("[") and line.endswith("]"):
                    if in_section:
                        break
                    in_section = (line == "[Desktop Entry]")
                    continue
                if not in_section or "=" not in line:
                    continue
                key, value = line.split("=", 1)
                key = key.strip()
                if key and key not in entry:
                    entry[key] = value.strip()
    except OSError:
        return {}
    return entry


def _expand_desktop_exec(exec_value, entry, path):
    """Split an Exec line and expand/drop XDG Desktop Entry field codes."""
    if not exec_value:
        return []
    try:
        tokens = shlex.split(exec_value)
    except ValueError:
        return []
    out = []
    for tok in tokens:
        if tok in _DROPPED_EXEC_CODES:
            continue
        if tok == "%c":
            name = entry.get("Name", "")
            if name:
                out.append(name)
            continue
        if tok == "%k":
            out.append(str(path))
            continue
        if tok == "%i":
            icon = entry.get("Icon", "")
            if icon:
                out.extend(["--icon", icon])
            continue
        if "%%" in tok or any(code in tok for code in ("%c", "%k", "%f", "%F", "%u", "%U", "%d", "%D", "%n", "%N", "%v", "%m")):
            tok = tok.replace("%%", "\x00")
            tok = tok.replace("%c", entry.get("Name", ""))
            tok = tok.replace("%k", str(path))
            for code in _DROPPED_EXEC_CODES:
                tok = tok.replace(code, "")
            tok = tok.replace("\x00", "%")
            if tok:
                out.append(tok)
            continue
        out.append(tok)
    return out


def discover_xdg_autostart_entries(desktop=None, config_home=None, config_dirs=None):
    """Return list of (argv, cwd, filename) for XDG autostart entries matching desktop."""
    if desktop is None:
        desktop = os.environ.get("XDG_CURRENT_DESKTOP", "")
    desktop_tokens = [t for t in desktop.split(":") if t]

    if config_home is None:
        config_home = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    if config_dirs is None:
        raw_dirs = os.environ.get("XDG_CONFIG_DIRS") or "/etc/xdg"
        config_dirs = [d for d in raw_dirs.split(":") if d]

    folders = [pathlib.Path(config_home) / "autostart"]
    folders.extend(pathlib.Path(d) / "autostart" for d in config_dirs)

    seen = set()
    selected = []
    for folder in folders:
        if not folder.is_dir():
            continue
        try:
            items = sorted(folder.iterdir(), key=lambda p: p.name)
        except OSError:
            continue
        for file_path in items:
            if not file_path.is_file() or not file_path.name.endswith(".desktop"):
                continue
            if file_path.name in seen:
                continue
            seen.add(file_path.name)

            if file_path.name == "pam_kwallet_init.desktop":
                continue

            entry = _parse_desktop_entry(file_path)
            if not entry:
                continue
            entry_type = entry.get("Type", "")
            if entry_type and entry_type != "Application":
                continue
            if entry.get("Hidden", "").lower() == "true":
                continue
            if entry.get("X-GNOME-Autostart-enabled", "").lower() == "false":
                continue

            only_in = [x.strip() for x in entry.get("OnlyShowIn", "").split(";") if x.strip()]
            if only_in and not any(t in only_in for t in desktop_tokens):
                continue
            not_in = [x.strip() for x in entry.get("NotShowIn", "").split(";") if x.strip()]
            if any(t in not_in for t in desktop_tokens):
                continue

            try_exec = entry.get("TryExec", "")
            if try_exec:
                if os.path.isabs(try_exec):
                    if not os.access(try_exec, os.X_OK):
                        continue
                elif shutil.which(try_exec) is None:
                    continue

            argv = _expand_desktop_exec(entry.get("Exec", ""), entry, file_path)
            if not argv:
                continue
            prog = argv[0]
            if os.path.isabs(prog):
                if not os.access(prog, os.X_OK):
                    continue
            elif shutil.which(prog) is None:
                continue

            work_dir = entry.get("Path", "")
            cwd = work_dir if work_dir and os.path.isdir(work_dir) else None
            selected.append((argv, cwd, file_path.name))

    selected.sort(key=lambda item: item[2])
    return selected


def run_xdg_autostart(desktop=None):
    """Launch discovered XDG autostart entries without requiring external dex."""
    started = []
    for argv, cwd, name in discover_xdg_autostart_entries(desktop=desktop):
        try:
            subprocess.Popen(argv, cwd=cwd, stdin=subprocess.DEVNULL, start_new_session=True)
            started.append(name)
        except OSError as exc:
            say(f"could not start autostart entry {name}: {exc}")
    return started


def start_users_programs():
    desktop = os.environ.get("XDG_CURRENT_DESKTOP", "")
    dex = next((name for name in DEX_NAMES if shutil.which(name)), None)
    if dex is not None:
        # Honours OnlyShowIn/NotShowIn.
        start([dex, "--autostart", "--environment", desktop])
        return
    run_xdg_autostart(desktop)


def placed_launchers_path():
    """Lists the launchers placed on the user's desktop so far."""
    config_home = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    return os.path.join(config_home, "mavernix", "placed-on-desktop")


def place_launchers_once(config, settings_path):
    """Copies each [desktop_files] place_once entry to the desktop, once ever."""
    wished = config.get("desktop_files", {}).get("place_once", [])
    if not wished:
        return
    record = placed_launchers_path()
    try:
        with open(record) as file:
            placed = set(file.read().split())
    except FileNotFoundError:
        placed = set()

    desktop = os.path.expanduser(config.get("desktop_files", {}).get("folder", "~/Desktop"))
    # The session writes its programs' entries beside the settings file.
    entries = os.path.join(os.path.dirname(settings_path), "share", "applications")
    for program in wished:
        if program in placed:
            continue
        if not isinstance(program, str) or "/" in program or "\\" in program or ".." in program or not program:
            say(f"refusing unsafe launcher program name {program!r}")
            continue
        entry = os.path.join(entries, f"{program}.desktop")
        if not os.path.isfile(entry):
            say(f"no desktop entry for {program}, so no launcher is put on the desktop")
            continue
        name = program
        with open(entry) as file:
            for line in file:
                if line.startswith("Name="):
                    name = line[len("Name="):].strip()
                    break
        name = name.replace("/", "-").replace("\\", "-").replace("\0", "").strip()
        if not name or name in (".", ".."):
            name = program
        os.makedirs(desktop, exist_ok=True)
        launcher = os.path.join(desktop, f"{name}.desktop")
        if os.path.islink(launcher) or os.path.realpath(os.path.dirname(launcher)) != os.path.realpath(desktop):
            say(f"refusing unsafe desktop launcher destination {launcher!r}")
            continue
        shutil.copyfile(entry, launcher)
        # Executable, so the desktop treats it as a trusted launcher.
        os.chmod(launcher, 0o755)
        placed.add(program)
        say(f"put a launcher for {program} on the desktop")

    os.makedirs(os.path.dirname(record), exist_ok=True)
    with open(record, "w") as file:
        file.write("\n".join(sorted(placed)) + "\n")


def setup_complete_path():
    config_home = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    return os.path.join(config_home, "mavernix", "setup-complete")


def launch_setup_assistant_if_needed():
    if os.path.isfile(setup_complete_path()):
        return
    if shutil.which("mavernix-setup") is None:
        say("setup assistant is not on the PATH; skipping first-login onboarding")
        return
    start(["mavernix-setup"])


def offer_new_theme_imports():
    """Opens the Theme Installer's list of what a new import would bring,
    when an imported look is older than this version and the user has not
    put that off. The Theme Installer itself shows it, so it can import."""
    if not THEME_IMPORT_BACKEND.is_file():
        return
    result = subprocess.run([sys.executable, str(THEME_IMPORT_BACKEND), "news"], capture_output=True, text=True)
    if result.returncode != 0:
        say(f"could not ask the Theme Installer what is new: {result.stderr.strip()}")
        return
    try:
        looks = json.loads(result.stdout)
    except ValueError:
        say(f"the Theme Installer's answer about what is new was not JSON: {result.stdout.strip()}")
        return
    if not looks:
        return
    if shutil.which("mavernix-theme-installer") is None:
        say("a new import of a look would bring something, but mavernix-theme-installer is not on the PATH")
        return
    start(["mavernix-theme-installer", "--whats-new"])


SAFE_APP_ID_RE = re.compile(r"^[A-Za-z0-9._-]+$")


def reopen_saved_windows():
    """Relaunches applications saved when the user agreed to Reopen Windows."""
    state_home = os.environ.get("XDG_STATE_HOME") or str(pathlib.Path.home() / ".local" / "state")
    manifest = pathlib.Path(state_home) / "mavernix" / "reopen-apps.json"
    if not manifest.is_file():
        return []
    try:
        data = json.loads(manifest.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        manifest.unlink(missing_ok=True)
        return []
    manifest.unlink(missing_ok=True)
    apps = data.get("apps", []) if isinstance(data, dict) else []
    launched = []
    gtk_launch = shutil.which("gtk-launch")
    for app_id in apps:
        if not isinstance(app_id, str) or not SAFE_APP_ID_RE.fullmatch(app_id) or app_id in (".", ".."):
            continue
        if gtk_launch:
            start([gtk_launch, app_id])
            launched.append(app_id)
        elif shutil.which(app_id):
            start([app_id])
            launched.append(app_id)
    return launched


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if os.environ.get("DESKTOP_NESTED"):
        say("this desktop runs inside another one; leaving services and login programs alone")
        return

    with open(sys.argv[1]) as file:
        config = json.load(file)["config"]

    place_launchers_once(config, sys.argv[1])

    hand_login_to_wallet()
    tell_services(config, os.path.dirname(os.path.abspath(sys.argv[1])))
    ensure_secret_service()
    start_listed_programs(config)
    if config.get("session", {}).get("users_autostart", True):
        start_users_programs()
    launch_setup_assistant_if_needed()
    reopen_saved_windows()
    offer_new_theme_imports()


if __name__ == "__main__":
    main()

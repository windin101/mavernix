"""The session's decisions at login (src/session): for each shipped desktop
config, the compositor's settings and the shell's are written without error and
name the right theme; the desktop that starts when none is named is the right
one; and themes are held to the format and may build on one another.

Run by `meson test`, which says where the sources are (tests/meson.build).
"""

import configparser
import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import tomllib
import unittest
import unittest.mock
from pathlib import Path

SESSION_SOURCE_DIR = Path(os.environ["SESSION_SOURCE_DIR"])
CONFIG_DIR = Path(os.environ["CONFIG_SOURCE_DIR"])
THEMES_DIR = Path(os.environ["THEMES_SOURCE_DIR"])
THEME_DOCS_DIR = Path(os.environ["THEME_DOCS_DIR"])
LOOKS_DIR = Path(os.environ["LOOKS_SOURCE_DIR"])

# The desktops whose themes are shipped.
DESKTOPS = ["plain"]


class SessionTestCase(unittest.TestCase):
    """Runs the session's scripts as if the desktop were installed, from the
    sources: a paths module of its own points at the shipped configs and
    themes, and a home of its own keeps the user's files out of it."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        folder = Path(self.folder.name)
        # Run from inside a desktop session, the scripts would ask its compositor about its screens.
        without_compositor = unittest.mock.patch.dict(os.environ)
        without_compositor.start()
        self.addCleanup(without_compositor.stop)
        os.environ.pop("WAYFIRE_SOCKET", None)

        # The installed data folder, made of the sources' configs and themes.
        data = folder / "share" / "mavernix"
        data.mkdir(parents=True)
        (data / "config").symlink_to(CONFIG_DIR)
        (data / "themes").symlink_to(THEMES_DIR)
        subprocess.run([sys.executable, str(SESSION_SOURCE_DIR / "check_theme.py"), "--collect",
                        str(THEME_DOCS_DIR), str(data / "theme-keys.json")], check=True)
        paths = (SESSION_SOURCE_DIR / "paths.py.in").read_text()
        paths = paths.replace("@LIBRARY_DIR@", str(folder / "lib" / "mavernix"))
        paths = paths.replace("@DATA_DIR@", str(data))
        (folder / "paths.py").write_text(paths)

        self.home = folder / "home"
        self.environment = {
            **os.environ,
            "HOME": str(self.home),
            "XDG_CONFIG_HOME": str(self.home / ".config"),
            "XDG_DATA_HOME": str(self.home / ".local" / "share"),
            "PYTHONPATH": str(folder),
        }

    def tearDown(self):
        self.folder.cleanup()

    def run_script(self, script, *arguments, may_fail=False):
        result = subprocess.run([sys.executable, str(SESSION_SOURCE_DIR / script), *map(str, arguments)],
                                env=self.environment, capture_output=True, text=True)
        if may_fail:
            return result
        self.assertEqual(result.returncode, 0, f"{script} failed:\n{result.stderr}")
        return result.stdout

    def user_theme(self, name, text):
        """A theme of the user's own, with theme.toml holding `text`."""
        folder = self.home / ".local" / "share" / "mavernix" / "themes" / name
        folder.mkdir(parents=True)
        (folder / "theme.toml").write_text(text)
        return folder


class TestWrittenSettings(SessionTestCase):
    def test_compositor_settings(self):
        for desktop in DESKTOPS:
            with self.subTest(desktop=desktop):
                written = self.home / f"{desktop}.ini"
                self.run_script("make_wayfire_config.py", CONFIG_DIR / f"{desktop}.toml", written)
                settings = configparser.ConfigParser(interpolation=None, strict=False)
                settings.read(written)
                self.assertIn("themed-decoration", settings["core"]["plugins"].split())
                self.assertEqual(Path(settings["themed-decoration"]["theme"]).name, desktop)

    def test_the_users_own_wayfire_settings_come_last(self):
        own = self.home / ".config" / "mavernix" / "wayfire.ini"
        own.parent.mkdir(parents=True)
        own.write_text("[workarounds]\ndisable_primary_selection = true\n")
        written = self.home / "plain.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "plain.toml", written)
        text = written.read_text()
        self.assertIn("disable_primary_selection = false", text)
        self.assertTrue(text.rstrip().endswith("disable_primary_selection = true"))

    def test_the_users_own_plugins_are_added_to_the_list(self):
        own = self.home / ".config" / "mavernix" / "wayfire.ini"
        own.parent.mkdir(parents=True)
        own.write_text("[core]\nplugins = oswitch move\n\n[oswitch]\nnext_output_with_win = <shift> <super> KEY_RIGHT\n")
        written = self.home / "plain.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "plain.toml", written)
        settings = configparser.ConfigParser(interpolation=None, strict=False)
        settings.read(written)
        plugins = settings["core"]["plugins"].split()
        self.assertIn("themed-decoration", plugins)
        self.assertIn("oswitch", plugins)
        self.assertEqual(plugins.count("move"), 1)
        self.assertEqual(written.read_text().count("plugins ="), 1)
        self.assertEqual(settings["oswitch"]["next_output_with_win"], "<shift> <super> KEY_RIGHT")

    def test_closed_programs_are_noted_unless_switched_off(self):
        for note in (True, False):
            with self.subTest(note=note):
                text = (CONFIG_DIR / "plain.toml").read_text()
                self.home.mkdir(parents=True, exist_ok=True)
                desktop = self.home / "plain.toml"
                desktop.write_text(text.replace("note_closed_programs = true",
                                                f"note_closed_programs = {str(note).lower()}"))
                written = self.home / "plain.ini"
                self.run_script("make_wayfire_config.py", desktop, written)
                settings = configparser.ConfigParser(interpolation=None, strict=False)
                settings.read(written)
                self.assertEqual("closed-programs" in settings["core"]["plugins"].split(), note)

    def test_shell_settings(self):
        for desktop in DESKTOPS:
            with self.subTest(desktop=desktop):
                written = self.home / f"{desktop}.json"
                self.run_script("make_shell_config.py", CONFIG_DIR / f"{desktop}.toml", written)
                settings = json.loads(written.read_text())
                self.assertEqual(settings["desktop"], desktop)
                self.assertEqual(Path(settings["theme_directory"]).name, desktop)
                self.assertIn("window", settings["theme"])

    def test_a_half_installed_extension_is_not_taken_for_one(self):
        folder = self.home / ".config" / "mavernix" / "extensions"
        for name in ("echo", ".echo-old"):
            (folder / name).mkdir(parents=True)
            (folder / name / "extension.toml").write_text('title = "Echo"\n')
        written = self.home / "plain.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "plain.toml", written)
        self.assertEqual(list(json.loads(written.read_text())["extensions"]), ["echo"])


class TestRefreshedExtensions(SessionTestCase):
    """An extension installed while the desktop runs (refresh_extensions.py)."""

    def setUp(self):
        super().setUp()
        self.settings_file = self.home / "state" / "shell.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "plain.toml", self.settings_file)
        self.settings = json.loads(self.settings_file.read_text())

        # A shell of its own, which notes what it is asked and whether the
        # list was written by then.
        shell_bin = Path(self.folder.name) / "bin"
        shell_bin.mkdir()
        self.asked_shell = Path(self.folder.name) / "asked-shell"
        shell = shell_bin / "qs"
        shell.write_text(f"""#!/bin/sh
listed=no; [ -f {self.settings["extensions_file"]} ] && listed=yes
echo "$* (list written: $listed)" >> {self.asked_shell}
""")
        shell.chmod(0o755)
        self.environment["PATH"] = f"{shell_bin}:{self.environment['PATH']}"

    def add_extension(self, name):
        folder = self.home / ".config" / "mavernix" / "extensions" / name
        folder.mkdir(parents=True)
        (folder / "extension.toml").write_text(f'title = "{name}"\n')

    def found(self):
        return list(json.loads(Path(self.settings["extensions_file"]).read_text())["extensions"])

    def asked(self):
        """What the shell was asked, one line for each time, without the shell's folder."""
        if not self.asked_shell.exists():
            return []
        return [line.split(" ipc ", 1)[1] for line in self.asked_shell.read_text().splitlines()]

    def test_the_list_beside_the_settings_follows_the_folder(self):
        self.assertEqual(Path(self.settings["extensions_file"]), self.settings_file.with_name("extensions.json"))
        self.run_script("refresh_extensions.py", self.settings_file)
        self.assertEqual(self.found(), [])
        self.add_extension("echo")
        self.run_script("refresh_extensions.py", self.settings_file)
        self.assertEqual(self.found(), ["echo"])
        self.assertEqual(self.asked(), [])

    def test_an_update_is_loaded_through_a_new_link(self):
        # The shell keeps code by its path; an update must come by a new one.
        def load_directory():
            self.run_script("refresh_extensions.py", self.settings_file)
            found = json.loads(Path(self.settings["extensions_file"]).read_text())["extensions"]
            return Path(found["echo"]["load_directory"])

        self.add_extension("echo")
        folder = self.home / ".config" / "mavernix" / "extensions" / "echo"
        first = load_directory()
        self.assertEqual(first.resolve(), folder.resolve())
        self.assertEqual(load_directory(), first)

        # As the App Store updates it: a new folder swapped in.
        staged = folder.with_name(".echo-new")
        staged.mkdir()
        (staged / "extension.toml").write_text('title = "echo"\nversion = "2"\n')
        shutil.rmtree(folder)
        staged.rename(folder)
        second = load_directory()
        self.assertNotEqual(second, first)
        self.assertEqual(second.resolve(), folder.resolve())

        # As someone working on it: a file changed in place.
        manifest = folder / "extension.toml"
        manifest.write_text(manifest.read_text() + 'description = "longer"\n')
        os.utime(manifest, ns=(1, manifest.stat().st_mtime_ns + 1))
        self.assertNotIn(load_directory(), (first, second))

    def test_enable_asks_the_shell_once_the_list_is_written(self):
        self.add_extension("echo")
        self.run_script("refresh_extensions.py", self.settings_file, "--enable", "echo")
        self.assertEqual(self.asked(), ["call extensions switchOn echo (list written: yes)"])

    def test_the_users_choices_are_left_to_the_shell(self):
        self.add_extension("echo")
        self.run_script("refresh_extensions.py", self.settings_file, "--enable", "echo")
        self.assertFalse(Path(self.settings["user_choices_file"]).exists())

    def test_a_name_not_found_still_writes_the_list(self):
        self.add_extension("echo")
        result = self.run_script("refresh_extensions.py", self.settings_file, "--enable", "nothing", may_fail=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("no extension called nothing", result.stderr)
        self.assertEqual(self.found(), ["echo"])
        self.assertEqual(self.asked(), [])

    def test_a_shell_that_fails_is_reported(self):
        (Path(self.folder.name) / "bin" / "qs").write_text("#!/bin/sh\necho 'no shell running' >&2\nexit 1\n")
        self.add_extension("echo")
        result = self.run_script("refresh_extensions.py", self.settings_file, "--enable", "echo", may_fail=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("no shell running", result.stderr)
        self.assertEqual(self.found(), ["echo"])


class TestPickedDesktop(SessionTestCase):
    def picked(self):
        return self.run_script("pick_desktop.py").strip()

    def choose(self, name):
        chosen = self.home / ".config" / "mavernix" / "desktop"
        chosen.parent.mkdir(parents=True, exist_ok=True)
        chosen.write_text(name + "\n")

    def import_sea_lion(self):
        """What the Theme Installer leaves: Sea Lion's themes and its desktops.
        Any theme will do as the imported one; the plain theme is at hand."""
        data = self.home / ".local" / "share" / "mavernix"
        for theme in ("sea-lion-dark", "sea-lion"):
            shutil.copytree(THEMES_DIR / "plain", data / "themes" / theme)
        (data / "config").mkdir(parents=True)
        for desktop in ("sea-lion-dark", "sea-lion"):
            shutil.copyfile(LOOKS_DIR / "sea-lion" / f"{desktop}.toml", data / "config" / f"{desktop}.toml")

    def test_plain_before_anything_is_imported(self):
        self.assertEqual(self.picked(), "plain")

    def test_sea_lion_once_its_theme_is_imported(self):
        self.import_sea_lion()
        self.assertEqual(self.picked(), "sea-lion")

    def test_the_users_choice_comes_first(self):
        self.import_sea_lion()
        self.choose("plain")
        self.assertEqual(self.picked(), "plain")

    def test_the_schedule_picks_by_the_time_of_login(self):
        self.import_sea_lion()
        self.choose("sea-lion")
        choices = self.home / ".config" / "mavernix" / "plain.json"
        choices.write_text(json.dumps({"theme_schedule": TestThemeSchedule.SCHEDULE}))

        def at(hour):
            asked = ("import datetime, sys; sys.path.insert(1, sys.argv[1]); import pick_desktop; "
                     "print(pick_desktop.for_time_of_day('sea-lion', datetime.datetime(2026, 11, 7, int(sys.argv[2]))))")
            result = subprocess.run([sys.executable, "-c", asked, str(SESSION_SOURCE_DIR), str(hour)],
                                    env=self.environment, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            return result.stdout.strip()

        self.assertEqual(at(22), "sea-lion-dark")
        self.assertEqual(at(12), "sea-lion")
        # One keeping its choices in a file of its own would not see the
        # schedule and never switch back: passed over.
        shutil.copy(CONFIG_DIR / "plain.toml", self.home / ".local" / "share" / "mavernix" / "config" / "mine.toml")
        choices.write_text(json.dumps({"theme_schedule": {**TestThemeSchedule.SCHEDULE, "night": "mine"}}))
        self.assertEqual(at(22), "sea-lion")
        choices.write_text(json.dumps({"theme_schedule": TestThemeSchedule.SCHEDULE}))
        # A night desktop that cannot start is passed over.
        shutil.rmtree(self.home / ".local" / "share" / "mavernix" / "themes" / "sea-lion-dark")
        self.assertEqual(at(22), "sea-lion")

    def test_a_choice_whose_theme_is_missing_is_passed_over(self):
        self.choose("sea-lion")
        self.assertEqual(self.picked(), "plain")
        self.choose("no-such-desktop")
        self.assertEqual(self.picked(), "plain")


class TestThemeSchedule(unittest.TestCase):
    """theme_schedule.py: which desktop the clock wants."""

    SCHEDULE = {"enabled": True, "day": "sea-lion", "night": "sea-lion-dark",
                "night_from": "19:00", "day_from": "07:00"}

    def wanted(self, time, **changes):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        try:
            import theme_schedule
        finally:
            del sys.path[0]
        return theme_schedule.wanted_desktop({**self.SCHEDULE, **changes}, theme_schedule.minutes_of(time))

    def test_a_night_that_runs_past_midnight(self):
        self.assertEqual(self.wanted("06:59"), "sea-lion-dark")
        self.assertEqual(self.wanted("07:00"), "sea-lion")
        self.assertEqual(self.wanted("18:59"), "sea-lion")
        self.assertEqual(self.wanted("19:00"), "sea-lion-dark")
        self.assertEqual(self.wanted("00:00"), "sea-lion-dark")

    def test_a_night_within_one_day(self):
        self.assertEqual(self.wanted("01:00", night_from="00:30", day_from="06:00"), "sea-lion-dark")
        self.assertEqual(self.wanted("12:00", night_from="00:30", day_from="06:00"), "sea-lion")

    def test_off_or_unclear_wants_nothing(self):
        self.assertIsNone(self.wanted("22:00", enabled=False))
        self.assertIsNone(self.wanted("22:00", night=""))
        self.assertIsNone(self.wanted("22:00", night="sea-lion"))
        # As the shell: a time it can't read, or none between the two, turns it all off.
        for odd in ("7 pm", "19:0", "7:5", " 19:00", "+19:00", "24:00"):
            self.assertIsNone(self.wanted("22:00", night_from=odd), odd)
        self.assertIsNone(self.wanted("22:00", night_from="07:00"))
        self.assertEqual(self.wanted("22:00", night_from="7:30"), "sea-lion-dark")


class TestThemes(SessionTestCase):
    def check(self, theme_folder):
        return self.run_script("check_theme.py", theme_folder, may_fail=True)

    def test_plain_follows_the_format(self):
        result = self.check(THEMES_DIR / "plain")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_a_misspelt_key_is_named(self):
        folder = self.user_theme("misspelt", 'based_on = "plain"\n[menu]\nbackgrund = "#000000"\n')
        result = self.check(folder)
        self.assertEqual(result.returncode, 1)
        self.assertIn("menu.backgrund", result.stdout)

    def test_a_theme_built_on_another(self):
        folder = self.user_theme("darker", 'based_on = "plain"\n[menu]\nbackground = "#000000"\n'
                                 '[panel]\nbackground = { image = "images/panel.png" }\n')
        (folder / "images").mkdir()
        (folder / "images" / "trash-full.svg").write_text("<svg/>")
        config = self.home / "darker.toml"
        config.write_text((CONFIG_DIR / "plain.toml").read_text().replace('theme = "plain"', 'theme = "darker"'))

        written = self.home / "darker.json"
        self.run_script("make_shell_config.py", config, written)
        settings = json.loads(written.read_text())
        theme = settings["theme"]
        self.assertEqual(theme["menu"]["background"], "#000000")
        # A fill is taken whole: plain's colour does not stay beside the picture.
        self.assertEqual(theme["panel"]["background"], {"image": "images/panel.png"})
        self.assertIn("height", theme["panel"])

        joined = Path(settings["theme_directory"])
        self.assertEqual((joined / "images" / "trash-full.svg").read_text(), "<svg/>")
        self.assertTrue((joined / "images" / "app-grid.svg").is_file())

    def test_a_missing_icon_theme_is_replaced_by_an_installed_one(self):
        self.user_theme("odd-icons", 'based_on = "plain"\n[icons]\ntheme = "NoSuchIcons"\n')
        icons = self.home / "data-dir" / "icons" / "breeze"
        icons.mkdir(parents=True)
        (icons / "index.theme").write_text("[Icon Theme]\nName=Breeze\n")
        self.environment["XDG_DATA_DIRS"] = str(self.home / "data-dir")
        config = self.home / "odd-icons.toml"
        config.write_text((CONFIG_DIR / "plain.toml").read_text().replace('theme = "plain"', 'theme = "odd-icons"'))

        written = self.home / "odd-icons.json"
        self.run_script("make_shell_config.py", config, written)
        self.assertEqual(json.loads(written.read_text())["theme"]["icons"]["theme"], "breeze")

    def icon_themes_picked(self, picked):
        """The shell settings' icon themes on plain, for programs and for the
        shell itself, when the user picked `picked` (Settings, App Style)."""
        for installed in ("breeze", "Papirus"):
            icons = self.home / "data-dir" / "icons" / installed
            icons.mkdir(parents=True, exist_ok=True)
            (icons / "index.theme").write_text(f"[Icon Theme]\nName={installed}\n")
        self.environment["XDG_DATA_DIRS"] = str(self.home / "data-dir")
        choices = self.home / ".config" / "mavernix" / "plain.json"
        choices.parent.mkdir(parents=True, exist_ok=True)
        choices.write_text(json.dumps({"icons": picked}))

        written = self.home / "plain.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "plain.toml", written)
        settings = json.loads(written.read_text())
        return settings["theme"]["icons"]["theme"], settings["shell_icon_theme"]

    def test_the_users_icon_theme_takes_the_themes_place(self):
        self.assertEqual(self.icon_themes_picked({"programs": "Papirus", "dock_and_menu_bar": "breeze"}),
                         ("Papirus", "breeze"))

    def test_programs_icons_leave_the_docks_alone(self):
        # plain's own is Adwaita; installed here only as the stand-in breeze.
        self.assertEqual(self.icon_themes_picked({"programs": "Papirus"}), ("Papirus", "breeze"))

    def test_a_picked_icon_theme_that_is_gone_is_replaced(self):
        self.assertEqual(self.icon_themes_picked({"programs": "Uninstalled", "dock_and_menu_bar": "Gone"}),
                         ("breeze", "breeze"))

    def import_mojave(self):
        data = self.home / ".local" / "share" / "mavernix"
        for theme in ("mojave", "mojave-dark"):
            shutil.copytree(THEMES_DIR / "plain", data / "themes" / theme)
        (data / "config").mkdir(parents=True, exist_ok=True)
        for desktop in ("mojave", "mojave-dark"):
            shutil.copyfile(LOOKS_DIR / "mojave" / f"{desktop}.toml", data / "config" / f"{desktop}.toml")

    def test_modern_macos_themes_follow_the_format(self):
        self.import_mojave()
        for theme in ("yosemite", "yosemite-dark", "big-sur", "big-sur-dark",
                      "monterey", "monterey-dark", "sonoma", "sonoma-dark",
                      "sequoia", "sequoia-dark"):
            with self.subTest(theme=theme):
                result = self.check(THEMES_DIR / theme)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_modern_macos_desktops_only_appear_when_base_is_available(self):
        era_desktops = ("yosemite", "yosemite-dark", "big-sur", "big-sur-dark",
                        "monterey", "monterey-dark", "sonoma", "sonoma-dark",
                        "sequoia", "sequoia-dark")
        # Broken based_on chains remain hidden.
        broken_dir = self.home / ".local" / "share" / "mavernix" / "config"
        broken_dir.mkdir(parents=True, exist_ok=True)
        (broken_dir / "broken-demo.toml").write_text('based_on = "missing-base"\n')
        written_without = self.home / "plain-without.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "plain.toml", written_without)
        desktops_without = json.loads(written_without.read_text())["desktops"]
        self.assertNotIn("broken-demo", desktops_without)
        # Modern eras remain available via the clean-room modern/modern-light/modern-dark fallback.
        for desktop in era_desktops:
            self.assertIn(desktop, desktops_without)

        self.import_mojave()
        written_with = self.home / "plain-with.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "plain.toml", written_with)
        desktops_with = json.loads(written_with.read_text())["desktops"]
        self.assertNotIn("broken-demo", desktops_with)
        for desktop in era_desktops:
            self.assertIn(desktop, desktops_with)

        seq_json = self.home / "sequoia.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "sequoia.toml", seq_json)
        seq_data = json.loads(seq_json.read_text())
        self.assertEqual(seq_data["desktop"], "sequoia")
        self.assertEqual(seq_data["config"]["settings"]["layout"], "sidebar")
        sonoma_json = self.home / "sonoma.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "sonoma.toml", sonoma_json)
        sonoma_data = json.loads(sonoma_json.read_text())
        self.assertEqual(sonoma_data["config"]["settings"]["layout"], "sidebar")
        plain_data = json.loads(written_with.read_text())
        self.assertNotEqual(plain_data["config"].get("settings", {}).get("layout"), "sidebar")
        for non_sidebar in ("yosemite", "big-sur", "monterey"):
            with self.subTest(desktop=non_sidebar):
                out_json = self.home / f"{non_sidebar}.json"
                self.run_script("make_shell_config.py", CONFIG_DIR / f"{non_sidebar}.toml", out_json)
                data = json.loads(out_json.read_text())
                self.assertNotEqual(data["config"].get("settings", {}).get("layout"), "sidebar")
        seq_ini = self.home / "sequoia.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "sequoia.toml", seq_ini)
        self.assertTrue(seq_ini.is_file())

    def test_accent_color_overrides_shell_and_app_theme(self):
        choices_file = self.home / ".config" / "mavernix" / "plain.json"
        choices_file.parent.mkdir(parents=True, exist_ok=True)
        choices_file.write_text(json.dumps({"appearance": {"accent": "purple"}}))

        plain_json = self.home / "plain-accent.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "plain.toml", plain_json)
        plain_theme = json.loads(plain_json.read_text())["theme"]
        self.assertEqual(plain_theme["controls"]["highlight_color"], "#953d96")
        self.assertEqual(plain_theme["menu"]["highlight"]["color"], "#953d96")

        # Verify dark theme uses dark accent while preserving translucent glass title_highlight.
        self.import_mojave()
        seq_dark_json = self.home / "sequoia-dark-accent.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "sequoia-dark.toml", seq_dark_json)
        sd_theme = json.loads(seq_dark_json.read_text())["theme"]
        self.assertEqual(sd_theme["menu"]["highlight"]["color"], "#bf5af2")
        self.assertEqual(sd_theme["panel"]["title_highlight"]["color"], "#ffffff22")

        # Verify make_app_theme.py --accent writes the purple accent into generated gtk.css.
        app_out = self.home / "app-theme-out"
        self.run_script("make_app_theme.py", THEMES_DIR / "plain", app_out, "--accent", "purple")
        gtk_css = (app_out / "share" / "themes" / "DesktopTheme" / "gtk-3.0" / "gtk.css").read_text()
        self.assertIn("#953d96", gtk_css)


class TestWindowAnimations(SessionTestCase):
    def test_pop_is_our_plugins_and_can_be_shortened(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        theme = {"animation": {"window_open": {"kind": "pop", "duration_ms": 200, "curve": "ease-out"}}}
        sections, plugins = make_wayfire_config.animation_sections(theme)
        self.assertIn("themed-open-close", plugins)
        self.assertIn("open_animation = pop", sections[0])
        # Not X11 menus, which Wayland menus are not either.
        self.assertIn('enabled_for = type equals "toplevel"', sections[0])
        self.assertIn(["[themed-open-close]", "pop_duration = 200ms circle"], sections)

        # A desktop's [window] quick_open_close_ms keeps the curve.
        make_wayfire_config.shorten_open_and_close(sections, 120)
        self.assertIn(["[themed-open-close]", "pop_duration = 120ms circle"], sections)


class TestUncoveredColour(SessionTestCase):
    def test_pushed_desktop_uncovers_the_lists_colour(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        theme = {"animation": {"notification_list": {"kind": "push"}},
                 "notifications": {"list": {"background": {"gradient": ["#000000", "#336699", "#ffffff"]}}}}
        self.assertEqual(make_wayfire_config.uncovered_color_lines(theme),
                         ["background_color = 0.200 0.400 0.600 1.000"])
        theme["notifications"]["list"]["background"] = {"color": "#ff000080"}
        self.assertEqual(make_wayfire_config.uncovered_color_lines(theme),
                         ["background_color = 1.000 0.000 0.000 0.502"])
        # A list that slides in over the desktop uncovers nothing.
        theme["animation"]["notification_list"]["kind"] = "slide"
        self.assertEqual(make_wayfire_config.uncovered_color_lines(theme), [])


class TestScreenScale(SessionTestCase):
    def test_a_stretched_mode_is_less_dense(self):
        # A dense panel shown at half its width is drawn at once, not twice.
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        panel = {"eDP-1": {"width": 2560, "dpi": 227.0}}
        with unittest.mock.patch.object(make_wayfire_config, "connected_screens", return_value=panel):
            native = make_wayfire_config.display_sections({})
            stretched = make_wayfire_config.display_sections(
                {"display": {"screens": {"eDP-1": {"mode": "1280x800@60000"}}}})
        self.assertIn("scale = 2", native[0])
        self.assertIn("scale = 1", stretched[0])

    def test_a_size_the_screen_does_not_list_gets_its_timings(self):
        # Wayfire sets only a listed size on a real screen; any other is
        # added to the list from a modeline, here as `cvt -r 1920 1200 120`.
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        panel = {"eDP-1": {"width": 2560, "dpi": 227.0, "sizes": {"2560x1600"}}}

        def written(mode):
            with unittest.mock.patch.object(make_wayfire_config, "connected_screens", return_value=panel):
                return make_wayfire_config.display_sections({"display": {"screens": {"eDP-1": {"mode": mode}}}})[0]

        self.assertIn("custom_mode = 317.00 1920 1968 2000 2080 1200 1203 1209 1271 +hsync -vsync",
                      written("1920x1200@120000"))
        self.assertFalse(any(line.startswith("custom_mode") for line in written("2560x1600@120000")))


    def test_an_unplaced_screen_keeps_where_it_is(self):
        # With several screens, rewriting the config keeps the running
        # arrangement; the config's own position still wins.
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        screens = {"DP-1": {"width": 2560, "height": 1440, "dpi": 93.0},
                   "HDMI-A-1": {"width": 1920, "height": 1080, "dpi": 96.0}}
        current = {"DP-1": {"position": "0,0", "width": 2560}, "HDMI-A-1": {"position": "2560,300", "width": 1920}}
        with unittest.mock.patch.object(make_wayfire_config, "connected_screens", return_value=screens), \
                unittest.mock.patch.object(make_wayfire_config, "screen_positions", return_value=current):
            kept = make_wayfire_config.display_sections({})
            placed = make_wayfire_config.display_sections(
                {"display": {"screens": {"HDMI-A-1": {"position": "0,1440"}}}})
            # DP-1 at scale 2 is half as wide, and HDMI-A-1 would stand off by itself.
            rescaled = make_wayfire_config.display_sections({"display": {"screens": {"DP-1": {"scale": 2}}}})
        self.assertIn("position = 2560,300", kept[1])
        self.assertIn("position = 0,1440", placed[1])
        self.assertEqual(1, sum(line.startswith("position") for line in placed[1]))
        self.assertFalse(any(line.startswith("position") for section in rescaled for line in section))

    def test_placed_screens_touch_again_after_a_change_of_size(self):
        # DP-1 at scale 2 is half as wide: HDMI-A-1, placed beside it at its
        # old width, is moved back to its edge instead of standing apart.
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        screens = {"DP-1": {"width": 2560, "height": 1440, "dpi": 93.0},
                   "HDMI-A-1": {"width": 1920, "height": 1080, "dpi": 96.0}}
        placed = {"DP-1": {"position": "0,0"}, "HDMI-A-1": {"position": "2560,0"}}
        with unittest.mock.patch.object(make_wayfire_config, "connected_screens", return_value=screens), \
                unittest.mock.patch.object(make_wayfire_config, "screen_positions", return_value={}):
            same = make_wayfire_config.display_sections({"display": {"screens": placed}})
            placed["DP-1"]["scale"] = 2
            rescaled = make_wayfire_config.display_sections({"display": {"screens": placed}})
        self.assertIn("position = 2560,0", same[1])
        self.assertIn("position = 0,0", rescaled[0])
        self.assertIn("position = 1280,0", rescaled[1])


class TestRefreshDesktops(SessionTestCase):
    def test_an_imported_desktop_is_brought_up_to_date(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import refresh_desktops
        finally:
            del sys.path[:2]
        folder = Path(self.folder.name)
        looks = folder / "looks"
        (looks / "lion").mkdir(parents=True)
        (looks / "lion" / "look.toml").write_text('desktops = ["lion", "lion-dark"]\n')
        (looks / "lion" / "lion.toml").write_text('theme = "lion"\nnew_word = "Zoom"\n')
        (looks / "lion" / "lion-dark.toml").write_text('theme = "lion-dark"\n')
        (looks / "other").mkdir()
        (looks / "other" / "look.toml").write_text('desktops = ["other"]\n')
        (looks / "other" / "other.toml").write_text('theme = "other"\n')
        configs = folder / "configs"
        configs.mkdir()
        # Imported before records were kept, and up to date: one stale, one not.
        (configs / "lion.toml").write_text('theme = "lion"\n')
        (configs / "lion-dark.toml").write_text('theme = "lion-dark"\n')

        self.assertEqual(refresh_desktops.refresh(looks, configs), ["lion"])
        self.assertIn("new_word", (configs / "lion.toml").read_text())
        # Without a record it may have been changed by hand, so it is kept.
        self.assertEqual((configs / "lion.toml.before-update").read_text(), 'theme = "lion"\n')
        # A look never imported is not added.
        self.assertFalse((configs / "other.toml").exists())

        # Next time, a copy as it was installed is replaced without a spare.
        (configs / "lion.toml.before-update").unlink()
        (looks / "lion" / "lion.toml").write_text('theme = "lion"\nnewer_word = "Zoom"\n')
        self.assertEqual(refresh_desktops.refresh(looks, configs), ["lion"])
        self.assertFalse((configs / "lion.toml.before-update").exists())
        self.assertEqual(refresh_desktops.refresh(looks, configs), [])


class TestSeaLionUpdates(unittest.TestCase):
    """Sea Lion's updates.toml carries tables to themes imported before they
    existed: the App Store's and the menus' fade. Each is a copy of what an
    import writes, so it must stay the same as make_theme's, and Sea Lion
    Dark's App Store table must have the same keys."""

    def setUp(self):
        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import make_theme
        self.make_theme = make_theme
        with open(LOOKS_DIR / "sea-lion" / "updates.toml", "rb") as file:
            self.updates = {update["revision"]: update for update in tomllib.load(file)["update"]}

    def test_the_light_table_is_the_imports(self):
        made = tomllib.loads(self.make_theme.APP_STORE_TABLE + self.make_theme.APP_STORE_STAND_INS)
        self.assertEqual(self.updates[2]["themes"], ["sea-lion"])
        self.assertEqual(self.updates[2]["settings"]["app_store"], made["app_store"])

    def test_the_dark_table_has_the_same_keys(self):
        self.assertEqual(self.updates[3]["themes"], ["sea-lion-dark"])
        self.assertEqual(self.updates[3]["settings"]["app_store"].keys(), self.updates[2]["settings"]["app_store"].keys())
        self.assertEqual(self.updates[3]["settings"]["fonts"], self.updates[2]["settings"]["fonts"])

    def test_older_themes_get_the_imports_menu_fade(self):
        made = tomllib.loads(self.make_theme.MENU_CLOSE_TABLE)
        self.assertNotIn("themes", self.updates[5])
        self.assertEqual(self.updates[5]["settings"]["animation.menu_close"], made["animation"]["menu_close"])

    def test_older_light_themes_get_the_imports_panel_edge(self):
        self.assertEqual(self.updates[8]["themes"], ["sea-lion"])
        [correction] = self.updates[8]["corrections"]
        self.assertEqual((correction["table"], correction["key"]), ("panel", "separator"))
        self.assertEqual(correction["now"], [self.make_theme.PANEL_EDGE])


class TestSeaLionMusic(unittest.TestCase):
    """Bandstand's [music] table names pictures make_music_pictures cuts from
    iTunes' resource files, which the import must take from the installer;
    Sea Lion Dark writes ProKit's under the same names."""

    def setUp(self):
        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import installer_image
        import make_dark_theme
        import make_theme
        self.installer_image = installer_image
        self.make_dark_theme = make_dark_theme
        self.make_theme = make_theme

    def pictures_named(self, table):
        names = set()
        for value in table.values():
            if isinstance(value, dict):
                names |= self.pictures_named(value)
            elif isinstance(value, str) and value.startswith("images/music/"):
                names.add(value.removeprefix("images/music/").removesuffix(".png"))
        return names

    def test_every_named_picture_is_cut(self):
        music = tomllib.loads(self.make_theme.MUSIC_TABLE)["music"]
        self.assertLessEqual(self.pictures_named(music), set(self.make_theme.MUSIC_PICTURES))

    def test_itunes_files_are_taken_and_read_by_position(self):
        taken = self.installer_image.needed_files(LOOKS_DIR / "sea-lion")["Essentials"]
        for name in self.make_theme.ITUNES_NORMAL_FILES + self.make_theme.ITUNES_DOUBLE_FILES:
            path = f"{self.make_theme.ITUNES_RESOURCES}/{name}.rsrc"
            with self.subTest(path=path):
                self.assertIn(path, taken)
                self.assertIn(path, self.installer_image.DECODED_BY_POSITION)

    def test_the_dark_pictures_have_light_names(self):
        dark = self.make_dark_theme
        written = {name + suffix for name in dark.MUSIC_GLYPHS for suffix in dark.MUSIC_GLYPH_STATES}
        written |= set(dark.MUSIC_PICTURES) - set(dark.MUSIC_DARK_ONLY)
        # the -inactive glyphs are the dark theme's own addition
        self.assertLessEqual({name for name in written if not name.endswith("-inactive")},
                             set(self.make_theme.MUSIC_PICTURES))


class TestSeaLionIcons(unittest.TestCase):
    """make_icons.py reads only what the import takes from the installer, so
    every icon it names must be in needed-files.txt."""

    def setUp(self):
        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import installer_image
        import make_icons
        self.make_icons = make_icons
        self.taken = {path for files in installer_image.needed_files(LOOKS_DIR / "sea-lion").values()
                      for path in files}

    def test_every_source_is_taken(self):
        icons = self.make_icons
        sources = [source for _, source in [*icons.ICONS.values(), *icons.SIDE_BAR_ICONS.values()]]
        for source in sources + icons.BUNDLES:
            with self.subTest(source=source):
                if source.endswith(".icns"):
                    self.assertIn(source if "/" in source else f"{icons.SYSTEM_ICONS}/{source}", self.taken)
                else:
                    # The icon's file name is in the Info.plist, which only the installer has.
                    self.assertIn(f"{source}/Contents/Info.plist", self.taken)
                    resources = f"{source}/Contents/Resources/"
                    self.assertTrue(any(path.startswith(resources) and path.endswith(".icns") for path in self.taken))


class TestThemeUpdates(unittest.TestCase):
    """The Theme Installer's updates.py: what imported themes get at login,
    and when a new import is offered."""

    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.folder)
        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import updates
        self.updates = updates
        self.look = self.folder / "looks" / "lion"
        self.look.mkdir(parents=True)
        (self.look / "look.toml").write_text('themes = ["lion"]\n')
        self.themes = self.folder / "themes"
        (self.themes / "lion").mkdir(parents=True)

    def write_updates(self, text):
        (self.look / "updates.toml").write_text(text)

    def theme_text(self):
        return (self.themes / "lion" / "theme.toml").read_text()

    def test_settings_and_corrections_are_applied_once(self):
        self.write_updates('[[update]]\nrevision = 1\n'
                           '[update.settings."dock.grid"]\nshare = 0.8\n'
                           '[update.settings.fan]\nmost = 8\n'
                           '[[update.corrections]]\ntable = "dock.grid"\nkey = "width"\nwas = 96\nnow = 100\n')
        # From before revisions were kept; a comment after a header, too.
        (self.themes / "lion" / "theme.toml").write_text(
            '# made by hand\n[theme]\nname = "Lion"\n\n[dock.grid]  # the grid\nwidth = 96\n')

        self.assertEqual(self.updates.refresh(self.folder / "looks", self.themes), ["lion"])
        theme = tomllib.loads(self.theme_text())
        self.assertEqual(theme["dock"]["grid"], {"share": 0.8, "width": 100})
        self.assertEqual(theme["fan"], {"most": 8})
        self.assertEqual(theme["theme"]["updated_to"], 1)
        self.assertTrue(self.theme_text().startswith("# made by hand\n"))

        # What the user changes afterwards stays, even back to the old value.
        edited = self.theme_text().replace("width = 100", "width = 96").replace("share = 0.8\n", "")
        (self.themes / "lion" / "theme.toml").write_text(edited)
        self.assertEqual(self.updates.refresh(self.folder / "looks", self.themes), [])
        self.assertEqual(self.theme_text(), edited)

    def test_an_update_can_be_for_some_themes_only(self):
        (self.look / "look.toml").write_text('themes = ["lion", "lion-dark"]\n')
        (self.themes / "lion-dark").mkdir()
        self.write_updates('[[update]]\nrevision = 1\nthemes = ["lion"]\n[update.settings.window]\ncolor = "#ffffff"\n'
                           '[[update]]\nrevision = 2\nthemes = ["lion-dark"]\n[update.settings.window]\ncolor = "#202020"\n')
        for name in ("lion", "lion-dark"):
            (self.themes / name / "theme.toml").write_text('[theme]\nname = "Lion"\n')

        self.assertEqual(sorted(self.updates.refresh(self.folder / "looks", self.themes)), ["lion", "lion-dark"])
        light = tomllib.loads(self.theme_text())
        dark = tomllib.loads((self.themes / "lion-dark" / "theme.toml").read_text())
        self.assertEqual((light["window"]["color"], light["theme"]["updated_to"]), ("#ffffff", 2))
        self.assertEqual((dark["window"]["color"], dark["theme"]["updated_to"]), ("#202020", 2))

    def test_a_table_written_inline_is_left_alone(self):
        self.write_updates('[[update]]\nrevision = 1\n[update.settings."dock.grid"]\nshare = 0.8\n')
        old = '[theme]\nname = "Lion"\n[dock]\ngrid = { width = 96 }\n'
        (self.themes / "lion" / "theme.toml").write_text(old)
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(self.updates.refresh(self.folder / "looks", self.themes), [])
        self.assertEqual(self.theme_text(), old)

    def test_later_holds_until_an_update_brings_more(self):
        os.environ["XDG_CONFIG_HOME"] = str(self.folder / "config")
        self.addCleanup(os.environ.pop, "XDG_CONFIG_HOME")
        look = {"themes": ["lion"], "folder": self.look}
        (self.themes / "lion" / "theme.toml").write_text('[theme]\nname = "Lion"\n')
        self.write_updates('[[update]]\nrevision = 1\nimport_brings = ["An icon."]\n')
        self.assertTrue(self.updates.offers_import("lion", look, self.themes))

        self.updates.put_off({"lion": 1})
        self.assertFalse(self.updates.offers_import("lion", look, self.themes))
        # An update with settings only does not bring the offer back.
        self.write_updates('[[update]]\nrevision = 1\nimport_brings = ["An icon."]\n'
                           '[[update]]\nrevision = 2\n[update.settings.fan]\nmost = 8\n')
        self.assertFalse(self.updates.offers_import("lion", look, self.themes))
        # One that brings something new does.
        self.write_updates('[[update]]\nrevision = 1\nimport_brings = ["An icon."]\n'
                           '[[update]]\nrevision = 2\nimport_brings = ["A button."]\n')
        self.assertTrue(self.updates.offers_import("lion", look, self.themes))


class TestPointerSettings(SessionTestCase):
    def test_speed_and_acceleration_reach_the_compositor(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        lines = make_wayfire_config.input_section(
            {"input": {"mouse_speed": -0.5, "mouse_acceleration": False, "touchpad_acceleration": True}}, {})
        self.assertIn("mouse_cursor_speed = -0.5", lines)
        self.assertIn("mouse_accel_profile = flat", lines)
        self.assertIn("touchpad_accel_profile = adaptive", lines)
        self.assertFalse(any(line.startswith("touchpad_cursor_speed") for line in lines))
        more = make_wayfire_config.input_section({"input": {"mouse_scroll_speed": 2.5, "left_handed": True}}, {})
        self.assertIn("mouse_scroll_speed = 2.5", more)
        self.assertIn("left_handed_mode = true", more)
        with self.assertRaises(SystemExit):
            make_wayfire_config.input_section({"input": {"mouse_speed": 2}}, {})


class TestGtkSettingsFile(SessionTestCase):
    def test_x11_gtk_programs_get_the_font_and_pointer(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_app_theme
        finally:
            del sys.path[:2]
        theme = {"controls": {}, "fonts": {"interface": {"family": "Lucida Grande", "size": 13}},
                 "cursors": {"theme": "Aqua", "size": 32}}
        make_app_theme.write_gtk_settings(theme, self.home)
        for version in ("gtk-3.0", "gtk-4.0"):
            written = (self.home / "xdg" / version / "settings.ini").read_text().splitlines()
            with self.subTest(version=version):
                self.assertIn("gtk-theme-name=DesktopTheme", written)
                self.assertIn("gtk-font-name=Lucida Grande 9.75", written)
                self.assertIn("gtk-cursor-theme-name=Aqua", written)
                self.assertIn("gtk-cursor-theme-size=32", written)
                self.assertFalse(any(line.startswith("gtk-decoration-layout=") for line in written))

        make_app_theme.write_gtk_settings(theme, self.home, decoration_layout="close,minimize,maximize:")
        for version in ("gtk-3.0", "gtk-4.0"):
            written = (self.home / "xdg" / version / "settings.ini").read_text().splitlines()
            with self.subTest(version=version, decoration_layout=True):
                self.assertIn("gtk-decoration-layout=close,minimize,maximize:", written)

        make_app_theme.write_gtk_settings(theme, self.home, gtk_theme_name="DesktopTheme-1234abcd")
        for version in ("gtk-3.0", "gtk-4.0"):
            written = (self.home / "xdg" / version / "settings.ini").read_text().splitlines()
            with self.subTest(version=version, variant=True):
                self.assertIn("gtk-theme-name=DesktopTheme-1234abcd", written)

    def test_write_interface_settings_writes_xsettings_file(self):
        self.home.mkdir(parents=True, exist_ok=True)
        settings_path = self.home / "shell-settings.json"
        xsettings_path = self.home / "xsettingsd.conf"
        settings_path.write_text(json.dumps({
            "theme": {
                "controls": {"dark": False},
                "icons": {"theme": "MacOS-MountainLion"},
                "sounds": {"pack": "MacOS-MountainLion"},
                "fonts": {"interface": {"family": "Lucida Grande", "size": 13}},
                "cursors": {"theme": "Adwaita", "size": 24},
            },
            "config": {
                "window": {"button_side": "left", "button_order": ["close", "minimize", "maximize"]},
            },
        }))
        self.run_script("write_interface_settings.py", settings_path, "--xsettings-file", xsettings_path)
        lines = xsettings_path.read_text().splitlines()
        self.assertIn('Net/ThemeName "DesktopTheme"', lines)
        self.assertIn('Net/IconThemeName "MacOS-MountainLion"', lines)
        self.assertIn('Net/SoundThemeName "MacOS-MountainLion"', lines)
        self.assertIn("Net/EnableEventSounds 1", lines)
        self.assertIn('Gtk/FontName "Lucida Grande 9.75"', lines)
        self.assertIn('Gtk/CursorThemeName "Adwaita"', lines)
        self.assertIn("Gtk/CursorThemeSize 24", lines)
        self.assertIn('Gtk/DecorationLayout "close,minimize,maximize:"', lines)

        # Updating with --window-buttons-only preserves all keys in xsettingsd.conf.
        settings_path.write_text(json.dumps({
            "theme": {
                "controls": {"dark": False},
                "icons": {"theme": "MacOS-MountainLion"},
                "fonts": {"interface": {"family": "Lucida Grande", "size": 13}},
                "cursors": {"theme": "Adwaita", "size": 24},
            },
            "config": {
                "window": {"button_side": "right", "button_order": ["minimize", "maximize", "close"]},
            },
        }))
        self.run_script("write_interface_settings.py", settings_path,
                        "--window-buttons-only", "--xsettings-file", xsettings_path,
                        "--gtk-theme-name", "DesktopTheme-1234abcd")
        lines = xsettings_path.read_text().splitlines()
        self.assertIn('Net/ThemeName "DesktopTheme-1234abcd"', lines)
        self.assertIn('Net/IconThemeName "MacOS-MountainLion"', lines)
        self.assertIn('Gtk/DecorationLayout ":minimize,maximize,close"', lines)

    def test_xwayland_ready_line_uses_wrapper_script(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        line = make_wayfire_config.xwayland_ready_line()
        self.assertTrue(line.startswith("xwayland_startup_script = "), line)
        self.assertTrue(line.endswith("/xwayland-ready"), line)

    def test_write_interface_settings_sets_and_resets_gtk_theme(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import write_interface_settings
        finally:
            del sys.path[:2]
        self.assertIn("gtk-theme", write_interface_settings.RESET_WHEN_UNSET)
        self.assertEqual(
            write_interface_settings.wanted_interface_values(
                {"controls": {"dark": True}}, {"gtk": {"use_theme": True}}
            ).get("gtk-theme"),
            "DesktopTheme",
        )
        self.assertEqual(
            write_interface_settings.wanted_interface_values(
                {"controls": {"dark": True}}, {"gtk": {"use_theme": True}},
                gtk_theme_name="DesktopTheme-1234abcd",
            ).get("gtk-theme"),
            "DesktopTheme-1234abcd",
        )
        self.assertNotIn(
            "gtk-theme",
            write_interface_settings.wanted_interface_values(
                {"controls": {"dark": True}}, {"gtk": {"use_theme": False}}
            ),
        )
        self.assertNotIn(
            "gtk-theme",
            write_interface_settings.wanted_interface_values({}, {"gtk": {"use_theme": True}}),
        )

    def test_gtk_headerbar_and_chromium_titlebutton_rules(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_app_theme
        finally:
            del sys.path[:2]
        theme = {
            "controls": {"window_color": "#ededed", "text_color": "#000000"},
            "window": {
                "titlebar": {
                    "background": {"gradient": ["#ebebeb", "#d2d2d2"]},
                    "background_inactive": {"gradient": ["#f4f4f4", "#e6e6e6"]},
                    "separator": ["#969696"],
                    "separator_inactive": ["#c2c2c2"],
                    "highlight": ["#ffffff7a"],
                    "highlight_inactive": ["#ffffff4a"],
                    "title_color": "#282828",
                    "title_color_inactive": "#828282",
                },
                "buttons": {
                    "size": [13, 13],
                    "spacing": 7,
                    "maximize": {"normal": {"image": "images/maximize-normal.png"}},
                },
            },
        }
        for version in ("gtk-3.0", "gtk-4.0"):
            css, _ = make_app_theme.gtk_css(theme, self.home, version)
            with self.subTest(version=version):
                self.assertIn("linear-gradient(to bottom, #ebebeb, #d2d2d2)", css)
                self.assertIn("rgba(255, 255, 255,", css)
                self.assertIn("border-bottom: 1px solid #969696;", css)
                self.assertIn(":backdrop", css)
                self.assertIn("color: transparent;", css)
                self.assertIn(".titlebutton.restore", css)
                if version == "gtk-3.0":
                    self.assertIn("-gtk-icon-shadow: none;", css)
                else:
                    self.assertNotIn("-gtk-icon-shadow", css)
                    self.assertIn("windowcontrols > button.image-button.restore", css)

        # Cross-theme GTK 3 spacing matches Wayfire's button centre-to-centre spacing.
        cases = [
            ("modern-16-4", [16, 16], 4, "margin: 0;", "margin: 0 -1px;", None),
            ("mountain-lion-13-7", [13, 13], 7, "margin: 0 1px 0 0;", "margin: 0 1px 0 0;", "margin: 0 -2px;"),
            ("cheetah-14-7", [14, 14], 7, "margin: 0 1px 0 0;", "margin: 0 1px 0 0;", "margin: 0 -1px;"),
        ]
        for label, size, spacing, general_margin, cr_margin, img_margin in cases:
            case_theme = {
                "controls": {"window_color": "#ededed", "text_color": "#000000"},
                "window": {
                    "buttons": {
                        "size": size,
                        "spacing": spacing,
                        "close": {"normal": {"image": "images/close-normal.png"}},
                    },
                },
            }
            css, _ = make_app_theme.gtk_css(case_theme, self.home, "gtk-3.0")
            with self.subTest(case=label):
                self.assertIn(f"  min-width: {size[0]}px;\n  min-height: {size[1]}px;\n  padding: 0;\n  {general_margin}", css)
                self.assertIn(
                    "headerbar.default-decoration windowcontrols > button.titlebutton, "
                    "headerbar.header-bar windowcontrols > button.titlebutton, "
                    "headerbar windowcontrols > button.titlebutton:not(.appmenu) {\n"
                    f"  {cr_margin}\n}}",
                    css,
                )
                if img_margin is None:
                    self.assertNotIn("windowcontrols > button.titlebutton image", css)
                else:
                    self.assertIn(
                        "headerbar.default-decoration windowcontrols > button.titlebutton image, "
                        "headerbar.header-bar windowcontrols > button.titlebutton image, "
                        "headerbar windowcontrols > button.titlebutton image {\n"
                        f"  {img_margin}\n}}",
                        css,
                    )

    def test_write_gtk_themes_copies_symlinked_window_buttons_from_joined_theme(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_app_theme
            import themes as theme_paths
        finally:
            del sys.path[:2]

        source_themes = self.home / "user-themes"
        src_btn_dir = source_themes / "mountain-lion" / "images" / "buttons"
        src_btn_dir.mkdir(parents=True)
        for name in ("close-normal.png", "close-normal@2x.png"):
            (src_btn_dir / name).write_bytes(b"PNGDATA-" + name.encode())

        outside_secret = self.home / "secret.png"
        outside_secret.write_bytes(b"NOPE")

        joined_dir = self.home / "joined" / "mountain-lion"
        joined_btn_dir = joined_dir / "images" / "buttons"
        joined_btn_dir.mkdir(parents=True)
        for name in ("close-normal.png", "close-normal@2x.png"):
            (joined_btn_dir / name).symlink_to(src_btn_dir / name)
        (joined_btn_dir / "escape.png").symlink_to(outside_secret)

        theme = {
            "controls": {"window_color": "#ededed", "text_color": "#000000"},
            "window": {
                "buttons": {
                    "size": [13, 13],
                    "spacing": 7,
                    "close": {"normal": {"image": "images/buttons/close-normal.png"}},
                }
            },
        }
        out_dir = self.home / "out"
        with unittest.mock.patch.object(theme_paths, "user_themes_dir", return_value=source_themes):
            self.assertIsNone(make_app_theme.safe_theme_asset(joined_dir, "images/buttons/escape.png"))
            name_one = make_app_theme.write_gtk_themes(theme, joined_dir, out_dir)
            self.assertRegex(name_one, r"^DesktopTheme-[0-9a-f]{8}$")
            self.assertEqual((out_dir / "gtk-theme-name").read_text().strip(), name_one)
            alias_one = out_dir / "share" / "themes" / name_one
            self.assertTrue(alias_one.is_symlink())
            self.assertEqual(os.readlink(alias_one), "DesktopTheme")
            self.assertEqual((alias_one / "gtk-3.0" / "gtk.css").read_text(),
                             (out_dir / "share" / "themes" / "DesktopTheme" / "gtk-3.0" / "gtk.css").read_text())

            # Changing button PNG bytes changes the generated theme variant name and replaces stale symlink.
            (src_btn_dir / "close-normal.png").write_bytes(b"PNGDATA-CHANGED-THEME")
            name_two = make_app_theme.write_gtk_themes(theme, joined_dir, out_dir)
            self.assertRegex(name_two, r"^DesktopTheme-[0-9a-f]{8}$")
            self.assertNotEqual(name_one, name_two)
            self.assertFalse(alias_one.exists())
            self.assertTrue((out_dir / "share" / "themes" / name_two).is_symlink())

        for version in ("gtk-3.0", "gtk-4.0"):
            assets = out_dir / "share" / "themes" / "DesktopTheme" / version / "assets"
            with self.subTest(version=version):
                self.assertTrue((assets / "close-normal.png").is_file())
                self.assertTrue((assets / "close-normal@2x.png").is_file())
                self.assertFalse((assets / "escape.png").exists())

    def test_gtk_csd_window_buttons_and_scaled_syntax(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_app_theme
        finally:
            del sys.path[:2]
        theme = {
            "controls": {"window_color": "#ededed", "text_color": "#000000"},
            "window": {
                "buttons": {
                    "size": [16, 16],
                    "spacing": 4,
                    "hover_together": True,
                    "close": {"normal": {"image": "images/close-normal.png"},
                              "hover": {"image": "images/close-hover.png"}},
                }
            },
        }
        for version in ("gtk-3.0", "gtk-4.0"):
            css, _ = make_app_theme.gtk_css(theme, self.home, version)
            with self.subTest(version=version):
                self.assertNotIn("!important", css)
                self.assertNotIn("image-set(", css)
                self.assertIn('-gtk-scaled(url("assets/close-normal.png")', css)
                self.assertIn("min-width: 16px;", css)
                if version == "gtk-4.0":
                    self.assertIn("border-spacing: 4px;", css)
                    self.assertIn("windowcontrols:hover > button.image-button.close", css)
                else:
                    self.assertIn("margin: 0;", css)
                    self.assertIn("margin: 0 -1px;", css)
                    self.assertIn("headerbar button.titlebutton.close:not(.appmenu)", css)


class TestGameSettings(SessionTestCase):
    def setUp(self):
        super().setUp()
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        self.make = make_wayfire_config

    def test_variable_refresh_rate_per_screen(self):
        screens = {"DP-1": {"vrr": "always"}, "DP-2": {"vrr": "games"}, "HDMI-A-1": {}}
        config = {"display": {"screens": screens}}
        with unittest.mock.patch.object(self.make, "connected_screens", return_value={}):
            sections = {section[0]: section for section in self.make.display_sections(config)}
        self.assertIn("vrr = true", sections["[output:DP-1]"])
        self.assertNotIn("vrr = true", sections["[output:DP-2]"])
        self.assertNotIn("vrr = true", sections["[output:HDMI-A-1]"])
        self.assertEqual(self.make.game_vrr_section(config), (["[game-vrr]", "screens = DP-2"], ["game-vrr"]))
        self.assertEqual(self.make.game_vrr_section({}), (None, []))
        with self.assertRaises(SystemExit):
            self.make.game_vrr_section({"display": {"screens": {"DP-1": {"vrr": "sometimes"}}}})

    def test_screens_can_be_turned_off(self):
        config = {"display": {"screens": {"HDMI-A-1": {"enabled": False}}}}
        self.assertEqual(self.make.screens_off(config, ["eDP-1", "HDMI-A-1"]), {"HDMI-A-1"})
        # One screen always stays on.
        self.assertEqual(self.make.screens_off(config, ["HDMI-A-1"]), set())
        lid = {"power": {"lid_turns_off_screen": True}}
        with unittest.mock.patch.object(self.make, "lid_is_closed", return_value=True):
            self.assertEqual(self.make.screens_off(lid, ["eDP-1", "HDMI-A-1"]), {"eDP-1"})
            self.assertEqual(self.make.screens_off(lid, ["eDP-1"]), set())
            # Shut lid, external turned off by hand: the external one stays off.
            both = {**lid, **config}
            self.assertEqual(self.make.screens_off(both, ["eDP-1", "HDMI-A-1"]), {"HDMI-A-1"})
        with unittest.mock.patch.object(self.make, "lid_is_closed", return_value=False):
            self.assertEqual(self.make.screens_off(lid, ["eDP-1", "HDMI-A-1"]), set())
        screens = {"eDP-1": {"width": 1920, "height": 1080, "dpi": None, "sizes": {"1920x1080"}},
                   "HDMI-A-1": {"width": 1920, "height": 1080, "dpi": None, "sizes": {"1920x1080"}}}
        with unittest.mock.patch.object(self.make, "connected_screens", return_value=screens):
            sections = {section[0]: section for section in self.make.display_sections(config)}
        self.assertEqual(sections["[output:HDMI-A-1]"], ["[output:HDMI-A-1]", "mode = off"])
        self.assertNotIn("mode = off", sections["[output:eDP-1]"])
        # While the compositor shows only eDP-1 (HDMI-A-1 turned off), turning
        # HDMI-A-1 on again writes it on; a connector the compositor never
        # shows (a nested session's host screen) is no screen of ours.
        shown = {"eDP-1": {"width": 1920, "height": 1080}}
        with unittest.mock.patch.object(self.make, "connected_screens", return_value=screens), \
                unittest.mock.patch.object(self.make, "screen_modes", return_value=shown):
            on_again = {section[0]: section for section in self.make.display_sections({})}
            hidden_host = self.make.display_sections({"display": {"screens": {"eDP-1": {"enabled": False}}}})
        self.assertNotIn("mode = off", on_again["[output:HDMI-A-1]"])
        # eDP-1 is the only one shown, so it stays on.
        self.assertNotIn(["[output:eDP-1]", "mode = off"], hidden_host)

    def test_quit_can_close_the_whole_program(self):
        config = {"shortcuts": {"close_window": "<super> KEY_Q"}, "window": {"quit_closes_app": True}}
        self.assertEqual(self.make.with_quit_closing_app(config)["shortcuts"],
                         {"quit_app": "<super> KEY_Q", "close_window": ""})
        # Wayfire's own close key ("<super> KEY_Q | <alt> KEY_F4") must not come back.
        keys = self.make.compositor_key_sections(self.make.with_quit_closing_app(config))
        self.assertIn("close_top_view = none", keys["core"])
        own_key = {"shortcuts": {"close_window": "KEY_W", "quit_app": "KEY_Q"}, "window": {"quit_closes_app": True}}
        self.assertEqual(self.make.with_quit_closing_app(own_key)["shortcuts"], own_key["shortcuts"])
        off = {"shortcuts": {"close_window": "<super> KEY_Q"}}
        self.assertEqual(self.make.with_quit_closing_app(off)["shortcuts"], off["shortcuts"])
        command = self.make.shortcut_section(self.make.with_quit_closing_app(config), {})
        self.assertIn("binding_quit_app = <super> KEY_Q", command)

    def test_shake_sensitivity(self):
        self.assertEqual(self.make.shake_to_find_section({}), ["[shake-to-find]", "sensitivity = 3"])
        self.assertEqual(self.make.shake_to_find_section({"input": {"shake_sensitivity": 5}})[1], "sensitivity = 5")
        with self.assertRaises(SystemExit):
            self.make.shake_to_find_section({"input": {"shake_sensitivity": 9}})

    def test_x11_primary_and_middle_click_paste(self):
        self.assertEqual(self.make.x11_windows_section({}),
                         ["[x11-windows]", "games = true", "moves_need_button = true"])
        self.assertEqual(self.make.x11_windows_section({"window": {"borderless_full_screen": False}})[1],
                         "games = false")
        self.assertEqual(self.make.x11_windows_section({"window": {"x11_moves_need_button": False}})[2],
                         "moves_need_button = false")
        self.assertEqual(self.make.x11_settings_section({}),
                         ["[x11-settings]", "primary_screen = true", "dpi = false"])
        sharp = {"display": {"x11_primary": False, "sharp_x11": True}}
        self.assertEqual(self.make.x11_settings_section(sharp),
                         ["[x11-settings]", "primary_screen = false", "dpi = true"])
        self.assertIn("force_xwayland_scaling = true", self.make.workarounds_section(sharp))
        self.assertIn("force_xwayland_scaling = false", self.make.workarounds_section({}))
        self.assertIn("disable_primary_selection = false", self.make.workarounds_section({}))
        self.assertIn("focus_main_surface_instead_of_popup = true", self.make.workarounds_section({}))
        self.assertIn("disable_primary_selection = true",
                      self.make.workarounds_section({"input": {"middle_click_paste": False}}))
        with self.assertRaises(SystemExit):
            self.make.workarounds_section({"input": {"middle_click_paste": "no"}})

    def test_shake_to_find_loads_its_plugin_only_when_asked(self):
        self.assertEqual(self.make.shake_to_find_plugins({}), [])
        self.assertEqual(self.make.shake_to_find_plugins({"input": {"shake_to_find": True}}), ["shake-to-find"])
        with self.assertRaises(SystemExit):
            self.make.shake_to_find_plugins({"input": {"shake_to_find": "yes"}})


class TestGameKeys(SessionTestCase):
    def test_bare_function_keys_are_let_through_but_not_full_screens(self):
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
        finally:
            del sys.path[:2]
        section = make_wayfire_config.game_keys_section({
            "shortcuts": {
                "window_overview": "KEY_F3 | KEY_SCALE | <ctrl> KEY_UP",
                "show_desktop": "<super> KEY_F11",
                "app_grid": "KEY_F4",
                "fullscreen_window": "KEY_F11",
                "lock": "",
            },
            "commands": {"terminal": {"key": "KEY_F12", "run": ["foot"]}, "gone": None},
        })
        self.assertEqual(section, ["[game-keys]", "keys = KEY_F3 KEY_F4 KEY_F12",
                                   "programs = steam_app_* Minecraft*", "all_x11 = false"])
        own = make_wayfire_config.game_keys_section({"game_keys": {"games": ["osu!"], "all_x11": True}})
        self.assertEqual(own[2:], ["programs = osu!", "all_x11 = true"])
        with self.assertRaises(SystemExit):
            make_wayfire_config.game_keys_section({"game_keys": {"games": "steam_app_*"}})


class TestShellBlur(SessionTestCase):
    def setUp(self):
        super().setUp()
        sys.path[:0] = [self.folder.name, str(SESSION_SOURCE_DIR)]
        try:
            import make_wayfire_config
            self.generator = make_wayfire_config
        finally:
            del sys.path[:2]

    # The menu bar's translucency checkbox, and the Desktop pane's blur
    # checkboxes (blur.menu_bar and blur.dock_shelf).
    SWITCHED_ON = {"panel": {"translucent_menu_bar": True}}
    WANTED = {"menu_bar": True, "dock_shelf": True}

    def matcher(self, config, theme=None):
        section, plugins = self.generator.blur_section(config, theme or {})
        self.assertEqual(plugins, ["blur"] if section else [])
        return next((line for line in section if line.startswith("blur_by_default")), "")

    def test_blur_is_opt_in_and_targets_only_selected_shell_surfaces(self):
        self.assertEqual(self.generator.blur_section({}, {}), ([], []))
        for enabled, expected in (({"panel": True}, ['desktop-panel']),
                                  ({"dock": True}, ['mavernix-dock']),
                                  ({"panel": True, "dock": True}, ['desktop-panel', 'mavernix-dock'])):
            with self.subTest(enabled=enabled):
                section, plugins = self.generator.blur_section(
                    {"blur": {**enabled, **self.WANTED}, **self.SWITCHED_ON}, {})
                self.assertEqual(plugins, ["blur"])
                matcher = next(line for line in section if line.startswith("blur_by_default"))
                self.assertEqual(matcher, "blur_by_default = " + " | ".join(f'app_id is "{name}"' for name in expected))
                self.assertNotIn("toplevel", matcher)
                self.assertIn("toggle = none", section)
        self.assertEqual(self.generator.blur_section(
            {"blur": {"panel": False, **self.WANTED}, **self.SWITCHED_ON}, {"blur": {"panel": True}}), ([], []))

    def test_older_imports_blur_nothing_until_a_checkbox_is_on(self):
        # Sea Lion imports before 0.5.8 wrote panel = true and dock = true.
        older = {"blur": {"panel": True, "dock": True}}
        self.assertEqual(self.generator.blur_section(older, {}), ([], []))
        self.assertEqual(self.generator.blur_section({**older, **self.SWITCHED_ON}, {}), ([], []))

    def test_opaque_menu_bar_does_not_disable_dock_blur(self):
        matcher = self.matcher({"blur": {"panel": True, "dock": True, **self.WANTED},
                                "panel": {"translucent_menu_bar": False}})
        self.assertEqual(matcher, 'blur_by_default = app_id is "mavernix-dock"')

    def test_menu_bar_blur_is_independent_and_optional(self):
        for translucent, blurred, expected in ((True, False, False), (True, True, True),
                                                (False, True, False), (False, False, False)):
            with self.subTest(translucent=translucent, blurred=blurred):
                matcher = self.matcher({"panel": {"translucent_menu_bar": translucent},
                                        "blur": {"panel": True, "dock": True,
                                                 "menu_bar": blurred, "dock_shelf": True}})
                self.assertEqual('desktop-panel' in matcher, expected)
                self.assertIn('mavernix-dock', matcher)

    def test_dock_blur_is_its_own_checkbox(self):
        for wanted, expected in ((False, False), (True, True)):
            with self.subTest(wanted=wanted):
                matcher = self.matcher({"blur": {"dock": True, "dock_shelf": wanted}})
                self.assertEqual('mavernix-dock' in matcher, expected)

    def test_reflective_shelf_gets_dock_blur(self):
        config = {"dock": {"window_reflections": True}, "blur": {"dock": True, "dock_shelf": True}}
        lines, _ = self.generator.blur_section(config, {})
        self.assertIn('blur_by_default = app_id is "mavernix-dock-shelf"', lines)

    def test_strength_values_are_validated(self):
        for key, value in (("method", "bad"), ("iterations", -1), ("iterations", 2.5),
                           ("degrade", 0), ("saturation", 4), ("offset", float("nan"))):
            with self.subTest(key=key, value=value), self.assertRaises(SystemExit):
                self.generator.blur_section({"blur": {"panel": True, key: value, **self.WANTED}, **self.SWITCHED_ON}, {})

    def test_overlay_blur_is_opt_in(self):
        self.assertEqual(self.generator.blur_section({}, {"blur": {"overlays": False}}), ([], []))
        lines, plugins = self.generator.blur_section({}, {"blur": {"overlays": True}})
        self.assertEqual(plugins, ["blur"])
        matcher = next(line for line in lines if line.startswith("blur_by_default"))
        for surface in ("desktop-menu", "desktop-search", "desktop-volume-display",
                        "desktop-notifications", "desktop-banner", "desktop-folder",
                        "desktop-program-switcher"):
            self.assertIn(f'app_id is "{surface}"', matcher)

    def test_mojave_blur_avoids_full_res_passes(self):
        mojave_blur = tomllib.loads((LOOKS_DIR / "mojave" / "mojave.toml").read_text())["blur"]
        self.assertGreaterEqual(mojave_blur["degrade"], 2)
        self.assertLessEqual(mojave_blur["iterations"], 2)

    def test_folder_overlay_does_not_blur_kept_made_fullscreen_surface(self):
        qml_dir = SESSION_SOURCE_DIR.parent / "shell"
        folder_overlay = (qml_dir / "FolderOverlay.qml").read_text()
        ns_pos = folder_overlay.index('WlrLayershell.namespace: "desktop-folder"')
        kept_pos = folder_overlay.index("keptMade")
        # The root full-screen window keeps keptMade; desktop-folder must live on gridWindow below it.
        self.assertLess(kept_pos, ns_pos)
        grid_block = folder_overlay[ns_pos:ns_pos + 300]
        self.assertIn('visible: overlay.showing && overlay.view === "grid"', grid_block)
        self.assertNotIn("keptMade", grid_block)


class TestKdeColours(SessionTestCase):
    def test_kvantum_color_converts_rrggbbaa_to_qt_order(self):
        import make_app_theme
        self.assertEqual(make_app_theme.kvantum_color("#323232ff"), "#323232")
        self.assertEqual(make_app_theme.kvantum_color("#ffffff19"), "#19ffffff")
        self.assertEqual(make_app_theme.kvantum_color("#0a84ff"), "#0a84ff")
    def test_default_scheme_is_the_themes(self):
        # A KDE program set to "Default" takes Breeze's scheme by its file
        # name; the session's own copy of that name must hold the theme's.
        output = self.home / "app-theme"
        self.run_script("make_app_theme.py", THEMES_DIR / "plain", output)
        schemes = output / "share" / "color-schemes"

        def colours(path):
            scheme = configparser.ConfigParser(interpolation=None, strict=False)
            scheme.optionxform = str
            scheme.read(path)
            return {name: dict(scheme[name]) for name in scheme.sections() if name.startswith("Colors:")}

        theme = colours(schemes / "DesktopTheme.colors")
        self.assertIn("Colors:View", theme)
        for name in ("BreezeLight", "BreezeDark"):
            with self.subTest(scheme=name):
                self.assertEqual(colours(schemes / f"{name}.colors"), theme)

    def test_the_picked_icon_theme_is_locked_over_plasmas(self):
        # Unlocked, a Plasma user's ~/.config/kdeglobals wins and KDE programs
        # alone show Plasma's icons.
        icons = self.home / "data-dir" / "icons" / "Papirus"
        icons.mkdir(parents=True)
        (icons / "index.theme").write_text("[Icon Theme]\nName=Papirus\n")
        self.environment["XDG_DATA_DIRS"] = str(self.home / "data-dir")
        output = self.home / "app-theme"
        self.run_script("make_app_theme.py", THEMES_DIR / "plain", output, "--icon-theme", "Papirus")
        written = (output / "xdg" / "kdeglobals").read_text().splitlines()
        self.assertEqual(written[:2], ["[Icons][$i]", "Theme=Papirus"])
        self.assertIn("gtk-icon-theme-name=Papirus",
                      (output / "xdg" / "gtk-3.0" / "settings.ini").read_text().splitlines())

    def test_finder_kvantum_polish_light_and_dark_themes(self):
        import xml.etree.ElementTree as ET

        # Light theme (plain) with --accent purple
        light_out = self.home / "app-theme-light"
        self.run_script("make_app_theme.py", THEMES_DIR / "plain", light_out, "--accent", "purple")
        kv_dir = light_out / "share" / "themes" / "DesktopTheme" / "Kvantum"
        light_cfg = configparser.RawConfigParser(strict=False)
        light_cfg.optionxform = str
        light_cfg.read(kv_dir / "DesktopTheme.kvconfig")
        self.assertEqual(light_cfg["ItemView"]["frame.top"], "7")
        self.assertEqual(light_cfg["ItemView"]["text.toggle.inactive.color"],
                         light_cfg["ItemView"]["text.toggle.color"])
        self.assertEqual(light_cfg["Dock"]["interior.element"], "desktopdock")
        self.assertEqual(light_cfg["HeaderSection"]["interior.element"], "desktopheader")
        self.assertEqual(light_cfg["Splitter"]["indicator.size"], "0")
        self.assertEqual(light_cfg["ScrollbarSlider"]["interior.element"], "desktopscroll")
        self.assertEqual(light_cfg["ScrollbarSlider"]["indicator.size"], "0")
        self.assertEqual(light_cfg["GeneralColors"]["highlight.color"].lower(), "#953d96")
        ET.parse(kv_dir / "DesktopTheme.svg")

        # Synthetic dark theme
        dark_theme = self.home / "dark-theme"
        dark_theme.mkdir()
        (dark_theme / "theme.toml").write_text(
            '[theme]\nname = "TestDark"\nformat = 0\n\n'
            '[controls]\n'
            'kvantum_base = "KvMojave"\n'
            'dark = true\n'
            'window_color = "#232325"\n'
            'base_color = "#1c1c1e"\n'
            'text_color = "#f2f2f7"\n'
            'highlight_color = "#0a84ff"\n'
            'highlight_text_color = "#ffffff"\n'
        )
        dark_out = self.home / "app-theme-dark"
        self.run_script("make_app_theme.py", dark_theme, dark_out)
        dark_kv_dir = dark_out / "share" / "themes" / "DesktopTheme" / "Kvantum"
        dark_cfg = configparser.RawConfigParser(strict=False)
        dark_cfg.optionxform = str
        dark_cfg.read(dark_kv_dir / "DesktopTheme.kvconfig")
        self.assertEqual(dark_cfg["ItemView"]["frame.top"], "7")
        self.assertEqual(dark_cfg["ItemView"]["text.toggle.inactive.color"],
                         dark_cfg["ItemView"]["text.toggle.color"])
        self.assertEqual(dark_cfg["Dock"]["interior.element"], "desktopdock")
        self.assertEqual(dark_cfg["HeaderSection"]["interior.element"], "desktopheader")
        self.assertEqual(dark_cfg["Splitter"]["indicator.size"], "0")
        self.assertEqual(dark_cfg["ScrollbarSlider"]["interior.element"], "desktopscroll")
        self.assertEqual(dark_cfg["ScrollbarSlider"]["indicator.size"], "0")
        self.assertEqual(dark_cfg["ToolbarButton"]["interior.element"], "desktoptoolbutton")
        ET.parse(dark_kv_dir / "DesktopTheme.svg")

    def test_dolphin_finder_defaults_written(self):
        import xml.etree.ElementTree as ET

        output = self.home / "app-theme-dolphin"
        self.run_script("make_app_theme.py", THEMES_DIR / "plain", output)

        rc_xml = output / "share" / "kxmlgui5" / "dolphin" / "dolphinui.rc"
        root = ET.parse(rc_xml).getroot()
        self.assertEqual(root.attrib.get("version"), "51")
        self.assertIsNotNone(root.find("MenuBar"))
        toolbar = root.find("ToolBar")
        self.assertIsNotNone(toolbar)
        self.assertEqual(toolbar.attrib.get("iconText"), "icononly")
        actions = [a.attrib.get("name") for a in toolbar.findall("Action")]
        for required in ("go_back", "go_forward", "icons", "details", "url_navigators"):
            self.assertIn(required, actions)
        action_props = {
            a.attrib.get("name"): a.attrib.get("priority")
            for a in root.findall("./ActionProperties/Action")
        }
        self.assertEqual(action_props.get("sort"), "0")
        self.assertEqual(action_props.get("split_view"), "0")

        dolphinrc = configparser.RawConfigParser(strict=False)
        dolphinrc.optionxform = str
        dolphinrc.read(output / "xdg" / "dolphinrc")
        self.assertEqual(dolphinrc["General"]["LockPanels"], "true")
        self.assertEqual(dolphinrc["General"]["ShowSelectionToggle"], "false")
        self.assertEqual(dolphinrc["MainWindow"]["ToolBarsMovable"], "Disabled")
        self.assertEqual(dolphinrc["DetailsMode"]["ExpandableFolders"], "true")


class TestLogGuard(unittest.TestCase):
    """The shell's log keeps repeated lines short, and a shell stuck saying
    one line over and over is ended so keep-running starts it again."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.log = Path(self.folder.name) / "login.log"
        self.pid_file = Path(self.folder.name) / "shell.pid"

    def guard(self, text):
        subprocess.run([sys.executable, SESSION_SOURCE_DIR / "log_guard.py", self.log, self.pid_file],
                       input=text.encode(), check=True, timeout=30)
        return self.log.read_text()

    def test_repeated_lines_are_counted(self):
        log = self.guard("starting\n" + "same\n" * 4 + "done\n")
        self.assertEqual(log, "starting\nsame\nlog_guard: the line above came 3 more times\ndone\n")

    def test_count_comes_at_the_end_too(self):
        log = self.guard("same\n" * 3)
        self.assertEqual(log, "same\nlog_guard: the line above came 2 more times\n")

    def test_stuck_shell_is_ended(self):
        # A stand-in shell: a program named qs, as the real one is.
        shell_program = Path(self.folder.name) / "qs"
        shutil.copy(shutil.which("sleep"), shell_program)
        shell = subprocess.Popen([shell_program, "60"])
        self.addCleanup(shell.kill)
        self.pid_file.write_text(f"{shell.pid}\n")
        log = self.guard("Invalid socket 285\n" * 6000)
        self.assertEqual(shell.wait(timeout=10), -15)
        self.assertIn("seems stuck; starting it again", log)
        self.assertLess(len(log), 1000)

    def test_stuck_shell_saying_two_things_is_ended(self):
        shell_program = Path(self.folder.name) / "qs"
        shutil.copy(shutil.which("sleep"), shell_program)
        shell = subprocess.Popen([shell_program, "60"])
        self.addCleanup(shell.kill)
        self.pid_file.write_text(f"{shell.pid}\n")
        log = self.guard("Invalid socket 285\nInvalid socket 286\n" * 3000)
        self.assertEqual(shell.wait(timeout=10), -15)
        self.assertIn("seems stuck; starting it again", log)

    def test_other_program_is_left_alone(self):
        other = subprocess.Popen(["sleep", "60"])
        self.addCleanup(other.kill)
        self.pid_file.write_text(f"{other.pid}\n")
        self.guard("Invalid socket 285\n" * 6000)
        self.assertIsNone(other.poll())



class TestStartProgram(unittest.TestCase):
    """bin/mavernix-start-program, which starts programs as their own services."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.script = SESSION_SOURCE_DIR / "bin" / "mavernix-start-program"

    def tearDown(self):
        self.folder.cleanup()

    def run_it(self, note, *arguments):
        settings = Path(self.folder.name) / "shell.json"
        settings.write_text(json.dumps({"config": {"session": {"note_program_ends": note}}}))
        return subprocess.run([sys.executable, str(self.script), *arguments], capture_output=True, text=True,
                              env={**os.environ, "DESKTOP_SHELL_SETTINGS": str(settings)})

    def test_switched_off_it_runs_the_program_itself(self):
        result = self.run_it(False, "echo", "echo", "started")
        self.assertEqual((result.returncode, result.stdout), (0, "started\n"))

    def test_it_starts_in_the_entrys_folder(self):
        result = self.run_it(False, "--in", self.folder.name, "pwd", "pwd")
        self.assertEqual(result.stdout.strip(), str(Path(self.folder.name).resolve()))

    def test_ids_are_escaped_for_unit_names(self):
        loader = importlib.machinery.SourceFileLoader("start_program", str(self.script))
        module = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
        loader.exec_module(module)
        self.assertEqual(module.unit_part("org.kde.dolphin"), "org.kde.dolphin")
        self.assertEqual(module.unit_part("google-chrome"), "google\\x2dchrome")
        self.assertEqual(module.how_long(7500), "2 h 5 min")
        self.assertEqual(module.exec_word('my$app "50%" \\'), '"my$$app \\"50%%\\" \\\\"')


class TestMojaveTheme(SessionTestCase):
    """macOS 10.14 Mojave theme generation, archive decoders, and schema checks."""

    def test_apple_lzfse_decodes_raw_and_lzvn(self):
        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import apple_lzfse

        payload = b"Mojave-CoreUI-Test"
        # bvx- uncompressed block (magic, raw_size u32, raw_bytes, bvx$)
        raw_stream = b"bvx-" + len(payload).to_bytes(4, "little") + payload + b"bvx$"
        self.assertEqual(apple_lzfse.decode(raw_stream), payload)

        # bvxn LZVN block: sml_l literals (0xE1..0xEF), lrg_m repeat match (0xF0 + len-16), and sml_m (0xF1..0xFF).
        # Build "AppleMojave!AAAA" + 20x 'A' using sml_l + sml_d(dist=1, len=4) + lrg_m(len=16) + eos
        short = b"AppleMojave!"
        lzvn_body = bytes([0xE0 | len(short)]) + short + b"\x48\x01A" + b"\xf0\x00" + b"\x06"
        expected = short + (b"A" * (1 + 4 + 16))
        lzvn_stream = b"bvxn" + len(expected).to_bytes(4, "little") + len(lzvn_body).to_bytes(4, "little") + lzvn_body + b"bvx$"
        self.assertEqual(apple_lzfse.decode(lzvn_stream), expected)

    def test_pbzx_streaming_mixed_chunks(self):
        import io
        import lzma

        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import installer_image

        part1 = b"chunk-one-xz-" * 20
        part2 = b"chunk-two-raw-" * 10
        comp1 = lzma.compress(part1)
        pbzx_bytes = (
            b"pbzx"
            + (0).to_bytes(8, "big")
            + (0).to_bytes(8, "big") + len(comp1).to_bytes(8, "big") + comp1
            + (0).to_bytes(8, "big") + len(part2).to_bytes(8, "big") + part2
            + (0).to_bytes(8, "big") + (0).to_bytes(8, "big")
        )
        src = io.BytesIO(pbzx_bytes)
        first = src.read(64)
        out = io.BytesIO()

        class SilentReport:
            def fraction(self, _value):
                pass

        installer_image._stream_pbzx(first, src, out, len(pbzx_bytes), SilentReport())
        self.assertEqual(out.getvalue(), part1 + part2)

    def test_identify_distinguishes_sea_lion_and_mojave(self):
        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import import_theme
        import installer_image

        listings = {
            "mavericks.dmg": [
                installer_image.Member("BaseSystem.dmg", 10),
                installer_image.Member("Packages/Essentials.pkg", 20),
            ],
            "Install-OS-X-Yosemite.iso": [
                installer_image.Member("Install OS X Yosemite.app/Contents/SharedSupport/InstallESD.dmg", 40),
            ],
            "El-Capitan-10.11.dmg": [
                installer_image.Member("BaseSystem.dmg", 10),
                installer_image.Member("Packages/Essentials.pkg", 20),
            ],
            "macOS-Sierra-10.12.iso": [
                installer_image.Member("Install macOS Sierra.app/Contents/SharedSupport/InstallESD.dmg", 40),
            ],
            "macOS-High-Sierra-10.13.iso": [
                installer_image.Member("Install macOS High Sierra.app/Contents/SharedSupport/InstallESD.dmg", 40),
            ],
            "mojave-esd.dmg": [
                installer_image.Member("Packages/Core.pkg", 30),
            ],
            "Install-macOS-Catalina.iso": [
                installer_image.Member("Install macOS Catalina.app/Contents/SharedSupport/InstallESD.dmg", 40),
            ],
            "InstallESD.dmg": [
                installer_image.Member("Packages/Core.pkg", 30),
            ],
            "not-macos.iso": [
                installer_image.Member("README.txt", 5),
            ],
        }

        def fake_list(path):
            return listings[Path(path).name]

        dummy_dir = Path(self.folder.name) / "imgs"
        dummy_dir.mkdir(exist_ok=True)
        for name in listings:
            (dummy_dir / name).write_bytes(b"stub")

        self.assertEqual(import_theme.identify(dummy_dir / "mavericks.dmg", list_image=fake_list), "sea-lion")
        self.assertEqual(import_theme.identify(dummy_dir / "Install-OS-X-Yosemite.iso", list_image=fake_list), "yosemite")
        self.assertEqual(import_theme.identify(dummy_dir / "El-Capitan-10.11.dmg", list_image=fake_list), "el-capitan")
        self.assertEqual(import_theme.identify(dummy_dir / "macOS-Sierra-10.12.iso", list_image=fake_list), "sierra")
        self.assertEqual(import_theme.identify(dummy_dir / "macOS-High-Sierra-10.13.iso", list_image=fake_list), "high-sierra")
        self.assertEqual(import_theme.identify(dummy_dir / "mojave-esd.dmg", list_image=fake_list), "mojave")
        self.assertEqual(import_theme.identify(dummy_dir / "Install-macOS-Catalina.iso", list_image=fake_list), "catalina")
        with self.assertRaises(installer_image.InstallerProblem):
            import_theme.identify(dummy_dir / "InstallESD.dmg", list_image=fake_list)
        with self.assertRaises(installer_image.InstallerProblem):
            import_theme.identify(dummy_dir / "not-macos.iso", list_image=fake_list)

        look_order = list(import_theme.read_looks().keys())
        self.assertEqual(
            look_order,
            ["sea-lion", "yosemite", "el-capitan", "sierra", "high-sierra", "mojave", "catalina"],
        )

    def test_catalina_and_high_sierra_coreui_generation_and_icon_fallback(self):
        from PIL import Image

        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import make_icons

        # Catalina System/Applications/ + Music.app resolution
        cat_root = Path(self.folder.name) / "cat-root"
        for rel in ("System/Applications/Preview.app/Contents", "System/Applications/Music.app/Contents"):
            (cat_root / rel).mkdir(parents=True)
            (cat_root / rel / "Info.plist").write_text("<plist/>")
        self.assertEqual(make_icons.resolve_source(cat_root, "Applications/Preview.app"),
                         "System/Applications/Preview.app")
        self.assertEqual(make_icons.resolve_source(cat_root, "Applications/iTunes.app"),
                         "System/Applications/Music.app")

        # Synthetic theme generation for Catalina (DarkAquaAppearance) and High Sierra (DarkAppearance only)
        backend = LOOKS_DIR.parent
        for slug, theme_name, icon_theme, sound_theme, macos_ver, wp_rel, dark_dir in (
            ("catalina", "Catalina", "Catalina", "Catalina", "macOS 10.15 Catalina",
             "System/Library/Desktop Pictures/Catalina.jpg", "dark-aqua-appearance"),
            ("high-sierra", "High Sierra", "HighSierra", "HighSierra", "macOS 10.13 High Sierra",
             "Library/Desktop Pictures/High Sierra.jpg", "dark-appearance"),
        ):
            with self.subTest(look=slug):
                work = Path(self.folder.name) / f"{slug}-work"
                root = work / "root"
                wp_name = Path(wp_rel).name
                (root / wp_rel).parent.mkdir(parents=True)
                (root / "System/Library/Fonts").mkdir(parents=True)
                (root / "System/Library/Sounds").mkdir(parents=True)
                (root / "System/Library/CoreServices/CoreTypes.bundle/Contents/Resources").mkdir(parents=True)
                Image.new("RGB", (64, 36), (120, 160, 200)).save(root / wp_rel)
                Image.new("RGBA", (12, 12), (255, 95, 87, 255)).save(
                    root / "System/Library/CoreServices/CoreTypes.bundle/Contents/Resources/TrashIcon.png"
                )
                for car_dir in ("system-appearance", dark_dir):
                    d = work / "artwork" / car_dir / "assets"
                    d.mkdir(parents=True)
                    Image.new("RGBA", (12, 12), (255, 95, 87, 255)).save(d / "close.png")
                    (work / "artwork" / car_dir / "index.json").write_text(json.dumps([{
                        "name": "close", "source_name": "titlebar_close",
                        "width": 12, "height": 12, "scale": 1,
                        "theme_state": 0, "theme_presentation_state": 0,
                        "file": "assets/close.png",
                    }]))
                    (work / "artwork" / car_dir / "colors.json").write_text(json.dumps({
                        "controlAccentColor": "#0a60ff",
                        "windowBackgroundColor": "#ececec" if car_dir == "system-appearance" else "#323232",
                    }))

                light_out = Path(self.folder.name) / f"themes-{slug}" / slug
                dark_out = Path(self.folder.name) / f"themes-{slug}" / f"{slug}-dark"
                common = ["--theme-name", theme_name, "--icon-theme", icon_theme,
                          "--sound-theme", sound_theme, "--macos-version", macos_ver,
                          "--wallpaper-prefix", theme_name]
                subprocess.run([sys.executable, str(backend / "make_mojave_theme.py"), str(work), str(light_out),
                                "--variant", "light", *common], check=True)
                subprocess.run([sys.executable, str(backend / "make_mojave_theme.py"), str(work), str(dark_out),
                                "--variant", "dark", "--light-theme", str(light_out), *common], check=True)

                for out, expected_name, expected_icon in (
                    (light_out, theme_name, icon_theme),
                    (dark_out, f"{theme_name} Dark", f"{icon_theme}Dark"),
                ):
                    check = self.run_script("check_theme.py", out, may_fail=True)
                    self.assertEqual((check.returncode, check.stdout, check.stderr), (0, "", ""))
                    cfg = tomllib.loads((out / "theme.toml").read_text())
                    self.assertEqual(cfg["theme"]["name"], expected_name)
                    self.assertEqual(cfg["icons"]["theme"], expected_icon)
                    self.assertEqual(cfg["sounds"]["pack"], sound_theme)
                    self.assertEqual(cfg["desktop"]["background"]["image"], f"wallpapers/{wp_name}")

    def test_generated_mojave_themes_pass_check_theme(self):
        from PIL import Image

        work = Path(self.folder.name) / "mojave-work"
        root = work / "root"
        (root / "Library/Desktop Pictures").mkdir(parents=True)
        (root / "System/Library/Fonts").mkdir(parents=True)
        (root / "System/Library/Sounds").mkdir(parents=True)
        (root / "System/Library/CoreServices/CoreTypes.bundle/Contents/Resources").mkdir(parents=True)

        # Synthetic wallpaper + alert sound (only testing theme generator output + schema)
        Image.new("RGB", (64, 36), (180, 200, 220)).save(root / "Library/Desktop Pictures/Mojave.jpg")
        Image.new("RGBA", (12, 12), (255, 95, 87, 255)).save(
            root / "System/Library/CoreServices/CoreTypes.bundle/Contents/Resources/TrashIcon.png"
        )
        for car_dir in ("system-appearance", "dark-appearance"):
            d = work / "artwork" / car_dir / "assets"
            d.mkdir(parents=True)
            Image.new("RGBA", (12, 12), (255, 95, 87, 255)).save(d / "close.png")
            (work / "artwork" / car_dir / "index.json").write_text(json.dumps([{
                "name": "close", "source_name": "titlebar_close",
                "width": 12, "height": 12, "scale": 1,
                "theme_state": 0, "theme_presentation_state": 0,
                "file": "assets/close.png",
            }]))
            (work / "artwork" / car_dir / "colors.json").write_text(json.dumps({
                "controlAccentColor": "#0a60ff",
                "windowBackgroundColor": "#ececec" if car_dir == "system-appearance" else "#323232",
            }))

        light_out = Path(self.folder.name) / "themes" / "mojave"
        dark_out = Path(self.folder.name) / "themes" / "mojave-dark"
        backend = LOOKS_DIR.parent
        subprocess.run([sys.executable, str(backend / "make_mojave_theme.py"), str(work), str(light_out),
                        "--variant", "light"], check=True)
        subprocess.run([sys.executable, str(backend / "make_mojave_theme.py"), str(work), str(dark_out),
                        "--variant", "dark", "--light-theme", str(light_out)], check=True)

        for out in (light_out, dark_out):
            with self.subTest(theme=out.name):
                check = self.run_script("check_theme.py", out, may_fail=True)
                self.assertEqual((check.returncode, check.stdout, check.stderr), (0, "", ""))

        light_cfg = tomllib.loads((light_out / "theme.toml").read_text())
        dark_cfg = tomllib.loads((dark_out / "theme.toml").read_text())
        self.assertEqual(light_cfg["animation"]["notification_list"]["kind"], "slide")
        self.assertEqual(dark_cfg["animation"]["notification_list"]["kind"], "slide")
        self.assertEqual(light_cfg["dock"]["shelf"]["shape"], "box")
        self.assertEqual(dark_cfg["dock"]["shelf"]["shape"], "box")
        self.assertTrue(light_cfg["dock"]["shelf"]["flat_bottom"])
        for cfg in (light_cfg, dark_cfg):
            self.assertEqual(cfg["search"]["placement"], "centered")
            self.assertEqual(cfg["search"]["headings"], "above")
            self.assertEqual(cfg["search"]["header_background"], {"color": "#00000000"})
            self.assertEqual(cfg["search"]["box"]["corner_radius"], 12)
        self.assertEqual(light_cfg["dock"]["shelf"]["background"]["radius"], 5)
        for cfg in (light_cfg, dark_cfg):
            self.assertIsInstance(cfg["dock"]["base"], list)
            self.assertIsInstance(cfg["dock"]["end_padding"], list)
            self.assertIsInstance(cfg["dock"]["magnification_ramp_ms"], list)
            self.assertLessEqual(cfg["dock"]["magnification_reach"], 10)
        self.assertEqual(light_cfg["controls"]["kvantum_base"], "KvMojaveLight")
        self.assertEqual(dark_cfg["controls"]["kvantum_base"], "KvMojave")
        self.assertTrue(dark_cfg["controls"]["dark"])
        self.assertEqual(light_cfg["controls"]["tool_button"]["slice"], [5, 5, 5, 5])
        for cfg in (light_cfg, dark_cfg):
            self.assertRegex(cfg["controls"]["window_color"], r"^#[0-9a-f]{6}$")
            self.assertRegex(cfg["controls"]["text_color"], r"^#[0-9a-f]{6}$")
            self.assertRegex(cfg["controls"]["highlight_color"], r"^#[0-9a-f]{6}$")
            self.assertRegex(cfg["settings"]["overview"]["stripe"], r"^#[0-9a-f]{6}$")
            for line_c in cfg["settings"]["overview"]["line_colors"]:
                self.assertRegex(line_c, r"^#[0-9a-f]{6}$")
            ov = cfg["window_overview"]
            self.assertEqual(ov["stage_scale"], 1.0)
            self.assertEqual(ov["stage_top_share"], 0.0)
            self.assertGreater(ov["stage_blur"], 0)
            self.assertIn("stage_veil", ov)
            self.assertIn("background", ov["strip"])
            self.assertIs(ov["close_button"], False)
            self.assertEqual(ov["selection"]["border"]["color"], "#2e8bf7eb")
            self.assertEqual(ov["selection_reach"], 4)
            self.assertEqual(ov["hover_label"]["background"]["radius"], 5)
            self.assertEqual(cfg["notifications"]["banner"]["heights"], [52, 58, 70])
            self.assertEqual(cfg["panel"]["height"], 24)
            self.assertEqual(len(cfg["panel"]["separator"]), 1)
            self.assertNotEqual(cfg["window"]["frame"]["rim"][0][1:7], "ffffff")
            self.assertEqual(cfg["dock"]["end_padding"], [0.0, 3])
            self.assertEqual(cfg["dock"]["base"], [0.0, 5])
            self.assertEqual(cfg["dock"]["headroom"], 1)
            self.assertEqual(cfg["volume_display"]["segments"]["width"], 9)
            self.assertIn("track_color", cfg["volume_display"]["segments"])
            self.assertEqual(cfg["lock"]["backdrop_veil"], {"color": "#00000000"})
            self.assertEqual(cfg["lock"]["box"]["fill"], {"color": "#00000000"})
            self.assertEqual(cfg["dock"]["shelf"]["height_above_base"], [1.0, 1])
            self.assertEqual(cfg["dock"]["indicator"]["center_height"], 3)

        # Look desktop configs validate via mojave.toml + mojave-dark.toml
        look_mojave = tomllib.loads((LOOKS_DIR / "mojave" / "mojave.toml").read_text())
        look_dark = tomllib.loads((LOOKS_DIR / "mojave" / "mojave-dark.toml").read_text())
        look_sealion = tomllib.loads((LOOKS_DIR / "sea-lion" / "sea-lion.toml").read_text())
        self.assertEqual(look_mojave["theme"], "mojave")
        self.assertEqual(look_dark["based_on"], "mojave")
        self.assertEqual(look_dark["theme"], "mojave-dark")
        self.assertIs(look_mojave["window_overview"]["show_group_icons"], False)
        self.assertIsNot(look_sealion["window_overview"].get("show_group_icons"), False)

        # Every control 1x/@2x slice leaves positive middle crop box for make_app_theme.cut_middles.
        for cfg, td in ((light_cfg, light_out), (dark_cfg, dark_out)):
            for sec, img_k, sl_k in (
                ("button", "normal", "slice"),
                ("text_field", "normal", "slice"),
                ("progress_bar", "track", "track_slice"),
                ("tabs", "normal", "slice"),
                ("tabs", "pane", "pane_slice"),
                ("popup_button", "normal", "slice"),
                ("tool_button", "normal", "slice"),
                ("slider", "track", "track_slice"),
            ):
                top, right, bottom, left = cfg["controls"][sec][sl_k]
                p1 = td / cfg["controls"][sec][img_k]
                p2 = p1.parent / f"{p1.stem}@2x{p1.suffix}"
                for d, p in ((1, p1), (2, p2)):
                    with Image.open(p) as im:
                        w, h = im.size
                    self.assertGreater(w - right * d, left * d)
                    self.assertGreater(h - bottom * d, top * d)
                with Image.open(p1) as im1, Image.open(p2) as im2:
                    self.assertEqual(im2.size, (im1.width * 2, im1.height * 2))

            app_out = Path(self.folder.name) / f"app-theme-{td.name}"
            self.run_script("make_app_theme.py", td, app_out)
            self.assertTrue((app_out / "share/themes/DesktopTheme/gtk-3.0/gtk.css").is_file())
            self.assertTrue((app_out / "share/themes/DesktopTheme/gtk-4.0/gtk.css").is_file())
            self.assertTrue((app_out / "xdg/kdeglobals").is_file())
            if Path("/usr/share/Kvantum").is_dir():
                self.assertTrue((app_out / "share/themes/DesktopTheme/Kvantum/DesktopTheme.kvconfig").is_file())

    def test_carfile_unpremultiplies_ga8_grayscale_alpha(self):
        sys.path.insert(0, str(LOOKS_DIR.parent))
        import carfile
        img = carfile.to_picture(bytes([41, 41]), 1, 1, b" 8AG")
        self.assertEqual(img.getpixel((0, 0)), (255, 255, 255, 41))

    def test_cursor_asset_skips_32_byte_bitmap_header_without_breaking_kcgx(self):
        import struct
        from types import SimpleNamespace
        sys.path.insert(0, str(LOOKS_DIR.parent))
        import make_cursors

        class FakeBinary:
            def __init__(self, symbols, buf):
                self.path = Path("CursorAsset")
                self.symbols = symbols
                self._buf = buf

            def bytes_at(self, address, count):
                return bytes(self._buf[address:address + count])

        buf = bytearray(4096)

        # CursorAsset layout: _cursors -> (cid=1, entry_ptr) -> entry -> bmp_ptr -> 32-byte header + pixels
        cursors_addr = 64
        entry_ptr = 128
        bmp_ptr = 256
        struct.pack_into("<QQQQ", buf, cursors_addr, 1, entry_ptr, 0, 0)
        struct.pack_into("<4dQfIQ", buf, entry_ptr, 9.0, 18.0, 4.0, 9.0, 1, 0.0, 0, 1)
        struct.pack_into("<Q", buf, entry_ptr + 56, bmp_ptr)
        struct.pack_into("<QQdd", buf, bmp_ptr, 9, 18, 4.0, 9.0)
        pixels = bytearray(9 * 18 * 4)
        pixels[0:4] = bytes([10, 20, 30, 255])       # (0, 0) BGRA -> RGBA (30, 20, 10, 255)
        pixels[8 * 4:8 * 4 + 4] = bytes([40, 50, 60, 255])  # (8, 0) BGRA -> RGBA (60, 50, 40, 255)
        buf[bmp_ptr + 32:bmp_ptr + 32 + len(pixels)] = pixels

        ca_cursor = make_cursors.core_graphics_cursor(
            FakeBinary([SimpleNamespace(name="_cursors", address=cursors_addr)], buf),
            "IBeam",
        )
        ca_img = ca_cursor["bitmaps"][0][1][0]
        self.assertEqual(ca_img.size, (9, 18))
        self.assertEqual(ca_img.getpixel((0, 0)), (30, 20, 10, 255))
        self.assertEqual(ca_img.getpixel((8, 0)), (60, 50, 40, 255))

        # Sea Lion _kCGXIBeamCursor layout: 8-byte (<II) header + pixels
        cg_ptr = 1280
        cg_bmp_ptr = 1408
        struct.pack_into("<4d", buf, cg_ptr, 9.0, 18.0, 4.0, 9.0)
        struct.pack_into("<IfQ", buf, cg_ptr + 32, 1, 0.0, 1)
        struct.pack_into("<Q", buf, cg_ptr + 48, cg_bmp_ptr)
        struct.pack_into("<II", buf, cg_bmp_ptr, 9, 18)
        cg_pixels = bytearray(9 * 18 * 4)
        cg_pixels[0:4] = bytes([70, 80, 90, 255])
        buf[cg_bmp_ptr + 8:cg_bmp_ptr + 8 + len(cg_pixels)] = cg_pixels

        cg_cursor = make_cursors.core_graphics_cursor(
            FakeBinary([SimpleNamespace(name="_kCGXIBeamCursor", address=cg_ptr)], buf),
            "IBeam",
        )
        cg_img = cg_cursor["bitmaps"][0][1][0]
        self.assertEqual(cg_img.size, (9, 18))
        self.assertEqual(cg_img.getpixel((0, 0)), (90, 80, 70, 255))

    def test_backlight_and_media_keys_bind_to_shell_actions(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import make_wayfire_config
        plain = tomllib.loads((CONFIG_DIR / "plain.toml").read_text())
        for action, key in (
            ("brightness_up", "KEY_BRIGHTNESSUP"),
            ("brightness_down", "KEY_BRIGHTNESSDOWN"),
            ("media_play_pause", "KEY_PLAYPAUSE"),
            ("media_next", "KEY_NEXTSONG"),
            ("media_previous", "KEY_PREVIOUSSONG"),
        ):
            self.assertEqual(plain["shortcuts"][action], key)
        lines = make_wayfire_config.shortcut_section(plain, {})
        self.assertIn("repeatable_binding_brightness_up = KEY_BRIGHTNESSUP", lines)
        self.assertIn("repeatable_binding_brightness_down = KEY_BRIGHTNESSDOWN", lines)
        self.assertIn("binding_media_play_pause = KEY_PLAYPAUSE", lines)
        self.assertIn("binding_media_next = KEY_NEXTSONG", lines)
        self.assertIn("binding_media_previous = KEY_PREVIOUSSONG", lines)

    def test_refresh_shell_desktops_updates_shell_json_atomically(self):
        sys.path.insert(0, str(LOOKS_DIR.parent))
        self.addCleanup(sys.path.remove, str(LOOKS_DIR.parent))
        import import_theme

        shell_file = Path(self.folder.name) / "shell.json"
        shell_file.write_text(json.dumps({
            "desktops": ["mojave", "plain"],
            "desktops_sharing_choices": ["mojave", "plain"],
            "user_choices_file": "/home/test/.config/mavernix/plain.json",
        }))
        with unittest.mock.patch.dict(os.environ, {"DESKTOP_SHELL_SETTINGS": str(shell_file)}):
            import_theme.refresh_shell_desktops({"desktops": ["catalina", "catalina-dark"]})

        updated = json.loads(shell_file.read_text())
        self.assertEqual(updated["desktops"], ["catalina", "catalina-dark", "mojave", "plain"])
        self.assertEqual(updated["desktops_sharing_choices"], ["catalina", "catalina-dark", "mojave", "plain"])


class TestAppearanceMixAndMatch(SessionTestCase):
    def _import_session_module(self, name):
        # Ensure the test's synthetic `paths` module is loaded first.
        paths_dir = str(Path(self.folder.name))
        added_paths = paths_dir not in sys.path
        if added_paths:
            sys.path.insert(0, paths_dir)
            self.addCleanup(sys.path.remove, paths_dir)
        added_src = str(SESSION_SOURCE_DIR) not in sys.path
        if added_src:
            sys.path.insert(0, str(SESSION_SOURCE_DIR))
            self.addCleanup(sys.path.remove, str(SESSION_SOURCE_DIR))
        sys.modules.pop("paths", None)
        sys.modules.pop(name, None)
        with unittest.mock.patch.dict(os.environ, self.environment):
            return importlib.import_module(name)

    def test_apply_font_family(self):
        themes = self._import_session_module("themes")
        original = {
            "fonts": {
                "interface": {"family": "System Font", "size": 13},
                "window_title": {"family": "Old Face", "size": 14, "bold": True},
                "plain_note": "ignored",
            }
        }
        updated = themes.apply_font_family(original, "Inter")
        self.assertEqual(updated["fonts"]["interface"], {"family": "Inter", "size": 13})
        self.assertEqual(updated["fonts"]["window_title"], {"family": "Inter", "size": 14, "bold": True})
        self.assertEqual(updated["fonts"]["plain_note"], "ignored")
        self.assertEqual(original["fonts"]["interface"]["family"], "System Font")

        self.assertIs(themes.apply_font_family(original, ""), original)
        self.assertIs(themes.apply_font_family(original, "  default  "), original)

    def test_make_shell_config_applies_font_and_preserves_theme_font_family(self):
        choices = self.home / ".config" / "mavernix" / "plain.json"
        choices.parent.mkdir(parents=True, exist_ok=True)
        choices.write_text(json.dumps({"appearance": {"font": "JetBrains Mono"}}))
        output = self.home / "shell.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "plain.toml", output)
        data = json.loads(output.read_text())
        plain_theme = tomllib.loads((THEMES_DIR / "plain" / "theme.toml").read_text())
        expected_raw = plain_theme.get("fonts", {}).get("interface", {}).get("family", "")
        self.assertEqual(data["theme_font_family"], expected_raw)
        for spec in data["theme"].get("fonts", {}).values():
            if isinstance(spec, dict) and "family" in spec:
                self.assertEqual(spec["family"], "JetBrains Mono")

    def test_make_app_theme_font_writes_gtk_and_kde_without_leaking_into_colors(self):
        theme_dir = self.user_theme("font-test", """
[fonts]
interface = { family = "Theme Default Font", size = 16 }

[controls]
kvantum_base = "KvFlatLight"
window_color = "#ececec"
text_color = "#111111"
base_color = "#ffffff"
highlight_color = "#007aff"
highlight_text_color = "#ffffff"
""")
        out_dir = self.home / "app-theme"
        self.run_script("make_app_theme.py", theme_dir, out_dir, "--font", "Cantarell")

        gtk_ini = (out_dir / "xdg" / "gtk-3.0" / "settings.ini").read_text()
        self.assertIn("gtk-font-name=Cantarell 12", gtk_ini)

        kdeglobals = (out_dir / "xdg" / "kdeglobals").read_text()
        self.assertIn("[General]\nfont=Cantarell,12,-1,5,400,0,0,0,0,0", kdeglobals)
        self.assertIn("menuFont=Cantarell,12,-1,5,400,0,0,0,0,0", kdeglobals)
        self.assertIn("toolBarFont=Cantarell,12,-1,5,400,0,0,0,0,0", kdeglobals)
        self.assertIn("smallestReadableFont=Cantarell,10.5,-1,5,400,0,0,0,0,0", kdeglobals)

        colors_file = out_dir / "share" / "color-schemes" / "DesktopTheme.colors"
        self.assertTrue(colors_file.is_file())
        self.assertNotIn("font=", colors_file.read_text())

    def test_make_wayfire_config_writes_title_font_family(self):
        choices = self.home / ".config" / "mavernix" / "plain.json"
        choices.parent.mkdir(parents=True, exist_ok=True)
        choices.write_text(json.dumps({"appearance": {"font": "Noto Sans"}}))
        written = self.home / "plain.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "plain.toml", written)
        settings = configparser.ConfigParser(interpolation=None, strict=False)
        settings.read(written)
        self.assertEqual(settings["themed-decoration"]["title_font_family"], "Noto Sans")

    def test_icon_theme_folders_and_usable_icon_theme_find_sibling_theme_icons(self):
        themes = self._import_session_module("themes")
        active_dir = self.user_theme("active-era", '[icons]\ntheme = "ActiveIcons"\n')
        sibling_dir = self.user_theme("other-era", '[icons]\ntheme = "OtherIcons"\n')
        other_icons = sibling_dir / "share" / "icons" / "OtherIcons"
        other_icons.mkdir(parents=True)
        (other_icons / "index.theme").write_text("[Icon Theme]\nName=Other Icons\nDirectories=48x48\n")

        with unittest.mock.patch.dict(os.environ, self.environment):
            folders = themes.icon_theme_folders(active_dir)
            self.assertIn(sibling_dir / "share" / "icons", folders)
            resolved = themes.usable_icon_theme({"icons": {"theme": "ActiveIcons"}}, active_dir, "OtherIcons")
            self.assertEqual(resolved["icons"]["theme"], "OtherIcons")

    def test_link_theme_share_merges_and_atomically_replaces(self):
        themes = self._import_session_module("themes")
        active = self.user_theme("era-active", "")
        sibling = self.user_theme("era-sibling", "")

        (active / "share" / "icons" / "Shared").mkdir(parents=True)
        (active / "share" / "icons" / "Shared" / "marker").write_text("active")
        (active / "share" / "sounds" / "ActiveSnd").mkdir(parents=True)

        (sibling / "share" / "icons" / "Shared").mkdir(parents=True)
        (sibling / "share" / "icons" / "Shared" / "marker").write_text("sibling")
        (sibling / "share" / "icons" / "SiblingOnly").mkdir(parents=True)
        (sibling / "share" / "sounds" / "SiblingSnd").mkdir(parents=True)

        state_dir = self.home / "state"
        state_dir.mkdir(parents=True)
        state_share = state_dir / "theme-share"
        stale_dir = state_dir / "theme-share.d.999999"
        stale_dir.mkdir()
        state_share.symlink_to(stale_dir.name)

        with unittest.mock.patch.dict(os.environ, self.environment):
            themes.link_theme_share(active, state_share)

        self.assertTrue(state_share.is_symlink())
        self.assertFalse(stale_dir.exists())
        self.assertEqual((state_share / "icons" / "Shared" / "marker").read_text(), "active")
        self.assertTrue((state_share / "icons" / "SiblingOnly").is_symlink())
        self.assertTrue((state_share / "sounds" / "ActiveSnd").is_symlink())
        self.assertTrue((state_share / "sounds" / "SiblingSnd").is_symlink())


class TestGreeterSync(SessionTestCase):
    def _write_shell_fixture(self, desktop="sequoia-dark", theme_bg=None, chosen_pic=None, face_path=None):
        theme_dir = self.user_theme(desktop, "")
        choices_file = self.home / ".config" / "mavernix" / "plain.json"
        choices_file.parent.mkdir(parents=True, exist_ok=True)
        choices = {}
        if chosen_pic is not None:
            choices["desktop"] = {"picture": str(chosen_pic)}
        choices_file.write_text(json.dumps(choices))

        shell_file = self.home / "shell.json"
        settings = {
            "desktop": desktop,
            "theme_directory": str(theme_dir),
            "user_choices_file": str(choices_file),
            "config": {"desktop": {}, "panel": {"clock_format": "h:mm AP"}},
            "theme": {
                "controls": {"dark": desktop.endswith("-dark"), "highlight_color": "#bf5af2"},
                "fonts": {"interface": {"family": "Inter", "size": 13}},
                "desktop": {"background": theme_bg or {"color": "#223344"}},
            },
            "user": {"picture": str(face_path) if face_path else ""},
        }
        shell_file.write_text(json.dumps(settings))
        return shell_file, theme_dir

    def test_sync_explicit_wallpaper_and_metadata(self):
        wp = self.home / "custom.svg"
        wp.parent.mkdir(parents=True, exist_ok=True)
        wp.write_text("<svg/>")
        greeter = self.home / "greeter"
        greeter.mkdir(parents=True, exist_ok=True)
        shell_file, _ = self._write_shell_fixture(desktop="sequoia-dark", chosen_pic=wp)

        self.run_script("sync_greeter.py", shell_file, "--greeter-dir", greeter)
        copied = greeter / "wallpaper.svg"
        self.assertTrue(copied.is_file())
        self.assertEqual(copied.stat().st_mode & 0o777, 0o644)
        self.assertEqual(copied.read_text(), "<svg/>")

        conf = (greeter / "theme.conf.user").read_text()
        self.assertIn(f"wallpaper={copied}", conf)
        self.assertIn("era=modern", conf)
        self.assertIn("dark=true", conf)
        self.assertIn("accent=#bf5af2", conf)
        self.assertIn("font=Inter", conf)

    def test_sync_falls_back_to_theme_bg_and_cleans_stale_wallpaper(self):
        greeter = self.home / "greeter"
        greeter.mkdir(parents=True)
        old_wp = greeter / "wallpaper.svg"
        old_wp.write_text("stale")

        shell_file, theme_dir = self._write_shell_fixture(
            desktop="catalina",
            theme_bg={"image": "wallpapers/day.jpg", "color": "#112233"},
        )
        wp = theme_dir / "wallpapers" / "day.jpg"
        wp.parent.mkdir(parents=True)
        wp.write_bytes(b"fake-jpg")

        self.run_script("sync_greeter.py", shell_file, "--greeter-dir", greeter)
        self.assertFalse(old_wp.exists())
        copied = greeter / "wallpaper.jpg"
        self.assertTrue(copied.is_file())
        self.assertEqual(copied.read_bytes(), b"fake-jpg")
        conf = (greeter / "theme.conf.user").read_text()
        self.assertIn("era=classic", conf)
        self.assertIn("dark=false", conf)

    def test_sync_copies_and_removes_face_avatar(self):
        greeter = self.home / "greeter"
        greeter.mkdir(parents=True)
        face = self.home / ".face"
        face.write_bytes(b"png-bytes")
        shell_file, _ = self._write_shell_fixture(face_path=face)

        self.run_script("sync_greeter.py", shell_file, "--greeter-dir", greeter)
        copied_face = greeter / "face"
        self.assertTrue(copied_face.is_file())
        self.assertEqual(copied_face.stat().st_mode & 0o777, 0o644)
        self.assertEqual(copied_face.read_bytes(), b"png-bytes")

        face.unlink()
        self.run_script("sync_greeter.py", shell_file, "--greeter-dir", greeter)
        self.assertFalse(copied_face.exists())

    def test_sync_exits_cleanly_when_greeter_dir_missing(self):
        shell_file, _ = self._write_shell_fixture()
        missing = self.home / "does-not-exist"
        self.run_script("sync_greeter.py", shell_file, "--greeter-dir", missing)
        self.assertFalse(missing.exists())


class TestRetroOsxThemes(SessionTestCase):
    RETRO_THEMES = ("cheetah", "tiger", "tiger-metal", "snow-leopard", "mountain-lion")

    def _link_retro_themes(self):
        themes_root = self.home / ".local" / "share" / "mavernix" / "themes"
        themes_root.mkdir(parents=True, exist_ok=True)
        for name in self.RETRO_THEMES:
            target = themes_root / name
            if not target.exists():
                target.symlink_to(THEMES_DIR / name)
        return themes_root

    def test_retro_osx_themes_validate_and_translate(self):
        from PIL import Image

        self._link_retro_themes()
        for name in self.RETRO_THEMES:
            with self.subTest(theme=name):
                theme_dir = THEMES_DIR / name
                check = self.run_script("check_theme.py", theme_dir, may_fail=True)
                self.assertEqual((check.returncode, check.stdout, check.stderr), (0, "", ""))

                # Every 1x PNG must have an exact 2x @2x counterpart.
                for png in theme_dir.rglob("*.png"):
                    if png.stem.endswith("@2x"):
                        continue
                    png_2x = png.with_name(f"{png.stem}@2x{png.suffix}")
                    self.assertTrue(png_2x.is_file(), f"Missing {png_2x}")
                    with Image.open(png) as im1, Image.open(png_2x) as im2:
                        self.assertEqual(im2.size, (im1.width * 2, im1.height * 2), png.name)

                # Standalone translation: XDG_DATA_HOME has no imported Mojave.
                cfg_path = CONFIG_DIR / f"{name}.toml"
                app_out = self.home / f"app-{name}"
                shell_out = self.home / f"shell-{name}.json"
                wf_out = self.home / f"wf-{name}.ini"
                self.run_script("make_app_theme.py", theme_dir, app_out)
                self.run_script("make_shell_config.py", cfg_path, shell_out)
                self.run_script("make_wayfire_config.py", cfg_path, wf_out)

                shell_cfg = json.loads(shell_out.read_text())
                expected_shape = "slab" if name in ("snow-leopard", "mountain-lion") else "box"
                self.assertEqual(shell_cfg["theme"]["dock"]["shelf"]["shape"], expected_shape)

    def test_reset_visual_overrides_on_family_switch(self):
        choices_file = self.home / ".config" / "mavernix" / "plain.json"
        choices_file.parent.mkdir(parents=True, exist_ok=True)
        initial = {
            "desktop": {"picture": "/custom/wall.png", "wallpaper_folders": ["/my/walls"]},
            "appearance": {"accent": "purple", "glass_opacity": 0.42, "icon_style": "tinted", "icon_style_tone": "dark"},
            "blur": {"panel_opacity": 0.25, "offset": 3.0},
            "panel": {"translucent_menu_bar": True, "right": ["clock"], "clock_format": "HH:mm"},
            "icons": {"programs": "CustomIcons", "dock_and_menu_bar": "CustomIcons"},
            "sounds": {"pack": "CustomSounds"},
            "settings": {"layout": "sidebar"},
            "dock": {"groups": [["foot"]], "icon_size": 48, "window_reflections": True},
            "display": {"screens": {"DP-1": {"scale": 2}}},
            "hot_corners": {"top_left": "window_overview"},
            "desktop_widgets": {"items": [{"kind": "clock"}]},
        }
        choices_file.write_text(json.dumps(initial))

        # Same family Light -> Dark preserves everything.
        same = self.run_script("user_choices.py", "--reset-visual-on-switch",
                               CONFIG_DIR / "golden-gate.toml", CONFIG_DIR / "golden-gate-dark.toml")
        self.assertEqual(same, "")
        self.assertEqual(json.loads(choices_file.read_text()), initial)

        # Cross-family switch clears visual overrides, preserves workflow/machine state.
        self.run_script("user_choices.py", "--reset-visual-on-switch",
                        CONFIG_DIR / "golden-gate.toml", CONFIG_DIR / "cheetah.toml")
        after = json.loads(choices_file.read_text())
        self.assertEqual(after["desktop"], {"wallpaper_folders": ["/my/walls"]})
        self.assertNotIn("appearance", after)
        self.assertNotIn("blur", after)
        self.assertNotIn("icons", after)
        self.assertNotIn("sounds", after)
        self.assertNotIn("settings", after)
        self.assertEqual(after["panel"], {"clock_format": "HH:mm"})
        self.assertEqual(after["dock"], {"groups": [["foot"]], "icon_size": 48})
        self.assertEqual(after["display"], {"screens": {"DP-1": {"scale": 2}}})
        self.assertEqual(after["hot_corners"], {"top_left": "window_overview"})
        self.assertEqual(after["desktop_widgets"], {"items": [{"kind": "clock"}]})

    def test_preferred_wallpaper_and_icon_sound_fallbacks(self):
        self._link_retro_themes()
        shell_out = self.home / "shell-cheetah.json"
        # Isolate XDG_DATA_DIRS so the live desktop's theme-share doesn't leak in.
        orig_data_dirs = self.environment.get("XDG_DATA_DIRS")
        self.environment["XDG_DATA_DIRS"] = "/usr/local/share:/usr/share"
        try:
            # Without local wallpaper / icon / sound packs, cheetah keeps empty picture (SVG fallback).
            self.run_script("make_shell_config.py", CONFIG_DIR / "cheetah.toml", shell_out)
            data = json.loads(shell_out.read_text())
            self.assertEqual(data["config"]["desktop"].get("picture", ""), "")

            # With preferred wallpaper, OSX10Icons, and MacOS Sounds installed in XDG_DATA_HOME.
            wp = self.home / ".local" / "share" / "mavernix" / "wallpapers" / "10-0_10-1-6k.jpg"
            wp.parent.mkdir(parents=True, exist_ok=True)
            wp.write_bytes(b"fake-jpg")
            osx_icons = self.home / ".local" / "share" / "icons" / "OSX10Icons"
            osx_icons.mkdir(parents=True, exist_ok=True)
            (osx_icons / "index.theme").write_text("[Icon Theme]\nName=OSX10Icons\n")
            mac_sounds = self.home / ".local" / "share" / "sounds" / "MacOS Sounds" / "stereo"
            mac_sounds.mkdir(parents=True, exist_ok=True)
            gg_icons = self.home / ".local" / "share" / "icons" / "GoldenGate"
            gg_icons.mkdir(parents=True, exist_ok=True)
            (gg_icons / "index.theme").write_text("[Icon Theme]\nName=GoldenGate\n")

            self.run_script("make_shell_config.py", CONFIG_DIR / "cheetah.toml", shell_out)
            data = json.loads(shell_out.read_text())
            self.assertEqual(data["config"]["desktop"]["picture"], str(wp))
            self.assertEqual(data["theme_icon_theme"], "OSX10Icons")
            self.assertEqual(data["shell_icon_theme"], "OSX10Icons")
            self.assertEqual(data["theme"]["sounds"]["pack"], "MacOS Sounds")

            # Once Mojave sounds exist, Mojave wins ahead of MacOS Sounds for cheetah.
            (self.home / ".local" / "share" / "sounds" / "Mojave" / "stereo").mkdir(parents=True, exist_ok=True)
            self.run_script("make_shell_config.py", CONFIG_DIR / "cheetah.toml", shell_out)
            data = json.loads(shell_out.read_text())
            self.assertEqual(data["theme"]["sounds"]["pack"], "Mojave")

            # Verify usable_icon_theme picks GoldenGate when present.
            check_py = (
                "import sys; sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[2]); "
                "from themes import usable_icon_theme; "
                "t = usable_icon_theme({'icons': {'theme': 'Adwaita'}}, sys.argv[3], None, "
                "['GoldenGate', 'WhiteSur-light', 'Adwaita']); "
                "print(t['icons']['theme'])"
            )
            res = subprocess.run(
                [sys.executable, "-c", check_py, str(self.environment["PYTHONPATH"]), str(SESSION_SOURCE_DIR), str(THEMES_DIR / "cheetah")],
                env=self.environment, capture_output=True, text=True, check=True,
            )
            self.assertEqual(res.stdout.strip(), "GoldenGate")
        finally:
            if orig_data_dirs is None:
                self.environment.pop("XDG_DATA_DIRS", None)
            else:
                self.environment["XDG_DATA_DIRS"] = orig_data_dirs

    def test_configure_desktop_switch_script_end_to_end(self):
        import shutil

        self._link_retro_themes()
        sess = self.home / "sess"
        sess.mkdir()
        script_copy = sess / "configure-desktop"
        shutil.copy2(SESSION_SOURCE_DIR / "configure-desktop", script_copy)
        # Copy session Python scripts and generated paths.py into sess so paths.sh finds them.
        for py in SESSION_SOURCE_DIR.glob("*.py"):
            shutil.copy2(py, sess / py.name)
        shutil.copy2(Path(self.environment["PYTHONPATH"]) / "paths.py", sess / "paths.py")
        (sess / "paths.sh").write_text(
            f"session_dir={sess}\n"
            f"program_dir={sess}\n"
            f"config_dir={CONFIG_DIR}\n"
            f"user_config_dir={self.home / '.local/share/mavernix/config'}\n"
            "find_desktop_config() {\n"
            "  for folder in \"$user_config_dir\" \"$config_dir\"; do\n"
            "    if [[ -f \"$folder/$1.toml\" ]]; then echo \"$folder/$1.toml\"; return 0; fi\n"
            "  done\n"
            "  return 1\n"
            "}\n"
        )

        choices_file = self.home / ".config" / "mavernix" / "plain.json"
        choices_file.parent.mkdir(parents=True, exist_ok=True)
        choices_file.write_text(json.dumps({
            "appearance": {"glass_opacity": 0.42, "accent": "purple"},
            "dock": {"groups": [["foot"]]},
        }))

        state_dir = self.home / "state"
        state_dir.mkdir()
        (state_dir / "current").write_text(
            f"config={CONFIG_DIR / 'tiger.toml'}\nextra_ini=\nextra_plugins=\n"
        )

        env = dict(self.environment, DESKTOP_NESTED="1")
        result = subprocess.run(
            ["bash", str(script_copy), "switch", str(state_dir), "cheetah"],
            env=env, capture_output=True, text=True,
        )
        # Fails only at restart_shell because no shell.pid exists in the temp state_dir.
        self.assertNotIn("local: can only be used in a function", result.stderr)
        self.assertEqual((self.home / ".config" / "mavernix" / "desktop").read_text().strip(), "cheetah")
        self.assertIn("cheetah.toml", (state_dir / "current").read_text())
        self.assertTrue((state_dir / "shell.json").is_file())
        self.assertTrue((state_dir / "session.ini").is_file())
        updated = json.loads(choices_file.read_text())
        self.assertNotIn("appearance", updated)
        self.assertEqual(updated["dock"], {"groups": [["foot"]]})

    def test_settings_layout_modes_by_macos_era(self):
        import tomllib

        expected_panes = {
            "about", "updates", "dock", "notifications", "search", "datetime", "users", "accounts",
            "printers", "accessibility", "icons", "theme", "desktop", "sound", "trackpad",
            "mouse", "energy", "display", "desktops", "windows", "extensions", "toolkits",
            "network", "bluetooth", "keyboard", "defaults", "startup",
        }

        def load_merged(config_name):
            data = tomllib.loads((CONFIG_DIR / f"{config_name}.toml").read_text())
            base = data.get("based_on")
            if not base or not (CONFIG_DIR / f"{base}.toml").is_file():
                return data
            merged = load_merged(base)
            for k, v in data.items():
                if k == "based_on":
                    continue
                if isinstance(v, dict) and isinstance(merged.get(k), dict):
                    merged[k] = {**merged[k], **v}
                else:
                    merged[k] = v
            return merged

        for name in ("big-sur", "big-sur-dark", "monterey", "monterey-dark"):
            cfg = load_merged(name)
            settings = cfg.get("settings", {})
            self.assertEqual(settings.get("layout"), "hybrid", name)
            groups = settings.get("groups", [])
            flat = [p for g in groups for p in g]
            self.assertEqual(len(flat), len(set(flat)), f"duplicate panes in {name}")
            self.assertEqual(set(flat), expected_panes, f"missing/extra panes in {name}")

        for name in ("sonoma", "sonoma-dark", "sequoia", "sequoia-dark", "tahoe", "tahoe-dark", "golden-gate", "golden-gate-dark"):
            self.assertEqual(load_merged(name).get("settings", {}).get("layout"), "sidebar", name)

        for name in ("cheetah", "tiger", "tiger-metal", "snow-leopard", "mountain-lion", "yosemite", "yosemite-dark"):
            layout = load_merged(name).get("settings", {}).get("layout")
            self.assertNotIn(layout, ("hybrid", "sidebar"), name)

    def test_tiger_metal_window_texture(self):
        import configparser

        self._link_retro_themes()
        out_dir = self.home / "app-theme-out"
        theme_dir = THEMES_DIR / "tiger-metal"
        self.run_script("make_app_theme.py", theme_dir, out_dir)
        kv_dir = out_dir / "share" / "themes" / "DesktopTheme" / "Kvantum"
        kvconfig_text = (kv_dir / "DesktopTheme.kvconfig").read_text(encoding="utf-8")
        kvsvg = (kv_dir / "DesktopTheme.svg").read_text(encoding="utf-8")
        parser = configparser.ConfigParser(interpolation=None)
        parser.read_string(kvconfig_text)
        self.assertEqual(parser.get("%General", "no_window_pattern"), "false")
        for sec in ("Window", "Dialog"):
            self.assertEqual(parser.get(sec, "interior"), "true")
            self.assertEqual(parser.get(sec, "interior.element"), "desktopwindow")
            self.assertEqual(parser.get(sec, "interior.x.patternsize"), "256")
            self.assertEqual(parser.get(sec, "interior.y.patternsize"), "256")
        self.assertEqual(parser.get("Toolbar", "interior.x.patternsize"), "256")
        self.assertEqual(parser.get("Toolbar", "interior.y.patternsize"), "0")
        self.assertIn('id="desktopwindow-normal"', kvsvg)
        for ver in ("gtk-3.0", "gtk-4.0"):
            gtk_dir = out_dir / "share" / "themes" / "DesktopTheme" / ver
            css = (gtk_dir / "gtk.css").read_text(encoding="utf-8")
            self.assertIn("brushed-metal.png", css)
            self.assertIn("background-repeat: repeat;", css)
            self.assertIn("background-size: 256px 256px;", css)
            self.assertNotIn("toolbar, .toolbar {\n  background-image: linear-gradient", css)
            self.assertTrue((gtk_dir / "assets" / "brushed-metal.png").is_file())

    def test_find_theme_invalidates_digest_cache_on_change(self):
        user_themes = self.home / ".local" / "share" / "mavernix" / "themes"
        base_dir = user_themes / "cache-test-base"
        child_dir = user_themes / "cache-test-child"
        (base_dir / "images").mkdir(parents=True, exist_ok=True)
        child_dir.mkdir(parents=True, exist_ok=True)
        (base_dir / "theme.toml").write_text('[theme]\nname = "Base"\nformat = 0\n', encoding="utf-8")
        asset = base_dir / "images" / "sample.png"
        asset.write_bytes(b"v1")
        (child_dir / "theme.toml").write_text(
            'based_on = "cache-test-base"\n[theme]\nname = "Child"\nformat = 0\n',
            encoding="utf-8",
        )

        env = {
            **self.environment,
            "XDG_CACHE_HOME": str(self.home / ".cache"),
            "PYTHONPATH": f"{self.environment['PYTHONPATH']}:{SESSION_SOURCE_DIR}",
        }

        def resolve_child():
            proc = subprocess.run(
                [sys.executable, "-c", "import themes; print(themes.find_theme('cache-test-child'))"],
                env=env, capture_output=True, text=True, check=True,
            )
            return Path(proc.stdout.strip())

        first = resolve_child()
        self.assertEqual(first.name, "cache-test-child")
        self.assertTrue((first / "theme.toml").is_file())

        # Modify asset in the base theme with new content & size.
        asset.write_bytes(b"version-two-longer")
        second = resolve_child()
        self.assertEqual(second.name, "cache-test-child")
        self.assertNotEqual(first, second)
        self.assertFalse(first.exists())
        self.assertTrue((second / "theme.toml").is_file())

    def test_find_theme_applies_user_theme_overrides(self):
        user_themes = self.home / ".local" / "share" / "mavernix" / "themes"
        overrides = self.home / ".local" / "share" / "mavernix" / "theme-overrides"

        base_dir = user_themes / "override-base"
        child_dir = user_themes / "override-child"
        grandchild_dir = user_themes / "override-grandchild"
        (base_dir / "images").mkdir(parents=True, exist_ok=True)
        child_dir.mkdir(parents=True, exist_ok=True)
        (grandchild_dir / "images").mkdir(parents=True, exist_ok=True)

        (base_dir / "theme.toml").write_text('[theme]\nname = "Base"\nformat = 0\n', encoding="utf-8")
        (base_dir / "images" / "panel-logo.png").write_bytes(b"base-logo")
        (base_dir / "images" / "other.png").write_bytes(b"other")

        (child_dir / "theme.toml").write_text(
            'based_on = "override-base"\n[theme]\nname = "Child"\nformat = 0\n',
            encoding="utf-8",
        )
        (grandchild_dir / "theme.toml").write_text(
            'based_on = "override-child"\n[theme]\nname = "Grandchild"\nformat = 0\n',
            encoding="utf-8",
        )
        (grandchild_dir / "images" / "panel-logo.png").write_bytes(b"grandchild-logo")

        base_override = overrides / "override-base"
        (base_override / "images").mkdir(parents=True, exist_ok=True)
        (base_override / "images" / "panel-logo.png").write_bytes(b"user-apple-base")
        (base_override / "theme.toml").write_text(
            '[theme]\nname = "Poison"\nformat = 0\n',
            encoding="utf-8",
        )

        env = {
            **self.environment,
            "XDG_CACHE_HOME": str(self.home / ".cache"),
            "PYTHONPATH": f"{self.environment['PYTHONPATH']}:{SESSION_SOURCE_DIR}",
        }

        def resolve(name):
            proc = subprocess.run(
                [sys.executable, "-c", f"import themes; print(themes.find_theme({name!r}))"],
                env=env, capture_output=True, text=True, check=True,
            )
            return Path(proc.stdout.strip())

        # 1. Standalone base theme picks up asset override without poisoning theme.toml.
        resolved_base = resolve("override-base")
        self.assertNotEqual(resolved_base, base_dir)
        self.assertEqual((resolved_base / "images" / "panel-logo.png").read_bytes(), b"user-apple-base")
        self.assertEqual((resolved_base / "images" / "other.png").read_bytes(), b"other")
        self.assertIn('name = "Base"', (resolved_base / "theme.toml").read_text(encoding="utf-8"))
        self.assertNotIn("Poison", (resolved_base / "theme.toml").read_text(encoding="utf-8"))

        # 2. Child with no image of its own inherits parent's override.
        resolved_child = resolve("override-child")
        self.assertEqual((resolved_child / "images" / "panel-logo.png").read_bytes(), b"user-apple-base")

        # 3. Grandchild with its own image beats parent override, and its own override wins over both.
        resolved_gc_1 = resolve("override-grandchild")
        self.assertEqual((resolved_gc_1 / "images" / "panel-logo.png").read_bytes(), b"grandchild-logo")

        gc_override = overrides / "override-grandchild"
        (gc_override / "images").mkdir(parents=True, exist_ok=True)
        gc_logo = gc_override / "images" / "panel-logo.png"
        gc_logo.write_bytes(b"user-apple-grandchild")

        resolved_gc_2 = resolve("override-grandchild")
        self.assertNotEqual(resolved_gc_1, resolved_gc_2)
        self.assertEqual((resolved_gc_2 / "images" / "panel-logo.png").read_bytes(), b"user-apple-grandchild")

        # 4. Removing the override restores the original asset and invalidates the cache.
        gc_logo.unlink()
        resolved_gc_3 = resolve("override-grandchild")
        self.assertNotEqual(resolved_gc_2, resolved_gc_3)
        self.assertEqual((resolved_gc_3 / "images" / "panel-logo.png").read_bytes(), b"grandchild-logo")

    def test_dynamic_wallpaper_xmp_and_reset_keys(self):
        import base64
        import plistlib
        import import_dynamic_heic

        solar_b64 = base64.b64encode(plistlib.dumps({
            "ap": {"l": 0, "d": 2},
            "si": [
                {"i": 0, "a": 50.0, "z": 180.0},
                {"i": 1, "a": 10.0, "z": 260.0},
                {"i": 2, "a": -25.0, "z": 350.0},
            ],
        }, fmt=plistlib.FMT_BINARY)).decode("ascii")
        xmp_attr = f'<rdf:Description apple_desktop:solar="{solar_b64}" />'
        parsed_solar = import_dynamic_heic.parse_apple_desktop_xmp(xmp_attr)
        self.assertIsNotNone(parsed_solar)
        self.assertEqual(parsed_solar["kind"], "solar")
        self.assertEqual(parsed_solar["light_index"], 0)
        self.assertEqual(parsed_solar["dark_index"], 2)
        self.assertEqual(len(parsed_solar["entries"]), 3)

        h24_b64 = base64.b64encode(plistlib.dumps({
            "ap": {"l": 1, "d": 0},
            "ti": [{"i": 0, "t": 0.0}, {"i": 1, "t": 0.5}],
        }, fmt=plistlib.FMT_BINARY)).decode("ascii")
        xmp_elem = (
            '<x:xmpmeta xmlns:x="adobe:ns:meta/">'
            '<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
            '<rdf:Description xmlns:apple_desktop="http://ns.apple.com/namespace/1.0/">'
            f'<apple_desktop:h24>{h24_b64}</apple_desktop:h24>'
            '</rdf:Description></rdf:RDF></x:xmpmeta>'
        )
        parsed_h24 = import_dynamic_heic.parse_apple_desktop_xmp(xmp_elem)
        self.assertEqual(parsed_h24["kind"], "h24")
        self.assertEqual(parsed_h24["light_index"], 1)
        self.assertEqual(parsed_h24["entries"][1]["t"], 0.5)

        apr_b64 = base64.b64encode(plistlib.dumps({"l": 0, "d": 1}, fmt=plistlib.FMT_BINARY)).decode("ascii")
        parsed_apr = import_dynamic_heic.parse_apple_desktop_xmp(f'<rdf:Description apple_desktop:apr="{apr_b64}" />')
        self.assertEqual(parsed_apr["kind"], "pair")
        self.assertEqual(parsed_apr["light_index"], 0)
        self.assertEqual(parsed_apr["dark_index"], 1)

        import user_choices
        self.assertIn("dynamic_source", user_choices.VISUAL_OVERRIDE_KEYS["desktop"])
        self.assertIn("dynamic_mode", user_choices.VISUAL_OVERRIDE_KEYS["desktop"])

    def test_security_phase39b_guards(self):
        import themes
        import user_choices
        self.assertIsNone(themes.theme_directory("../etc"))
        self.assertIsNone(themes.theme_directory("/etc"))
        self.assertIsNone(themes.theme_directory("a/b"))
        self.assertIsNone(user_choices.find_desktop_config("../plain"))
        self.assertIsNone(user_choices.find_desktop_config("/etc/passwd"))

        # make_wayfire_config rejects newline injection in cursors.theme
        import make_wayfire_config
        with self.assertRaises(SystemExit):
            make_wayfire_config.input_section({}, {"cursors": {"theme": "x\n[autostart]\nevil = id"}})

        # make_wayfire_config rejects newline injection in command run args
        with self.assertRaises(SystemExit):
            make_wayfire_config.command_lines(
                {"commands": {"a": {"key": "<super> x", "run": ["echo", "ok\n[autostart]\nevil = id"]}}})

        # sync_greeter rejects non-image extensions and symlinks
        self.home.mkdir(parents=True, exist_ok=True)
        bad = self.home / "secret.txt"
        bad.write_text("not an image")
        greeter = self.home / "greeter-sec"
        greeter.mkdir()
        shell_file = self.home / "shell-sec.json"
        shell_file.write_text(json.dumps({
            "desktop": "plain",
            "theme_directory": str(self.home),
            "config": {"desktop": {"picture": str(bad)}},
            "theme": {"controls": {}, "fonts": {"interface": {"family": "Sans"}}, "desktop": {}},
        }))
        self.run_script("sync_greeter.py", shell_file, "--greeter-dir", greeter)
        self.assertFalse((greeter / "wallpaper.img").exists())
        self.assertEqual(list(greeter.glob("wallpaper.*")), [])

        link = self.home / "link.png"
        link.symlink_to(bad)
        shell_file.write_text(json.dumps({
            "desktop": "plain",
            "theme_directory": str(self.home),
            "config": {"desktop": {"picture": str(link)}},
            "theme": {"controls": {}, "fonts": {"interface": {"family": "Sans"}}, "desktop": {}},
        }))
        self.run_script("sync_greeter.py", shell_file, "--greeter-dir", greeter)
        self.assertEqual(list(greeter.glob("wallpaper.*")), [])

    def test_security_phase39d_guards(self):
        import io
        import struct
        import subprocess
        import tomllib
        import apple_lzfse
        import artfile
        import carfile
        import import_theme
        import installer_image
        import macho
        import make_icons
        import make_mojave_theme

        # make_icons rejects traversal in bundle IDs and Info.plist icon names
        for bad_id in ("../../evil", "a/b", "..", ".", "bad\0id", ""):
            with self.assertRaises(ValueError):
                make_icons._validate_bundle_id(bad_id)

        fake_bundle = self.home / "Evil.app"
        (fake_bundle / "Contents" / "Resources").mkdir(parents=True)
        import plistlib
        (fake_bundle / "Contents" / "Info.plist").write_bytes(
            plistlib.dumps({"CFBundleIconFile": "../../../etc/passwd"}))
        with self.assertRaises(SystemExit):
            make_icons.icns_file_for(self.home, "Evil.app")
        self.assertIsNone(make_icons.icns_file_for(self.home, "Evil.app", allow_missing=True))

        # installer_image rejects unsafe archive member paths
        for bad_member in ("../evil", "a/../../b", "-flag", "@list", "/etc/passwd", "a\nb", "a\0b", ""):
            with self.assertRaises(installer_image.InstallerProblem):
                installer_image._validate_archive_member(bad_member)

        # installer_image rejects oversized PBZX chunks
        class DummyReport:
            def fraction(self, _):
                pass
        oversized_hdr = b"pbzx" + b"\0" * 8 + struct.pack(">QQ", 0, installer_image.MAX_PBZX_CHUNK_BYTES + 1)
        with self.assertRaises(installer_image.InstallerProblem):
            installer_image._stream_pbzx(oversized_hdr, io.BytesIO(b""), io.BytesIO(), 100, DummyReport())

        # carfile rejects BOM tree cycles and invalid row-coded run counts
        store = object.__new__(carfile.BomStore)
        tree_hdr = carfile.TREE_HEADER.pack(b"tree", 1, 1, 64, 0, 0)
        leaf_loop = carfile.TREE_PAGE.pack(1, 0, 1, 0)
        store.named = {"T": 0}
        store.blocks = [(0, len(tree_hdr)), (len(tree_hdr), len(leaf_loop))]
        store.data = tree_hdr + leaf_loop
        with self.assertRaises(SystemExit):
            store.tree("T")

        row_payload = carfile.ROW_CODED_HEADER.pack(4, 2, 1) + struct.pack("<II", carfile.ROW_CODED_HEADER.size + 4, 999)
        with self.assertRaises(SystemExit):
            carfile.decode_row_coded(row_payload, 2, 1)

        # apple_lzfse rejects bvx2 header_size == 0 instead of looping forever
        bad_bvx2 = b"bvx2" + struct.pack("<I3Q", 16, 0, 0, 0)
        with self.assertRaises(apple_lzfse.LzfseError):
            apple_lzfse.decode(bad_bvx2)

        # macho rejects load command with command_size == 0 instead of looping forever
        bad_macho = struct.pack("<IIIIIIII", 0xFEEDFACF, 0, 0, 0, 1, 8, 0, 0) + struct.pack("<II", 1, 0)
        macho_path = self.home / "bad.macho"
        macho_path.write_bytes(bad_macho)
        with self.assertRaises(ValueError):
            macho.MachO(macho_path)

        # artfile sanitizes path-traversal tag names into output_dir
        tag_name = b"../../pwn\0"
        tag_desc = artfile.TAG_DESCRIPTOR.pack(0, 1)
        img_desc = artfile.IMAGE_DESCRIPTOR.pack(0, 1, 0, 0, 0, 0, 0, 0, 0)
        art_hdr = artfile.ART_HEADER.pack(1, 1, *([0] * 12), 0, 1, 0, 0, 1, 0, 0, 0)
        art_rec = art_hdr + b"\x00\x00\x00\xff"
        off_tag_desc = artfile.MASTER_HEADER.size
        off_tag_names = off_tag_desc + len(tag_desc)
        off_img_desc = off_tag_names + len(tag_name)
        off_img_rec = off_img_desc + len(img_desc)
        art_bytes = (artfile.MASTER_HEADER.pack(1, 8, 1, off_tag_desc, off_tag_names, off_img_desc, off_img_rec)
                     + tag_desc + tag_name + img_desc + art_rec)
        art_path = self.home / "ArtFile.bin"
        art_path.write_bytes(art_bytes)
        art_out = self.home / "art-out"
        artfile.decode(art_path, art_out)
        written_pngs = list(art_out.glob("*.png"))
        self.assertEqual(len(written_pngs), 1)
        self.assertNotIn("..", written_pngs[0].name)
        self.assertNotIn("/", written_pngs[0].name)
        self.assertFalse((self.home / "pwn.png").exists())

        # make_mojave_theme escapes quotes/newlines and emits valid TOML
        class EmptyCatalog:
            def color(self, _):
                return None
        palette = make_mojave_theme.build_palette(
            "light", {"system": EmptyCatalog()}, theme_name='Evil"\n[evil]\nx="1',
            icon_theme="Mojave", macos_version="10.14\n#bad")
        toml_text = make_mojave_theme.build_theme_text(
            "light", palette, 'Bad"Font\n[pwn]', (12, 12), {}, {}, 'pic"\n[evil].jpg', sound_theme='Snd"\n1')
        parsed = tomllib.loads(toml_text)
        self.assertEqual(parsed["fonts"]["interface"]["family"], 'Bad"Font\n[pwn]')
        self.assertNotIn("evil", parsed)
        self.assertNotIn("pwn", parsed)

        # import_theme _verify_staging_tree allows internal dark->light links, rejects escaping links and symlinked theme.toml
        staging = self.home / "staging-sec"
        light = staging / "Mojave"
        dark = staging / "Mojave-Dark"
        (light / "fonts").mkdir(parents=True)
        dark.mkdir(parents=True)
        (light / "theme.toml").write_text("[theme]\nname='Mojave'\n")
        (dark / "theme.toml").write_text("[theme]\nname='Mojave-Dark'\n")
        (dark / "fonts").symlink_to("../Mojave/fonts")
        import_theme._verify_staging_tree(staging, light)
        import_theme._verify_staging_tree(staging, dark)

        evil_theme = staging / "Evil"
        evil_theme.mkdir()
        (evil_theme / "theme.toml").write_text("[theme]\nname='Evil'\n")
        (evil_theme / "leak").symlink_to("/etc/passwd")
        with self.assertRaises(installer_image.InstallerProblem):
            import_theme._verify_staging_tree(staging, evil_theme)

        sym_toml = staging / "SymToml"
        sym_toml.mkdir()
        (sym_toml / "theme.toml").symlink_to("../Mojave/theme.toml")
        with self.assertRaises(installer_image.InstallerProblem):
            import_theme._verify_staging_tree(staging, sym_toml)

        # import_theme sandbox blocks reading $HOME sentinel files when bwrap is available
        if import_theme.sandbox_works():
            sentinel = Path.home() / f".mavernix-bwrap-probe-{os.getpid()}"
            try:
                sentinel.write_text("secret")
                cmd = import_theme.sandboxed(["test", "!", "-e", str(sentinel)], [])
                res = subprocess.run(cmd, capture_output=True)
                self.assertEqual(res.returncode, 0, f"sandbox exposed {sentinel}: {res.stderr!r}")
            finally:
                sentinel.unlink(missing_ok=True)

    def test_start_desktop_non_tty_trap_registers_cleanly(self):
        import shutil

        self._link_retro_themes()
        sess = self.home / "sess-start"
        sess.mkdir()
        start_copy = sess / "start-desktop"
        shutil.copy2(SESSION_SOURCE_DIR / "start-desktop", start_copy)
        cfg_copy = sess / "configure-desktop"
        shutil.copy2(SESSION_SOURCE_DIR / "configure-desktop", cfg_copy)
        for py in SESSION_SOURCE_DIR.glob("*.py"):
            shutil.copy2(py, sess / py.name)
        shutil.copy2(Path(self.environment["PYTHONPATH"]) / "paths.py", sess / "paths.py")
        (sess / "portals").mkdir()
        (sess / "portals" / "wayfire-portals.conf").write_text("[preferred]\ndefault=gtk\n")
        (sess / "kded6rc").write_text("")
        (sess / "paths.sh").write_text(
            f"session_dir={sess}\n"
            f"program_dir={sess}\n"
            f"shell_dir={sess}\n"
            f"config_dir={CONFIG_DIR}\n"
            f"user_config_dir={self.home / '.local/share/mavernix/config'}\n"
            f"compositor_plugin_dir={sess}\n"
            f"compositor_metadata_dir={sess}\n"
            f"qml_module_dir={sess}\n"
            "find_desktop_config() {\n"
            "  for folder in \"$user_config_dir\" \"$config_dir\"; do\n"
            "    if [[ -f \"$folder/$1.toml\" ]]; then echo \"$folder/$1.toml\"; return 0; fi\n"
            "  done\n"
            "  return 1\n"
            "}\n"
        )

        # Stub wayfire so start-desktop can exec it without starting a real compositor.
        bin_dir = self.home / "fake-bin"
        bin_dir.mkdir()
        marker = self.home / "wayfire-ran"
        wayfire_stub = bin_dir / "wayfire"
        wayfire_stub.write_text(f"#!/bin/sh\necho \"$@\" > {marker}\nexit 0\n")
        wayfire_stub.chmod(0o755)

        state_dir = self.home / "state-start"
        env = dict(
            self.environment,
            DESKTOP_STATE_DIR=str(state_dir),
            PATH=f"{bin_dir}:{os.environ.get('PATH', '')}",
        )
        result = subprocess.run(
            ["bash", str(start_copy), "tiger"],
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.assertEqual(result.returncode, 0, f"stderr={result.stderr}\nlog={(state_dir / 'start-messages.log').read_text() if (state_dir / 'start-messages.log').exists() else ''}")
        start_log = (state_dir / "start-messages.log").read_text()
        self.assertNotIn("invalid signal specification", start_log)
        self.assertTrue(marker.is_file(), "start-desktop did not reach exec wayfire")

    def test_make_app_theme_era_scrollbars(self):
        import xml.etree.ElementTree as ET

        cheetah_out = self.home / "app-theme-cheetah-sb"
        self.run_script("make_app_theme.py", THEMES_DIR / "cheetah", cheetah_out)
        c_kv_dir = cheetah_out / "share" / "themes" / "DesktopTheme" / "Kvantum"
        c_cfg = configparser.RawConfigParser(strict=False)
        c_cfg.optionxform = str
        c_cfg.read(c_kv_dir / "DesktopTheme.kvconfig")
        self.assertEqual(c_cfg["%General"]["scroll_width"], "12")
        self.assertEqual(c_cfg["%General"]["transient_scrollbar"], "false")
        self.assertEqual(c_cfg["ScrollbarSlider"]["interior.element"], "desktopscroll")
        self.assertEqual(c_cfg["ScrollbarSlider"]["indicator.size"], "0")
        ET.parse(c_kv_dir / "DesktopTheme.svg")
        c_gtk = (cheetah_out / "share" / "themes" / "DesktopTheme" / "gtk-3.0" / "gtk.css").read_text()
        self.assertIn("scrollbar slider", c_gtk)
        self.assertIn("linear-gradient(to right,", c_gtk)

        tahoe_theme = self.home / "tahoe-theme"
        tahoe_theme.mkdir()
        (tahoe_theme / "theme.toml").write_text(
            '[theme]\nname = "Tahoe"\nformat = 0\n\n'
            '[controls]\n'
            'kvantum_base = "KvFlatLight"\n'
            'dark = false\n'
            'window_color = "#f2f3f7"\n'
            'base_color = "#ffffff"\n'
            'text_color = "#1c1c1e"\n'
            'highlight_color = "#007aff"\n'
            'highlight_text_color = "#ffffff"\n'
        )
        tahoe_out = self.home / "app-theme-tahoe-sb"
        self.run_script("make_app_theme.py", tahoe_theme, tahoe_out)
        t_kv_dir = tahoe_out / "share" / "themes" / "DesktopTheme" / "Kvantum"
        t_cfg = configparser.RawConfigParser(strict=False)
        t_cfg.optionxform = str
        t_cfg.read(t_kv_dir / "DesktopTheme.kvconfig")
        self.assertEqual(t_cfg["%General"]["scroll_width"], "10")
        self.assertEqual(t_cfg["%General"]["transient_scrollbar"], "true")
        self.assertEqual(t_cfg["ScrollbarSlider"]["interior.element"], "desktopscroll")
        self.assertEqual(t_cfg["ScrollbarSlider"]["indicator.size"], "0")
        ET.parse(t_kv_dir / "DesktopTheme.svg")
        t_gtk = (tahoe_out / "share" / "themes" / "DesktopTheme" / "gtk-3.0" / "gtk.css").read_text()
        self.assertIn("scrollbar slider", t_gtk)
        self.assertIn("rgba(0, 0, 0, 0.22)", t_gtk)

        ml_out = self.home / "app-theme-ml-sb"
        self.run_script("make_app_theme.py", THEMES_DIR / "mountain-lion", ml_out)
        ml_cfg = configparser.RawConfigParser(strict=False)
        ml_cfg.optionxform = str
        ml_cfg.read(ml_out / "share" / "themes" / "DesktopTheme" / "Kvantum" / "DesktopTheme.kvconfig")
        self.assertEqual(ml_cfg["%General"]["scroll_width"], "10")
        self.assertEqual(ml_cfg["%General"]["transient_scrollbar"], "true")
        ml_gtk = (ml_out / "share" / "themes" / "DesktopTheme" / "gtk-3.0" / "gtk.css").read_text()
        self.assertIn("rgba(0, 0, 0, 0.34)", ml_gtk)


class Phase0ThemeFoundationTest(SessionTestCase):
    def test_based_on_fallback_without_and_with_mojave(self):
        # Without mojave imported, sequoia and tahoe still resolve via modern / modern-light.
        out = self.home / "tahoe-shell.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "tahoe.toml", out)
        data = json.loads(out.read_text())
        self.assertEqual(data["theme"]["theme"]["name"], "Tahoe")
        self.assertEqual(data["config"]["desktop_menus"]["name"], "Finder")
        labels = [e.get("label") for e in data["config"]["panel"]["logo_menu"] if "label" in e]
        self.assertIn("About This Mac", labels)
        self.assertIn("System Settings…", labels)
        self.assertNotIn("Dock", labels)
        lock_entry = next(e for e in data["config"]["panel"]["logo_menu"] if e.get("label") == "Lock Screen")
        self.assertEqual(lock_entry["shortcut"], ["Control", "Super", "Q"])
        self.assertEqual(data["config"]["shortcuts"]["lock"], "<ctrl> <super> KEY_Q")
        self.assertEqual(data["config"]["commands"]["log_out"]["key"], "<shift> <super> KEY_Q")
        # User choices still share plain.json.
        self.assertEqual(Path(data["user_choices_file"]).name, "plain.json")

        # When mojave IS imported, sequoia's explicit overrides still fix Mojave drift.
        self.import_mojave()
        out2 = self.home / "sequoia-shell.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "sequoia.toml", out2)
        data2 = json.loads(out2.read_text())
        self.assertEqual(data2["config"]["desktop_menus"]["name"], "Finder")
        labels2 = [e.get("label") for e in data2["config"]["panel"]["logo_menu"] if "label" in e]
        self.assertIn("About This Mac", labels2)
        self.assertIn("System Settings…", labels2)
        self.assertNotIn("Dock", labels2)
        self.assertEqual(data2["config"]["shortcuts"]["lock"], "<ctrl> <super> KEY_Q")

    def import_mojave(self):
        for theme in ("mojave", "mojave-dark"):
            dst = self.home / ".local" / "share" / "mavernix" / "themes" / theme
            dst.mkdir(parents=True, exist_ok=True)
            (dst / "theme.toml").write_text(f'based_on = "plain"\n\n[theme]\nname = "{theme}"\nformat = 0\n')
        cfg_dst = self.home / ".local" / "share" / "mavernix" / "config"
        cfg_dst.mkdir(parents=True, exist_ok=True)
        for desktop in ("mojave", "mojave-dark"):
            shutil.copyfile(LOOKS_DIR / "mojave" / f"{desktop}.toml", cfg_dst / f"{desktop}.toml")

    def test_shipped_themes_pass_check_theme(self):
        for name in ("plain", "cheetah", "tiger", "snow-leopard", "modern-light", "modern-dark",
                     "sequoia", "sequoia-dark", "tahoe", "tahoe-dark"):
            with self.subTest(theme=name):
                self.run_script("check_theme.py", THEMES_DIR / name)

    def test_apply_accent_color_updates_about_and_help_search(self):
        sys.path.insert(0, str(Path(self.folder.name)))
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import themes
        raw = {
            "theme": {"name": "Tahoe"},
            "controls": {"dark": False, "highlight_color": "#007aff"},
            "about": {"accent_color": "#007aff"},
            "help_search": {"focus_border_color": "#007aff"},
        }
        updated = themes.apply_accent_color(raw, "purple")
        self.assertEqual(updated["about"]["accent_color"], "#953d96")
        self.assertEqual(updated["help_search"]["focus_border_color"], "#953d96")

    def test_write_interface_settings_gnome_accent(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import write_interface_settings
        theme = {"controls": {"dark": False, "highlight_color": "#953d96"}}
        vals = write_interface_settings.wanted_interface_values(theme, {"appearance": {"accent": "graphite"}})
        self.assertEqual(vals["accent-color"], "slate")
        vals_default = write_interface_settings.wanted_interface_values(theme, {"appearance": {"accent": "default"}})
        self.assertNotIn("accent-color", vals_default)

    def test_sync_greeter_symlinks_dynamic_pack_and_escape_rejection(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import sync_greeter

        greeter = self.home / "greeter"
        greeter.mkdir(parents=True, exist_ok=True)
        theme_root = self.home / ".local" / "share" / "mavernix" / "themes" / "demo"
        (theme_root / "images").mkdir(parents=True)
        real_wp = theme_root / "images" / "bg.png"
        real_wp.write_bytes(b"\x89PNG\r\n\x1a\n" + b"0" * 32)
        joined_dir = self.home / "joined"
        (joined_dir / "images").mkdir(parents=True)
        (joined_dir / "images" / "bg.png").symlink_to(real_wp)

        env_patch = {"HOME": str(self.home), "XDG_DATA_HOME": str(self.home / ".local" / "share")}
        with unittest.mock.patch.dict(os.environ, env_patch):
            settings_file = self.home / "shell.json"
            settings_file.write_text(json.dumps({
                "theme_directory": str(joined_dir),
                "theme": {"desktop": {"background": {"image": "images/bg.png"}}},
                "config": {"desktop": {}},
                "desktop": "tahoe",
            }))
            sync_greeter.sync(settings_file, greeter)
            self.assertTrue((greeter / "wallpaper.png").is_file())

            # Dynamic wallpaper pack directory picks a frame safely.
            pack = theme_root / "pack"
            pack.mkdir()
            (pack / "day.jpg").write_bytes(b"\xff\xd8\xff" + b"1" * 32)
            (pack / "night.jpg").write_bytes(b"\xff\xd8\xff" + b"2" * 32)
            (pack / "metadata.json").write_text(json.dumps({"day": "day.jpg", "night": "night.jpg"}))
            settings_file.write_text(json.dumps({
                "theme_directory": str(theme_root),
                "theme": {"controls": {"dark": True}, "desktop": {"background": {}}},
                "config": {"desktop": {"picture": str(pack)}},
                "desktop": "tahoe-dark",
            }))
            sync_greeter.sync(settings_file, greeter)
            self.assertEqual((greeter / "wallpaper.jpg").read_bytes(), b"\xff\xd8\xff" + b"2" * 32)

            # Symlink escape outside trusted roots is rejected.
            outside = self.home / "secret.png"
            outside.write_bytes(b"\x89PNG\r\n\x1a\n" + b"x" * 16)
            escape_link = joined_dir / "images" / "escape.png"
            escape_link.symlink_to(outside)
            settings_file.write_text(json.dumps({
                "theme_directory": str(joined_dir),
                "theme": {"desktop": {"background": {"image": "images/escape.png"}}},
                "config": {"desktop": {}},
                "desktop": "tahoe",
            }))
            sync_greeter.sync(settings_file, greeter)
            self.assertFalse((greeter / "wallpaper.png").exists())


class Phase1WindowAndMenuTest(SessionTestCase):
    def test_sequoia_routes_lifecycle_and_margins_through_shell_and_snap_keys(self):
        ini = self.home / "sequoia.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "sequoia.toml", ini)
        text = ini.read_text()
        self.assertIn("green_button = fullscreen", text)
        self.assertIn("tile_margin_px = 8", text)
        self.assertIn("binding_hide_app = <super> KEY_H", text)
        self.assertIn("binding_hide_others = <alt> <super> KEY_H", text)
        self.assertIn("binding_switch_window = <super> KEY_GRAVE", text)
        self.assertIn("binding_quit_app = <super> KEY_Q", text)
        self.assertIn("close_top_view = <super> KEY_W", text)
        self.assertIn("binding_tile_top_left = <ctrl> <alt> KEY_U", text)
        self.assertIn("binding_fill_window = <ctrl> <alt> KEY_ENTER", text)
        self.assertIn("binding_restore_window = <ctrl> <alt> KEY_BACKSPACE", text)
        self.assertNotIn("activate = <super> KEY_GRAVE", text)

    def test_write_interface_settings_emacs_keybindings(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import write_interface_settings
        theme = {"controls": {"dark": False}}
        on = write_interface_settings.wanted_interface_values(theme, {"input": {"emacs_keybindings": True}})
        off = write_interface_settings.wanted_interface_values(theme, {"input": {"emacs_keybindings": False}})
        self.assertEqual(on["gtk-key-theme"], "Emacs")
        self.assertNotIn("gtk-key-theme", off)

    def test_at_login_reopen_saved_windows_validates_and_consumes_manifest(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import at_login
        state_dir = self.home / ".local" / "state" / "mavernix"
        state_dir.mkdir(parents=True, exist_ok=True)
        manifest = state_dir / "reopen-apps.json"
        manifest.write_text(json.dumps({"apps": ["mavernix-finder", "../bad", "a;rm -rf /", "org.kde.kate"]}))
        with unittest.mock.patch.dict(os.environ, {"XDG_STATE_HOME": str(self.home / ".local" / "state")}), \
             unittest.mock.patch.object(at_login.shutil, "which", return_value="/usr/bin/gtk-launch"), \
             unittest.mock.patch.object(at_login, "start") as mock_start:
            launched = at_login.reopen_saved_windows()
        self.assertEqual(launched, ["mavernix-finder", "org.kde.kate"])
        self.assertFalse(manifest.exists())
        self.assertEqual(mock_start.call_count, 2)

    def test_at_login_ensure_secret_service_activates_ksecretd_compat(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import at_login

        # busctl present: status fails (not running), org.freedesktop.secrets not activatable,
        # org.kde.secretservicecompat succeeds.
        calls = []

        def fake_run(cmd, **_kwargs):
            calls.append(cmd)
            if "status" in cmd:
                return subprocess.CompletedProcess(cmd, 1, "", "not activatable")
            if cmd[-2] == "org.freedesktop.secrets":
                return subprocess.CompletedProcess(cmd, 1, "", "ServiceUnknown")
            if cmd[-2] == "org.kde.secretservicecompat":
                return subprocess.CompletedProcess(cmd, 0, "u 1", "")
            return subprocess.CompletedProcess(cmd, 1, "", "")

        with unittest.mock.patch.object(
            at_login.shutil, "which",
            side_effect=lambda name: "/usr/bin/busctl" if name == "busctl" else None,
        ), unittest.mock.patch.object(at_login.subprocess, "run", side_effect=fake_run):
            result = at_login.ensure_secret_service()
        self.assertEqual(result, "org.kde.secretservicecompat")
        self.assertEqual(len(calls), 3)

        # busctl absent: falls back to launching ksecretd directly.
        with unittest.mock.patch.object(
            at_login.shutil, "which",
            side_effect=lambda name: "/usr/bin/ksecretd" if name == "ksecretd" else None,
        ), unittest.mock.patch.object(at_login, "start") as mock_start:
            result = at_login.ensure_secret_service()
        self.assertEqual(result, "ksecretd")
        mock_start.assert_called_once_with(["ksecretd"])

    def test_at_login_builtin_xdg_autostart_respects_overrides_and_filters(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import at_login

        user_auto = self.home / ".config" / "autostart"
        sys_auto = self.home / "etc-xdg" / "autostart"
        user_auto.mkdir(parents=True, exist_ok=True)
        sys_auto.mkdir(parents=True, exist_ok=True)

        # System entry overridden with Hidden=true in user dir -> suppressed
        (sys_auto / "foo.desktop").write_text("[Desktop Entry]\nType=Application\nExec=/bin/true\n")
        (user_auto / "foo.desktop").write_text("[Desktop Entry]\nHidden=true\n")

        # OnlyShowIn=KDE -> skipped on wayfire
        (sys_auto / "kde-only.desktop").write_text(
            "[Desktop Entry]\nType=Application\nOnlyShowIn=KDE;\nExec=/bin/true\n"
        )
        # NotShowIn=wayfire -> skipped on wayfire
        (sys_auto / "not-wf.desktop").write_text(
            "[Desktop Entry]\nType=Application\nNotShowIn=wayfire;\nExec=/bin/true\n"
        )
        # Missing TryExec -> skipped
        (sys_auto / "missing-try.desktop").write_text(
            "[Desktop Entry]\nType=Application\nTryExec=/nonexistent/bin/nope\nExec=/bin/true\n"
        )
        # Matching entry with field codes (%u, %f, %c, %%)
        (user_auto / "app.desktop").write_text(
            "[Desktop Entry]\nType=Application\nName=My App\nOnlyShowIn=wayfire;\n"
            "Exec=/bin/echo %u %f %c 100%%\n"
        )

        entries = at_login.discover_xdg_autostart_entries(
            desktop="wayfire",
            config_home=str(self.home / ".config"),
            config_dirs=[str(self.home / "etc-xdg")],
        )
        self.assertEqual(len(entries), 1)
        argv, _cwd, name = entries[0]
        self.assertEqual(name, "app.desktop")
        self.assertEqual(argv, ["/bin/echo", "My App", "100%"])

        # start_users_programs falls back to run_xdg_autostart when dex is absent
        with unittest.mock.patch.dict(os.environ, {"XDG_CURRENT_DESKTOP": "wayfire"}), \
             unittest.mock.patch.object(at_login.shutil, "which", return_value=None), \
             unittest.mock.patch.object(at_login, "run_xdg_autostart") as mock_runner:
            at_login.start_users_programs()
        mock_runner.assert_called_once_with("wayfire")

    def test_panel_hide_theme_key_valid(self):
        for name in ("plain", "cheetah", "snow-leopard", "modern-light", "tahoe"):
            with self.subTest(theme=name):
                self.run_script("check_theme.py", THEMES_DIR / name)


class Phase2ChromeMaterialsAndSolarTest(SessionTestCase):
    def test_phase2_themes_pass_schema_check(self):
        for name in (
            "plain", "snow-leopard", "modern-light", "modern-dark",
            "big-sur", "big-sur-dark", "monterey", "monterey-dark",
            "sonoma", "sonoma-dark", "sequoia", "sequoia-dark",
            "tahoe", "tahoe-dark", "golden-gate", "golden-gate-dark",
        ):
            with self.subTest(theme=name):
                self.run_script("check_theme.py", THEMES_DIR / name)

    def test_unified_views_and_app_blur_follow_era_and_user_override(self):
        seq_ini = self.home / "sequoia.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "sequoia.toml", seq_ini)
        seq_text = seq_ini.read_text()
        self.assertIn('unified_views = app_id is "mavernix-finder"', seq_text)
        seq_blur = [ln for ln in seq_text.splitlines() if ln.startswith("blur_by_default = ")]
        self.assertTrue(seq_blur and 'app_id is "mavernix-finder"' in seq_blur[0])

        tahoe_ini = self.home / "tahoe.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "tahoe.toml", tahoe_ini)
        tahoe_text = tahoe_ini.read_text()
        self.assertIn('unified_views = app_id is "mavernix-finder"', tahoe_text)
        tahoe_blur = [ln for ln in tahoe_text.splitlines() if ln.startswith("blur_by_default = ")]
        self.assertTrue(tahoe_blur and 'app_id is "mavernix-finder"' in tahoe_blur[0])

        sl_ini = self.home / "snow-leopard.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "snow-leopard.toml", sl_ini)
        sl_text = sl_ini.read_text()
        self.assertIn("unified_views = none", sl_text)
        sl_blur = [ln for ln in sl_text.splitlines() if ln.startswith("blur_by_default = ")]
        self.assertTrue(all('app_id is "mavernix-finder"' not in ln for ln in sl_blur))

        # Cross-era override: enabling unified chrome in Snow Leopard via UserChoices works.
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import user_choices
        with unittest.mock.patch.dict(os.environ, {"HOME": str(self.home), "XDG_CONFIG_HOME": str(self.home / ".config")}):
            choices_file = user_choices.choices_path(CONFIG_DIR / "snow-leopard.toml")
        choices_file.parent.mkdir(parents=True, exist_ok=True)
        choices_file.write_text(json.dumps({"window": {"chrome_style": "unified"}}))
        sl_override = self.home / "snow-leopard-override.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "snow-leopard.toml", sl_override)
        self.assertIn('unified_views = app_id is "mavernix-finder"', sl_override.read_text())

    def test_solar_theme_schedule_day_and_night(self):
        import datetime
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import theme_schedule
        sched = {"enabled": True, "mode": "solar", "day": "sequoia", "night": "sequoia-dark",
                 "night_from": "19:00", "day_from": "07:00"}
        # Auckland (UTC+13 in Jan)
        nz = datetime.timezone(datetime.timedelta(hours=13))
        dt_nz_noon = datetime.datetime(2027, 1, 15, 12, 0, tzinfo=nz)
        dt_nz_mid = datetime.datetime(2027, 1, 15, 0, 30, tzinfo=nz)
        self.assertEqual(theme_schedule.wanted_desktop(sched, 12 * 60, now=dt_nz_noon, coords=(-36.85, 174.76)), "sequoia")
        self.assertEqual(theme_schedule.wanted_desktop(sched, 30, now=dt_nz_mid, coords=(-36.85, 174.76)), "sequoia-dark")

        # London (UTC in Jan)
        uk = datetime.timezone.utc
        dt_uk_noon = datetime.datetime(2027, 1, 15, 12, 0, tzinfo=uk)
        dt_uk_mid = datetime.datetime(2027, 1, 15, 0, 30, tzinfo=uk)
        self.assertEqual(theme_schedule.wanted_desktop(sched, 12 * 60, now=dt_uk_noon, coords=(51.51, -0.13)), "sequoia")
        self.assertEqual(theme_schedule.wanted_desktop(sched, 30, now=dt_uk_mid, coords=(51.51, -0.13)), "sequoia-dark")

        # Without coordinates, falls back cleanly to custom night_from/day_from.
        self.assertEqual(theme_schedule.wanted_desktop(sched, 20 * 60, now=dt_uk_noon, coords=None), "sequoia-dark")
        self.assertEqual(theme_schedule.wanted_desktop(sched, 10 * 60, now=dt_uk_noon, coords=None), "sequoia")

    def test_make_shell_config_writes_atomically_without_tmp_leftover(self):
        out = self.home / "shell.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "sequoia.toml", out)
        self.assertTrue(out.is_file())
        self.assertFalse(out.with_suffix(".json.tmp").exists())
        data = json.loads(out.read_text())
        self.assertEqual(data["theme"]["apps"]["chrome_style"], "unified")
        self.assertTrue(data["theme"]["materials"]["glass"]["enabled"])


class Phase3ShellOverlaysTest(SessionTestCase):
    def test_theme_keys_valid_and_phase3_tokens_present(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import check_theme
        keys = check_theme.collect(THEME_DOCS_DIR)
        for theme_dir in sorted(THEMES_DIR.iterdir()):
            toml_file = theme_dir / "theme.toml"
            if not toml_file.is_file():
                continue
            raw = tomllib.loads(toml_file.read_text())
            raw.pop("based_on", None)
            self.assertEqual(check_theme.unknown_keys(raw, keys), [], theme_dir.name)

        def load_shell_json(name):
            out = self.home / f"{name}.json"
            self.run_script("make_shell_config.py", CONFIG_DIR / f"{name}.toml", out)
            return json.loads(out.read_text())

        plain = load_shell_json("plain")
        self.assertIn("control_center", plain["theme"])
        self.assertIn("screenshot_toolbar", plain["theme"])
        self.assertIn("screensaver", plain["theme"])
        self.assertEqual(plain["theme"]["lock"].get("layout", "center_card"), "center_card")
        self.assertFalse(plain["config"]["panel"]["clock_opens_notifications"])

        sl = load_shell_json("snow-leopard")
        self.assertEqual(sl["theme"]["notifications"]["list"]["presentation"], "push_drawer")
        self.assertEqual(sl["theme"]["lock"]["layout"], "center_card")

        seq = load_shell_json("sequoia")
        self.assertEqual(seq["theme"]["notifications"]["list"]["presentation"], "floating_cards")
        self.assertEqual(seq["theme"]["lock"]["layout"], "top_clock")
        self.assertTrue(seq["theme"]["search"]["preview"]["enabled"])
        self.assertTrue(seq["config"]["panel"]["clock_opens_notifications"])
        self.assertEqual(seq["config"]["shortcuts"]["screenshot_toolbar"], "<shift> <super> KEY_5")

        tahoe = load_shell_json("tahoe")
        self.assertEqual(tahoe["theme"]["control_center"]["corner_radius"], 22)
        self.assertEqual(tahoe["theme"]["screenshot_toolbar"]["background"]["radius"], 18)

    def test_wayfire_config_includes_phase3_actions_and_screenshot_blur(self):
        out = self.home / "sequoia-p3.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "sequoia.toml", out)
        text = out.read_text()
        self.assertIn("desktop-screenshot", text)
        self.assertIn("screenshot_toolbar", text)
        self.assertIn("screenshot_full", text)
        self.assertIn("screenshot_selection", text)


class Phase4SystemSettingsTest(SessionTestCase):
    def test_theme_keys_valid_and_settings_tokens_present(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import check_theme
        keys = check_theme.collect(THEME_DOCS_DIR)
        for theme_dir in sorted(THEMES_DIR.iterdir()):
            toml_file = theme_dir / "theme.toml"
            if not toml_file.is_file():
                continue
            raw = tomllib.loads(toml_file.read_text())
            raw.pop("based_on", None)
            self.assertEqual(check_theme.unknown_keys(raw, keys), [], theme_dir.name)

        seq = self.home / "sequoia-p4.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "sequoia.toml", seq)
        data = json.loads(seq.read_text())
        self.assertIn("sidebar", data["theme"]["settings"])
        self.assertIn("card", data["theme"]["settings"])
        flat_groups = [p for g in data["config"]["settings"]["groups"] for p in g]
        for required in ("general", "control_center", "focus", "screen_time", "lock_screen", "privacy", "battery"):
            self.assertIn(required, flat_groups)

    def test_minimize_effect_override_and_none_gesture(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import user_choices
        with unittest.mock.patch.dict(os.environ, {"HOME": str(self.home), "XDG_CONFIG_HOME": str(self.home / ".config")}):
            choices_file = user_choices.choices_path(CONFIG_DIR / "sequoia.toml")
        choices_file.parent.mkdir(parents=True, exist_ok=True)
        choices_file.write_text(json.dumps({
            "window": {"minimize_effect": "genie"},
            "gestures": {"swipe_down_3": "none"},
        }))
        out = self.home / "sequoia-p4.ini"
        self.run_script("make_wayfire_config.py", CONFIG_DIR / "sequoia.toml", out)
        text = out.read_text()
        self.assertIn("minimize_animation = genie", text)
        self.assertIn("[themed-minimize]", text)


class Phase5FinderAndAppsTest(SessionTestCase):
    def test_phase5_theme_keys_and_modern_dock_pins(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import check_theme
        keys = check_theme.collect(THEME_DOCS_DIR)
        for theme_dir in sorted(THEMES_DIR.iterdir()):
            toml_file = theme_dir / "theme.toml"
            if not toml_file.is_file():
                continue
            raw = tomllib.loads(toml_file.read_text())
            raw.pop("based_on", None)
            self.assertEqual(check_theme.unknown_keys(raw, keys), [], theme_dir.name)

        seq = self.home / "sequoia-p5.json"
        self.run_script("make_shell_config.py", CONFIG_DIR / "sequoia.toml", seq)
        data = json.loads(seq.read_text())
        self.assertIn("gallery", data["theme"]["finder"])
        self.assertIn("view_options", data["theme"]["finder"])
        self.assertIn("get_info", data["theme"]["finder"])
        self.assertIn("quicklook", data["theme"])
        self.assertIn("popover", data["theme"]["apps"])

        dock_pins = data["config"]["dock"]["groups"][0]
        for app in (
            "mavernix-finder", "mavernix-notes", "mavernix-calendar",
            "mavernix-reminders", "mavernix-contacts", "mavernix-app-store", "mavernix-settings",
        ):
            self.assertIn(app, dock_pins)
        self.assertNotIn("foot", dock_pins)

    def test_phase4_consumer_tieups_present(self):
        project_root = SESSION_SOURCE_DIR.parent.parent
        sounds_qml = (project_root / "src" / "shell" / "Sounds.qml").read_text()
        self.assertIn("alert_volume", sounds_qml)
        self.assertIn("volume: sounds.alertVolume", sounds_qml)

        app_theme_cpp = (project_root / "src" / "apps" / "common" / "app-theme.cpp").read_text()
        self.assertIn("sidebar_icon_size", app_theme_cpp)
        self.assertIn("scroll_bars", app_theme_cpp)


class Phase6ParityTest(SessionTestCase):
    def test_phase6_theme_keys_valid(self):
        sys.path.insert(0, str(SESSION_SOURCE_DIR))
        import check_theme
        keys = check_theme.collect(THEME_DOCS_DIR)
        for theme_dir in sorted(THEMES_DIR.iterdir()):
            toml_file = theme_dir / "theme.toml"
            if not toml_file.is_file():
                continue
            raw = tomllib.loads(toml_file.read_text())
            raw.pop("based_on", None)
            self.assertEqual(check_theme.unknown_keys(raw, keys), [], theme_dir.name)

    def test_phase6_shell_and_plymouth_files_present(self):
        project_root = SESSION_SOURCE_DIR.parent.parent
        shell_dir = project_root / "src" / "shell"
        self.assertTrue((shell_dir / "SideDock.qml").is_file())
        self.assertTrue((shell_dir / "StageManager.qml").is_file())
        self.assertIn("useStacks", (shell_dir / "DesktopIcons.qml").read_text())
        app_grid = (shell_dir / "AppGrid.qml").read_text()
        self.assertIn("Categories", app_grid)
        self.assertIn("folders", app_grid)
        self.assertIn("fullscreenSpaces", (shell_dir / "WindowOverview.qml").read_text())
        self.assertIn("stage_manager", (shell_dir / "ControlCenterPopover.qml").read_text())

        plymouth = project_root / "data" / "plymouth" / "mavernix"
        for fname in ("mavernix.plymouth", "mavernix.script", "logo.png", "bullet.png", "box.png", "lock.png"):
            self.assertTrue((plymouth / fname).is_file(), fname)

    def test_screensaver_preview_uses_shell_dir_and_valid_qml_refs(self):
        project_root = SESSION_SOURCE_DIR.parent.parent
        settings_dir = project_root / "src" / "apps" / "settings"
        for fname in ("lock-screen-pane.cpp", "energy-pane.cpp"):
            src = (settings_dir / fname).read_text()
            self.assertIn("MAVERNIX_SHELL_DIR", src, fname)
            self.assertIn('"-p"', src, fname)
            self.assertIn('"screensaver"', src, fname)

        saver_qml = (project_root / "src" / "shell" / "ScreenSaver.qml").read_text()
        self.assertNotIn("parent.visible", saver_qml)
        self.assertNotIn("parent.photoIndex", saver_qml)
        self.assertIn("slideshowPane.photoIndex", saver_qml)

    def test_desktop_view_options_and_file_actions(self):
        project_root = SESSION_SOURCE_DIR.parent.parent
        shell_dir = project_root / "src" / "shell"
        self.assertTrue((shell_dir / "DesktopViewOptions.qml").is_file())
        menu_qml = (shell_dir / "MenuBox.qml").read_text()
        self.assertIn("isTagDots", menu_qml)
        desk_qml = (shell_dir / "DesktopIcons.qml").read_text()
        for token in ("DesktopViewOptions", "DesktopFileOps", "grid_spacing", "label_position", "show_item_info", "show_icon_preview"):
            self.assertIn(token, desk_qml, token)

        script = project_root / "src" / "session" / "bin" / "mavernix-file-action"
        tmp = self.home / "file-actions-test"
        src_dir = tmp / "src"
        dst_dir = tmp / "dst"
        src_dir.mkdir(parents=True)
        dst_dir.mkdir(parents=True)
        sample = src_dir / "hello.txt"
        sample.write_text("hi")

        subprocess.run([str(script), "copy-into", str(dst_dir), str(sample)], check=True)
        self.assertEqual((dst_dir / "hello.txt").read_text(), "hi")

        subprocess.run([str(script), "make-alias", str(sample)], check=True)
        alias = src_dir / "hello alias.txt"
        self.assertTrue(alias.is_symlink())
        self.assertEqual(os.path.realpath(alias), os.path.realpath(sample))

        subprocess.run([str(script), "compress", str(sample)], check=True)
        archive = src_dir / "hello.zip"
        self.assertTrue(archive.is_file())
        import zipfile
        with zipfile.ZipFile(archive) as zf:
            self.assertIn("hello.txt", zf.namelist())


if __name__ == "__main__":
    unittest.main()

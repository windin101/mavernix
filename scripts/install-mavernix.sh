#!/usr/bin/env bash
# Non-interactive build and install bootstrapper for Mavernix.
# Interactive customization (theme, accent, companion apps, Google sign-in,
# MailCraft, Dock & widgets) runs automatically in Setup Assistant on first
# login inside the Mavernix session.
set -euo pipefail

DRY_RUN=0
if [[ "${1:-}" == "--dry-run" ]]; then
    DRY_RUN=1
elif [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
    echo "Usage: $(basename "$0") [--dry-run]"
    exit 0
fi

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$REPO_ROOT/build"

run() {
    if (( DRY_RUN )); then
        echo "[dry-run] $*"
    else
        "$@"
    fi
}

for tool in meson ninja; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "install-mavernix: missing required tool '$tool'" >&2
        exit 1
    fi
done

if [[ ! -f "$BUILD_DIR/build.ninja" ]]; then
    run meson setup "$BUILD_DIR" "$REPO_ROOT" --prefix=/usr
fi

run meson compile -C "$BUILD_DIR"
run sudo meson install -C "$BUILD_DIR"

cat <<'EOF'

Mavernix installed cleanly.

Next steps:
  1. Log out of your current desktop session.
  2. On the login screen (SDDM), select "Mavernix" as your session and sign in.
  3. On first login, Setup Assistant will guide you through choosing your theme,
     accent color, companion apps (Calendar, Reminders, Contacts, Notes, MailCraft),
     optional Google sign-in, and Dock/widget presets.
EOF

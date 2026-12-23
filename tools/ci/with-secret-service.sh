#!/bin/bash
# Runs a command in a desktop session with an unlocked GNOME Keyring.
# with-secret-service.sh <command...>
# Run it inside with-linux-display.sh, which sets up XDG_RUNTIME_DIR.
set -euo pipefail

if [ "${1:-}" != --inside ]; then
    XDG_DATA_HOME=$(mktemp -d)
    export XDG_DATA_HOME
    trap 'rm -rf "$XDG_DATA_HOME"' EXIT
    dbus-run-session -- "$0" --inside "$@"
    exit
fi
shift

# The keyring is new and empty, and is deleted afterwards, so its password protects nothing.
printf 'throwaway' | gnome-keyring-daemon --unlock --components=secrets >/dev/null
"$@"

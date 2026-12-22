#!/bin/bash
# Runs a command on a virtual screen.
# with-linux-display.sh <x11|wayland|wayland-only> <command...>
#   x11           an X11 screen
#   wayland       a Wayland screen, with X11 also available as on a normal desktop
#   wayland-only  a Wayland screen and no X11 server at all
# SCREEN_DISPLAY is the X11 display to take a screenshot of, when there is one.
set -euo pipefail

session=$1
shift
work=$(mktemp -d)
pids=()
cleanup() {
    for pid in "${pids[@]}"; do kill "$pid" 2>/dev/null || true; done
    wait 2>/dev/null || true
    rm -rf "$work"
}
trap cleanup EXIT

wait_for() {
    for _ in $(seq 100); do
        [ -e "$1" ] && return
        sleep 0.1
    done
    echo "Timed out waiting for $1" >&2
    cat "$work"/*.log >&2
    exit 1
}

export XDG_RUNTIME_DIR="$work/runtime"
mkdir -m 700 "$XDG_RUNTIME_DIR"

if [ "$session" != wayland-only ]; then
    Xvfb :99 -screen 0 1600x1000x24 >"$work/xvfb.log" 2>&1 &
    pids+=($!)
    wait_for /tmp/.X11-unix/X99
    export DISPLAY=:99 SCREEN_DISPLAY=:99
fi

case $session in
x11)
    export XDG_SESSION_TYPE=x11
    unset WAYLAND_DISPLAY
    ;;
wayland)
    # Weston draws into the virtual X11 screen so that a screenshot is possible.
    weston --backend=x11-backend.so --use-pixman --socket=wayland-check \
        --width=1500 --height=950 --idle-time=0 >"$work/weston.log" 2>&1 &
    pids+=($!)
    wait_for "$XDG_RUNTIME_DIR/wayland-check"
    export WAYLAND_DISPLAY=wayland-check XDG_SESSION_TYPE=wayland
    ;;
wayland-only)
    unset DISPLAY SCREEN_DISPLAY
    weston --backend=headless-backend.so --socket=wayland-check \
        --width=1500 --height=950 --idle-time=0 >"$work/weston.log" 2>&1 &
    pids+=($!)
    wait_for "$XDG_RUNTIME_DIR/wayland-check"
    export WAYLAND_DISPLAY=wayland-check XDG_SESSION_TYPE=wayland
    ;;
*)
    echo "Use x11, wayland or wayland-only" >&2
    exit 2
    ;;
esac

"$@"

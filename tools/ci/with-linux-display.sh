#!/bin/bash
# Runs a command on a virtual X11 or Wayland screen.
# with-linux-display.sh <x11|wayland> <command...>
# SCREEN_DISPLAY is the X11 display that shows the result in both cases.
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

Xvfb :99 -screen 0 1600x1000x24 >"$work/xvfb.log" 2>&1 &
pids+=($!)
wait_for /tmp/.X11-unix/X99
export SCREEN_DISPLAY=:99

case $session in
x11)
    export DISPLAY=:99 XDG_SESSION_TYPE=x11
    unset WAYLAND_DISPLAY
    ;;
wayland)
    # Weston draws into the virtual X11 screen so that a screenshot is possible.
    # The app itself gets no X11 display, so it cannot fall back to X11.
    DISPLAY=:99 weston --backend=x11-backend.so --use-pixman --socket=wayland-check \
        --width=1500 --height=950 --idle-time=0 >"$work/weston.log" 2>&1 &
    pids+=($!)
    wait_for "$XDG_RUNTIME_DIR/wayland-check"
    export WAYLAND_DISPLAY=wayland-check XDG_SESSION_TYPE=wayland
    unset DISPLAY
    ;;
*)
    echo "Use x11 or wayland" >&2
    exit 2
    ;;
esac

"$@"

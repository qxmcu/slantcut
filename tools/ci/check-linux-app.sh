#!/bin/bash
# Starts the AppImage and checks that its window appears. Run through with-linux-display.sh.
# check-linux-app.sh <AppImage> [screenshot.png]
set -euo pipefail
trap 'echo "Check failed at line $LINENO" >&2' ERR

app=$1
screenshot=${2:-}
log=$(mktemp)

if find / -xdev -name 'libQt6*' -not -path '/proc/*' 2>/dev/null | grep -q .; then
    echo "This image already has Qt, so the check would prove nothing" >&2
    exit 1
fi

[ "$XDG_SESSION_TYPE" = wayland ] && export WAYLAND_DEBUG=client
"$app" >"$log" 2>&1 &
launcher=$!
unset WAYLAND_DEBUG

window_is_open() {
    if [ "$XDG_SESSION_TYPE" = wayland ]; then
        grep -q 'set_title("Slantcut")' "$log" && grep -qE 'wl_surface.*attach\(wl_buffer' "$log"
    else
        xdotool search --onlyvisible --name '^Slantcut$' >/dev/null 2>&1
    fi
}

opened=no
for _ in $(seq 100); do
    kill -0 "$launcher" 2>/dev/null || break
    if window_is_open; then
        opened=yes
        break
    fi
    sleep 0.2
done
if [ "$opened" = no ]; then
    echo "The window did not open. App output:" >&2
    tail -40 "$log" >&2
    exit 1
fi

sleep 2
kill -0 "$launcher" || { echo "The app closed by itself" >&2; tail -40 "$log" >&2; exit 1; }
[ -z "$screenshot" ] || DISPLAY=$SCREEN_DISPLAY import -window root "$screenshot"

pid=$(pgrep -x slantcut | head -1)
plugin=$(grep -oE 'platforms/libq[a-z-]+\.so' "/proc/$pid/maps" | sort -u | tr '\n' ' ')
echo "Window open on $XDG_SESSION_TYPE with $plugin"
case "$XDG_SESSION_TYPE $plugin" in
"x11 platforms/libqxcb.so " | "wayland platforms/libqwayland.so ") ;;
*) echo "The app used the wrong screen type" >&2; exit 1 ;;
esac

if [ "$XDG_SESSION_TYPE" = wayland ]; then
    # XWayland shows X11 windows on a Wayland desktop. Prove that it plays no part here.
    if command -v Xwayland || pgrep -x Xwayland; then
        echo "XWayland is present, so the check would prove nothing" >&2
        exit 1
    fi
    if [ -n "${DISPLAY:-}" ]; then
        if xdotool search --name '^Slantcut$' >/dev/null 2>&1; then
            echo "The app opened an X11 window" >&2
            exit 1
        fi
        echo "X11 was available on $DISPLAY and the app did not use it"
    else
        [ -z "$(pgrep -x Xvfb)" ] || { echo "An X11 server is running" >&2; exit 1; }
        echo "No X11 server was running"
    fi
    echo "XWayland is not installed. Messages the app sent to the Wayland server:"
    grep -E 'set_title|set_app_id|attach\(wl_buffer' "$log" | awk '!seen[$3]++' | head -5
fi

echo "Libraries taken from the system:"
awk '{print $6}' "/proc/$pid/maps" | grep -E '^/(usr/)?lib.*\.so' | xargs -n1 basename | sort -u | paste -sd' ' -

kill "$pid"
wait "$launcher" 2>/dev/null || true

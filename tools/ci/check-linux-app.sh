#!/bin/bash
# Starts the AppImage and checks that its window appears. Run through with-linux-display.sh.
# check-linux-app.sh <AppImage> <screenshot.png>
set -euo pipefail

app=$1
screenshot=$2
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
DISPLAY=$SCREEN_DISPLAY import -window root "$screenshot"

pid=$(pgrep -x slantcut | head -1)
plugin=$(grep -oE 'platforms/libq[a-z-]+\.so' "/proc/$pid/maps" | sort -u | tr '\n' ' ')
echo "Window open on $XDG_SESSION_TYPE with $plugin"
case "$XDG_SESSION_TYPE $plugin" in
"x11 platforms/libqxcb.so " | "wayland platforms/libqwayland"*) ;;
*) echo "The app used the wrong screen type" >&2; exit 1 ;;
esac
echo "Libraries taken from the system:"
awk '{print $6}' "/proc/$pid/maps" | grep -E '^/(usr/)?lib.*\.so' | xargs -n1 basename | sort -u | paste -sd' ' -

kill "$pid"
wait "$launcher" 2>/dev/null || true

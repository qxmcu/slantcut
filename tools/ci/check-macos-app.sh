#!/bin/bash
# Starts the packaged app and checks that its window appears.
# check-macos-app.sh <Slantcut.zip> <screenshot.png>
set -euo pipefail

zip=$1
screenshot=$2
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
pid=
trap '[ -n "$pid" ] && kill "$pid" 2>/dev/null; rm -rf "$work"' EXIT

clang++ -std=c++20 -Wall -Werror -framework CoreGraphics -framework CoreFoundation \
    "$here/find-macos-window.cpp" -o "$work/find-window"
ditto -x -k "$zip" "$work"
"$work/Slantcut.app/Contents/MacOS/Slantcut" &
pid=$!
"$work/find-window" "$pid"
sleep 1
kill -0 "$pid"
echo "Running on $(uname -m), macOS $(sw_vers -productVersion)"
screencapture -x "$screenshot" || echo "This machine does not allow screenshots"

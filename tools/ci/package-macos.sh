#!/bin/bash
# Keeps only the code for this app's processor, signs dist/macos/Slantcut.app for local use and
# zips it.
# package-macos.sh <output.zip>
set -euo pipefail

app=dist/macos/Slantcut.app
output=$1
mkdir -p "$(dirname "$output")"

# Qt comes with the code for both processors and with names that only its developers need.
processor=$(lipo -archs "$app/Contents/MacOS/Slantcut")
[ "$processor" = arm64 ] || [ "$processor" = x86_64 ] ||
    { echo "The app was built for: $processor" >&2; exit 1; }
while IFS= read -r file; do
    archs=$(lipo -archs "$file" 2>/dev/null) || continue
    [ "$archs" = "$processor" ] || lipo "$file" -thin "$processor" -output "$file"
    strip -x "$file" 2>/dev/null
done < <(find "$app" -type f)

# Apple Silicon refuses unsigned code. This is not an Apple Developer signature.
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"

checked=0
while IFS= read -r file; do
    archs=$(lipo -archs "$file" 2>/dev/null) || continue
    checked=$((checked + 1))
    [ "$archs" = "$processor" ] || { echo "Not for $processor: $file ($archs)" >&2; exit 1; }
done < <(find "$app" -type f)
[ "$checked" -gt 1 ] || { echo "Qt was not copied into the app" >&2; exit 1; }
echo "All $checked program files are for $processor"

if find "$app" -type f -perm +111 -exec otool -L {} + 2>/dev/null | grep -E '^\s+/(Users|opt|usr/local)'; then
    echo "The app depends on files outside itself" >&2
    exit 1
fi

minimum=$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$app/Contents/Info.plist")
[ "$minimum" = 14.4 ] || { echo "Minimum macOS is $minimum, not 14.4" >&2; exit 1; }
echo "Minimum macOS: $minimum"

rm -f "$output"
ditto -c -k --keepParent "$app" "$output"

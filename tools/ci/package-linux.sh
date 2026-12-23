#!/bin/bash
# Turns the installed files in build/AppDir into an AppImage. Run from the project folder.
# package-linux.sh <output.AppImage>
set -euo pipefail

output=$1
appdir=build/AppDir
id=io.github.qxmcu.slantcut
tools=build/appimage-tools
mkdir -p "$tools" "$(dirname "$output")"

fetch() {
    curl -fsSL --retry 5 -o "$tools/$1" "$2"
    echo "$3  $tools/$1" | sha256sum --check
}
fetch appimagetool \
    https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
fetch runtime \
    https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
chmod +x "$tools/appimagetool"

# The app must use these from the desktop, or graphics break on systems newer than this one.
for library in libc libstdc++ libGL libEGL libX11 libfontconfig libwayland-client; do
    if compgen -G "$appdir/usr/lib/$library.so*" >/dev/null; then
        echo "$library belongs to the system and must not be in the AppImage" >&2
        exit 1
    fi
done

# Libraries copied from Ubuntu do not know to look for each other next to themselves.
find "$appdir/usr/lib" -maxdepth 1 -type f \( -name 'libxcb-*' -o -name 'libxkb*' -o -name 'libwayland-*' \) \
    -exec patchelf --set-rpath '$ORIGIN' {} +

install -m 755 packaging/linux/AppRun "$appdir/AppRun"
ln -sf "usr/share/applications/$id.desktop" "$appdir/$id.desktop"
ln -sf "usr/share/icons/hicolor/scalable/apps/$id.svg" "$appdir/$id.svg"

ARCH=x86_64 "$tools/appimagetool" --appimage-extract-and-run --no-appstream \
    --comp zstd --mksquashfs-opt -Xcompression-level --mksquashfs-opt 22 \
    --runtime-file "$tools/runtime" "$appdir" "$output"

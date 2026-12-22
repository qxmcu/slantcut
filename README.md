# Slantcut

A desktop client for Jira Cloud on Windows, macOS and Linux. It is in early development and only opens an empty window so far.

Slantcut is not made by or affiliated with Atlassian. Jira is a trademark of Atlassian.

## Supported systems

| System | Oldest version | Processor |
|---|---|---|
| Windows | 10 (1809) | x64 |
| macOS | 14.4 | Apple Silicon and Intel |
| Linux | Ubuntu 22.04, or a desktop with glibc 2.35 | x64, Wayland or X11 |

## Build

You need Python 3.10 or later, plus Xcode 16.3 on macOS, Visual Studio 2022 on Windows, or the packages in `tools/linux-build-packages.txt` on Linux.

Install the build tools and Qt 6.12.1. This example is for macOS:

```bash
python3 -m venv .venv
.venv/bin/pip install --require-hashes -r tools/requirements.txt
.venv/bin/python -m aqt install-qt mac desktop 6.12.1 clang_64 -m qtwebsockets --outputdir ~/Qt
export PATH="$PWD/.venv/bin:$PATH"
```

On Linux, replace `mac desktop 6.12.1 clang_64` with `linux desktop 6.12.1 linux_gcc_64`.

Windows needs a newer aqtinstall than the last release, which cannot find Qt 6.11 or later there. Install Git, then run these from an x64 Native Tools Command Prompt:

```bat
python -m venv .venv
.venv\Scripts\pip install --require-hashes -r tools/requirements-windows-ci.txt
.venv\Scripts\pip install --no-deps --no-build-isolation "aqtinstall @ git+https://github.com/miurahr/aqtinstall@4c759852b1108cc801d8e24979136b895b5155d4"
.venv\Scripts\python -m aqt install-qt windows desktop 6.12.1 win64_msvc2022_64 -m qtwebsockets --outputdir %USERPROFILE%\Qt
set PATH=%CD%\.venv\Scripts;%PATH%
```

Then build and test, with `macos`, `windows` or `linux` as the preset:

```bash
cmake --preset macos
cmake --build --preset macos
ctest --preset macos
```

Run `cmake --build --preset macos --target format` before committing.

## Test builds

Every CI run uploads a build for each system. They are not signed by a known publisher, so Windows and macOS will warn before opening them.

On Linux, make the AppImage executable first with `chmod +x`. It expects the system to provide OpenGL, Fontconfig, FreeType, GLib, D-Bus and the basic X11 and Wayland libraries, which normal desktops have. The full list is in `tools/linux-check-packages.txt`.

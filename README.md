# Slantcut

A desktop client for Jira Cloud on Windows, macOS and Linux. It is in early development. It can sign in to Jira, show your tickets and boards, and edit comments, or show sample tickets without an account.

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

On Linux, the test of the password store needs a Secret Service such as GNOME Keyring or KWallet. Without one, set `SLANTCUT_PASSWORD_STORE=none`.

## Sign-in server

`server/` is a small Cloudflare Worker that adds the secret of the app when Slantcut signs in or renews a sign-in. It saves nothing and logs nothing. Its address is in `app/api/auth_server.cpp`. What Slantcut may do in Jira, and why, is in [docs/scopes.md](docs/scopes.md).

With Node.js 26.15.1:

```bash
cd server
npm ci
npm run check
npm test
```

The tests use a stand-in for Atlassian. The real secret is only in Cloudflare, never in this repository.

`python3 tools/ci/check_no_secrets.py` looks for tokens and private data in everything git would add. Run it before you push.

## Measure

The app starts with saved tickets when its data folder holds some. This makes a folder with 10,000 made-up tickets and opens it:

```bash
cmake --build --preset macos --target saved-tickets-folder
build/macos/app/Slantcut.app/Contents/MacOS/Slantcut --data-folder build/macos/saved-tickets
```

`tests/speed` measures scrolling, dragging, opening, searching and clicks. `tools/ci/measure_app.py` measures the start, memory and idle CPU of a packaged app, and `tools/ci/check_size.py` lists what takes up space in the download. CI runs all three and fails when a limit is broken.

CI also tries one new round of random edits on every run. If it fails, the log names the round, and `SLANTCUT_EDIT_ROUND=<round> build/macos/tests/rich_text_editor_test randomEditsStayValidAndUndo` repeats it.

The app icons come from `docs/logo.svg`. After changing it, run `build/macos/tools/app-icons/make-app-icons docs/logo.svg packaging`.

## Test builds

Every CI run uploads a build for each system, with separate downloads for Apple Silicon and Intel Macs. They are not signed by a known publisher, so Windows and macOS will warn before opening them.

On Linux, make the AppImage executable first with `chmod +x`. It expects the system to provide OpenGL, Fontconfig, FreeType, GLib, D-Bus and the basic X11 and Wayland libraries, which normal desktops have. The full list is in `tools/linux-check-packages.txt`.

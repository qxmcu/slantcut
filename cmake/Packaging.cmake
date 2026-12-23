# "cmake --install" produces a folder that runs on a computer without Qt.
include(GNUInstallDirs)

install(TARGETS slantcut
    BUNDLE DESTINATION .
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

# Saved tickets use SQLite, and the other database plugins are for servers. The app draws its SVG
# pictures itself and never opens icon files.
set(unused_plugins qsqlibase qsqlmimer qsqlmysql qsqloci qsqlodbc qsqlpsql qico qsvg qsvgicon)
set(deploy_options NO_TRANSLATIONS)

if(WIN32)
    # Put the Microsoft runtime next to the app. Qt would only add its separate installer.
    include(InstallRequiredSystemLibraries)
    list(APPEND deploy_options NO_COMPILER_RUNTIME
        EXCLUDE_PLUGINS ${unused_plugins}
        # Only for special touch tables.
        EXCLUDE_PLUGIN_TYPES generic
        DEPLOY_TOOL_OPTIONS --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw)
elseif(UNIX AND NOT APPLE)
    # Qt needs these, but desktops do not always have them. Everything else from the
    # system folders is left to the desktop, because graphics drivers depend on it.
    list(APPEND deploy_options
        # Qt adds only the X11 plugin by default.
        INCLUDE_PLUGINS qwayland
        # These are for devices without a desktop.
        EXCLUDE_PLUGIN_TYPES egldeviceintegrations generic
        EXCLUDE_PLUGINS ${unused_plugins}
        POST_INCLUDE_REGEXES
            "/libxcb-(cursor|icccm|image|keysyms|render-util|util|xkb)[.]so"
            "/libxkbcommon(-x11)?[.]so"
            "/libwayland-(cursor|egl)[.]so"
        POST_EXCLUDE_REGEXES "^/lib" "^/usr/lib")

    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/io.github.qxmcu.slantcut.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(FILES "${PROJECT_SOURCE_DIR}/docs/logo.svg"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
        RENAME io.github.qxmcu.slantcut.svg)
endif()

# Without this Qt writes the patterns above into its script without quotes. Their brackets then
# split them into pieces that match every library of the system.
qt_policy(SET QTP0007 NEW)
qt_generate_deploy_app_script(TARGET slantcut OUTPUT_SCRIPT deploy_script ${deploy_options})
install(SCRIPT "${deploy_script}")

if(APPLE)
    # Qt's tool for the Mac cannot leave plugins out.
    list(TRANSFORM unused_plugins REPLACE "(.+)" "lib\\1.dylib" OUTPUT_VARIABLE unused_files)
    install(CODE "
        set(plugins \"\${QT_DEPLOY_PREFIX}/Slantcut.app/Contents/PlugIns\")
        foreach(name IN ITEMS ${unused_files})
            file(GLOB found \"\${plugins}/*/\${name}\")
            if(found)
                file(REMOVE \${found})
            endif()
        endforeach()")
endif()

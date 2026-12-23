qt_add_library(slantcut_core STATIC
    core/adf_document.cpp
    core/adf_document.h
    core/ticket.cpp
    core/ticket.h
    core/ticket_store.cpp
    core/ticket_store.h
)
target_include_directories(slantcut_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(slantcut_core PUBLIC Qt6::Sql PRIVATE slantcut_options)

qt_add_library(slantcut_platform STATIC platform/token_store.h)
target_include_directories(slantcut_platform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(slantcut_platform PUBLIC Qt6::Core PRIVATE slantcut_options)
if(WIN32)
    target_sources(slantcut_platform PRIVATE platform/token_store_windows.cpp)
    target_link_libraries(slantcut_platform PRIVATE advapi32)
elseif(APPLE)
    target_sources(slantcut_platform PRIVATE platform/token_store_macos.cpp)
    target_link_libraries(slantcut_platform PRIVATE "-framework CoreFoundation" "-framework Security")
else()
    target_sources(slantcut_platform PRIVATE platform/token_store_linux.cpp)
    target_link_libraries(slantcut_platform PRIVATE Qt6::DBus)
endif()

qt_add_library(slantcut_api STATIC
    api/auth_server.cpp
    api/auth_server.h
    api/jira_client.cpp
    api/jira_client.h
    api/jira_error.cpp
    api/jira_error.h
    api/sample_source.cpp
    api/sample_source.h
    api/saved_source.cpp
    api/saved_source.h
    api/session.cpp
    api/session.h
    api/sign_in.cpp
    api/sign_in.h
    api/sign_in_callback.cpp
    api/sign_in_callback.h
    api/ticket_source.h
)
target_link_libraries(slantcut_api PUBLIC slantcut_core slantcut_platform Qt6::Network PRIVATE slantcut_options)

qt_add_library(slantcut_ui STATIC
    ui/board_view.cpp
    ui/board_view.h
    ui/browser_page.cpp
    ui/browser_page.h
    ui/controls.cpp
    ui/controls.h
    ui/icons.cpp
    ui/icons.h
    ui/main_window.cpp
    ui/main_window.h
    ui/navigation_pane.cpp
    ui/navigation_pane.h
    ui/onboarding_view.cpp
    ui/onboarding_view.h
    ui/painting.cpp
    ui/painting.h
    ui/popup.cpp
    ui/popup.h
    ui/rich_text_converter.cpp
    ui/rich_text_converter.h
    ui/rich_text_editor.cpp
    ui/rich_text_editor.h
    ui/rich_text_objects.cpp
    ui/rich_text_objects.h
    ui/state_pane.cpp
    ui/state_pane.h
    ui/theme.cpp
    ui/theme.h
    ui/ticket_list_delegate.cpp
    ui/ticket_list_delegate.h
    ui/ticket_list_model.cpp
    ui/ticket_list_model.h
    ui/ticket_list_pane.cpp
    ui/ticket_list_pane.h
    ui/ticket_view.cpp
    ui/ticket_view.h
    ui/top_bar.cpp
    ui/top_bar.h
)
target_include_directories(slantcut_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(slantcut_ui PUBLIC slantcut_api Qt6::Widgets PRIVATE Qt6::Svg slantcut_options)

set_source_files_properties("${PROJECT_SOURCE_DIR}/docs/logo.svg" PROPERTIES QT_RESOURCE_ALIAS logo.svg)
qt_add_resources(slantcut_ui slantcut_logo PREFIX "/icons" FILES "${PROJECT_SOURCE_DIR}/docs/logo.svg")
qt_add_resources(slantcut_ui slantcut_icons PREFIX "/icons" BASE resources/icons FILES
    resources/icons/arrow-down-up.svg
    resources/icons/arrow-up.svg
    resources/icons/bug.svg
    resources/icons/calendar-days.svg
    resources/icons/chart-no-axes-column.svg
    resources/icons/chevron-down.svg
    resources/icons/chevron-right.svg
    resources/icons/chevron-up.svg
    resources/icons/chevrons-down.svg
    resources/icons/chevrons-up.svg
    resources/icons/circle-dashed.svg
    resources/icons/circle-user-round.svg
    resources/icons/columns-3.svg
    resources/icons/credit-card.svg
    resources/icons/equal.svg
    resources/icons/flag.svg
    resources/icons/inbox.svg
    resources/icons/list-filter.svg
    resources/icons/list.svg
    resources/icons/maximize-2.svg
    resources/icons/moon.svg
    resources/icons/panel-left.svg
    resources/icons/plus.svg
    resources/icons/scan-eye.svg
    resources/icons/search.svg
    resources/icons/square-check.svg
    resources/icons/star.svg
    resources/icons/sun.svg
)
qt_add_resources(slantcut_ui slantcut_fonts PREFIX "/fonts" BASE resources FILES
    resources/Geist-LICENSE.txt
    resources/Geist.ttf
    resources/Inter-LICENSE.txt
    resources/Inter.ttf
    resources/Lucide-LICENSE.txt
)
qt_add_resources(slantcut_api slantcut_samples PREFIX "/" BASE resources FILES
    resources/sample-tickets.json
)

qt_add_executable(slantcut main.cpp platform/window_icon.h)
if(WIN32)
    target_sources(slantcut PRIVATE
        platform/window_icon_in_program.cpp "${PROJECT_SOURCE_DIR}/packaging/windows/slantcut.rc")
elseif(APPLE)
    set(mac_icon "${PROJECT_SOURCE_DIR}/packaging/macos/Slantcut.icns")
    target_sources(slantcut PRIVATE platform/window_icon_in_program.cpp "${mac_icon}")
    set_source_files_properties("${mac_icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
else()
    target_sources(slantcut PRIVATE platform/window_icon_linux.cpp)
endif()
target_link_libraries(slantcut PRIVATE slantcut_ui Qt6::Svg slantcut_options)
target_compile_definitions(slantcut PRIVATE SLANTCUT_VERSION="${PROJECT_VERSION}")
set_target_properties(slantcut PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Slantcut"
    MACOSX_BUNDLE_ICON_FILE "Slantcut.icns"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.qxmcu.slantcut"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)
if(APPLE)
    set_target_properties(slantcut PROPERTIES OUTPUT_NAME "Slantcut")
endif()

include("${PROJECT_SOURCE_DIR}/cmake/Packaging.cmake")

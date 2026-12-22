qt_add_library(slantcut_ui STATIC
    ui/main_window.cpp
    ui/main_window.h
)
target_include_directories(slantcut_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(slantcut_ui PUBLIC Qt6::Widgets PRIVATE slantcut_options)

qt_add_executable(slantcut main.cpp)
target_link_libraries(slantcut PRIVATE slantcut_ui slantcut_options)
target_compile_definitions(slantcut PRIVATE SLANTCUT_VERSION="${PROJECT_VERSION}")
set_target_properties(slantcut PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Slantcut"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.qxmcu.slantcut"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)
if(APPLE)
    set_target_properties(slantcut PROPERTIES OUTPUT_NAME "Slantcut")
endif()

include("${PROJECT_SOURCE_DIR}/cmake/Packaging.cmake")

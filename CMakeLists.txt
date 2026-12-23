cmake_minimum_required(VERSION 3.25)

# Must be set before project(). A Mac builds the app for its own processor.
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.4" CACHE STRING "Oldest macOS the app runs on")

project(Slantcut VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Every system must use the same Qt, so a different version is an error.
find_package(Qt6 6.12.1 EXACT REQUIRED COMPONENTS Network Sql Svg Test Widgets)
if(LINUX)
    # Reaches the store for passwords of the desktop.
    find_package(Qt6 6.12.1 EXACT REQUIRED COMPONENTS DBus)
endif()
qt_standard_project_setup(REQUIRES 6.12)

add_library(slantcut_options INTERFACE)
target_compile_definitions(slantcut_options INTERFACE QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII)
if(MSVC)
    target_compile_options(slantcut_options INTERFACE /W4 /WX /permissive- /utf-8)
else()
    target_compile_options(slantcut_options INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror)
endif()

add_subdirectory(app)

enable_testing()
add_subdirectory(tools/app-icons)
add_subdirectory(tools/fake-jira)
add_subdirectory(tools/saved-tickets)
add_subdirectory(tests)

include(cmake/Formatting.cmake)

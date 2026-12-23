# Made-up tickets for the speed tests. Not part of the download.
qt_add_library(saved_tickets STATIC saved_tickets.cpp saved_tickets.h)
target_include_directories(saved_tickets PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(saved_tickets PUBLIC slantcut_api PRIVATE slantcut_options)

qt_add_executable(make-saved-tickets main.cpp)
target_link_libraries(make-saved-tickets PRIVATE saved_tickets slantcut_options)
set_target_properties(make-saved-tickets PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)

# cmake --build ... --target saved-tickets-folder
add_custom_target(saved-tickets-folder
    COMMAND make-saved-tickets "${PROJECT_BINARY_DIR}/saved-tickets" 10000 VERBATIM)

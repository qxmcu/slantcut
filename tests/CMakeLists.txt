qt_add_executable(main_window_test unit/main_window_test.cpp)
target_link_libraries(main_window_test PRIVATE slantcut_ui slantcut_options Qt6::Test)
set_target_properties(main_window_test PROPERTIES MACOSX_BUNDLE FALSE)

add_test(NAME main_window_test COMMAND main_window_test)
set_tests_properties(main_window_test PROPERTIES TIMEOUT 60)
if(WIN32)
    # Windows finds the Qt DLLs through PATH.
    set_tests_properties(main_window_test PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    # Without a console, Qt sends results to the debugger log instead of the test output.
    set_property(TEST main_window_test APPEND PROPERTY ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1")
endif()

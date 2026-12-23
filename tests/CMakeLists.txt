# slantcut_add_test(<file without .cpp> <libraries...>)
function(slantcut_add_test file)
    get_filename_component(name "${file}" NAME)
    qt_add_executable(${name} "${file}.cpp")
    target_link_libraries(${name} PRIVATE ${ARGN} slantcut_options Qt6::Test)
    target_compile_definitions(${name} PRIVATE
        SLANTCUT_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    set_target_properties(${name} PROPERTIES MACOSX_BUNDLE FALSE)

    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 180)
    if(WIN32)
        # Windows finds the Qt DLLs through PATH.
        set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        # Without a console, Qt sends results to the debugger log instead of the test output.
        set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1")
    endif()
endfunction()

slantcut_add_test(unit/adf_document_test slantcut_core)
slantcut_add_test(unit/main_window_test slantcut_ui)
slantcut_add_test(unit/rich_text_converter_test slantcut_ui)
slantcut_add_test(ui/rich_text_editor_test slantcut_ui)
slantcut_add_test(unit/jira_client_test slantcut_api fake_jira)
slantcut_add_test(unit/saved_source_test slantcut_api saved_tickets)
slantcut_add_test(unit/session_test slantcut_api fake_jira)
slantcut_add_test(unit/sign_in_test slantcut_api fake_jira)
slantcut_add_test(unit/token_store_test slantcut_platform)
slantcut_add_test(unit/ticket_view_test slantcut_ui fake_jira)
slantcut_add_test(ui/main_screen_test slantcut_ui fake_jira)
slantcut_add_test(ui/sample_screen_test slantcut_ui)
slantcut_add_test(ui/sign_in_screen_test slantcut_ui fake_jira)
slantcut_add_test(speed/speed_test slantcut_ui saved_tickets fake_jira)

set_tests_properties(speed_test PROPERTIES TIMEOUT 400)
# The longest time for one frame of a scroll, in milliseconds. A Mac reads the picture of a window
# back slowly, so there it only has to keep up with a screen that shows 60 pictures a second.
target_compile_definitions(speed_test PRIVATE SLANTCUT_FRAME_LIMIT=$<IF:$<PLATFORM_ID:Darwin>,16.7,8.0>)

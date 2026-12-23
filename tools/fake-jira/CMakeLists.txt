qt_add_library(fake_jira STATIC
    fake_atlassian.cpp
    fake_atlassian.h
    fake_jira.cpp
    fake_jira.h
)
target_include_directories(fake_jira PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(fake_jira PUBLIC Qt6::Network PRIVATE slantcut_options)

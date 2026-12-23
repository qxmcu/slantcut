# "format" rewrites the code. "format-check" only reports, and is what CI runs.
find_program(CLANG_FORMAT clang-format
    HINTS "${PROJECT_SOURCE_DIR}/.venv/bin" "${PROJECT_SOURCE_DIR}/.venv/Scripts" NO_DEFAULT_PATH)

if(CLANG_FORMAT)
    file(GLOB_RECURSE formatted_files CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/app/*.cpp" "${PROJECT_SOURCE_DIR}/app/*.h"
        "${PROJECT_SOURCE_DIR}/tests/*.cpp" "${PROJECT_SOURCE_DIR}/tests/*.h"
        "${PROJECT_SOURCE_DIR}/tools/fake-jira/*.cpp" "${PROJECT_SOURCE_DIR}/tools/fake-jira/*.h")
    add_custom_target(format
        COMMAND "${CLANG_FORMAT}" -i ${formatted_files} VERBATIM)
    add_custom_target(format-check
        COMMAND "${CLANG_FORMAT}" --dry-run -Werror ${formatted_files} VERBATIM)
endif()

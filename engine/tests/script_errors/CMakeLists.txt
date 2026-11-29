# Where the script VM reports each error raised (platform/android_script_errors.hpp), through the production core and
# VM (tests/script_vm).
add_executable(script_errors_check check.cpp)
target_link_libraries(script_errors_check PRIVATE storm_script_vm storm_catch2_main)
storm_check_test(script_errors COMMAND script_errors_check
    ENV ASAN_OPTIONS=detect_leaks=0 XDG_DATA_HOME=${CMAKE_BINARY_DIR}/tmp/script_errors
    INPUTS ${src}/libs/core ${src}/libs/util/include/platform ${CMAKE_CURRENT_SOURCE_DIR})

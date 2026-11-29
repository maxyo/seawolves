# The hero and place a save record carries (xinterface save_identity), answered by the game's functions through the
# production core and VM (tests/script_vm), with no interface scripts attached: as a build without the touch UI.
add_executable(save_identity_check check.cpp ${src}/libs/xinterface/src/save_identity.cpp)
target_include_directories(save_identity_check PRIVATE ${src}/libs/xinterface/src)
target_link_libraries(save_identity_check PRIVATE storm_script_vm storm_catch2_main)
storm_check_test(save_identity COMMAND save_identity_check ENV ASAN_OPTIONS=detect_leaks=0
    INPUTS ${src}/libs/core ${src}/libs/xinterface/src/save_identity.cpp ${CMAKE_CURRENT_SOURCE_DIR})

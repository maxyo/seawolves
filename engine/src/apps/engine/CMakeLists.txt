if(ANDROID)
set(SYSTEM_DEPS log android)
else()
set(SYSTEM_DEPS "")
endif()

STORM_SETUP(
    TARGET_NAME engine
    TYPE executable
    DEPENDENCIES

    # internal
    core
    diagnostics
    script_segments
    util
    window

    # external
    $<$<NOT:$<BOOL:${ANDROID}>>:mimalloc>
    ${SDL2_LIBRARIES}
    zlib

    # system
    ${SYSTEM_DEPS}
)
# The script cache is keyed on the binary's build ID (core compiler.cpp EngineBuildId): always link one.
target_link_options(engine PRIVATE "-Wl,--build-id=sha1")
storm_build_stamp(engine WATERMARK)
if(WIN32)
    target_sources(engine PRIVATE windows/engine.rc)
    set_property(SOURCE windows/engine.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/windows/engine.manifest")
endif()

if(ANDROID)
    set_target_properties(engine PROPERTIES VERSION "" SOVERSION "" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/game")
    # The APK takes the relief's ncnn graphs (assets) from the same <build>/game directory: building the engine puts
    # them there (src/libs/relief/README.md); ncnn itself is linked into libengine.so.
    add_dependencies(engine storm_relief_model_files)
endif()


if(NOT ANDROID)
    # The engine's own settings file (platform/desktop_settings.hpp).
    include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
    target_link_libraries(engine PRIVATE nlohmann_json::nlohmann_json storm_ui storm_ui_bgfx) # the launcher's screen

    # The layers laid over the game, installed beside the engine as the APK carries them (README.md, "Where files
    # live"): the engine's techniques and the application's script fixes for desktop, written by the application's own
    # packagers.
    set(STORM_SCRIPT_PATCHES "${CMAKE_SOURCE_DIR}/../app/script-patches" CACHE PATH
        "The application's script-patches folder (sets/<set>/set.json), beside its tools/android/script_patch_assets.py")
    set(packager "${STORM_SCRIPT_PATCHES}/../tools/android/script_patch_assets.py")
    if(NOT EXISTS "${STORM_SCRIPT_PATCHES}/sets" OR NOT EXISTS "${packager}")
        message(FATAL_ERROR "STORM_SCRIPT_PATCHES=${STORM_SCRIPT_PATCHES}: no sets/ or no ${packager}; set it to the "
                            "repository's app/script-patches")
    endif()
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    file(GLOB_RECURSE techniques CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/techniques/*")
    file(GLOB_RECURSE patch_sets CONFIGURE_DEPENDS "${STORM_SCRIPT_PATCHES}/sets/*")
    set(layers "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/layers")
    add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/layers.stamp"
        COMMAND "${Python3_EXECUTABLE}" "${STORM_SCRIPT_PATCHES}/../tools/android/mobile_ui_assets.py" shaders
                "${CMAKE_SOURCE_DIR}" "${layers}/engine-shaders"
        COMMAND "${Python3_EXECUTABLE}" "${packager}" layer --platform desktop --source "${STORM_SCRIPT_PATCHES}"
                --out "${layers}/script-patches"
        COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/layers.stamp"
        DEPENDS ${techniques} ${patch_sets} "${packager}" "${STORM_SCRIPT_PATCHES}/../tools/android/mobile_ui_assets.py"
        COMMENT "Installing the engine's layers in ${layers}"
        VERBATIM)
    add_custom_target(storm_engine_layers DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/layers.stamp")
    add_dependencies(engine storm_engine_layers)

    # The interface's pack, generated from the application's design sources: the launcher's screens, and in the
    # development build with the touch interface the game's.
    set(STORM_MOBILE_UI "${STORM_SCRIPT_PATCHES}/../mobile-ui" CACHE PATH "The application's mobile-ui folder")
    if(NOT EXISTS "${STORM_MOBILE_UI}/design/build.py")
        message(FATAL_ERROR "STORM_MOBILE_UI=${STORM_MOBILE_UI}: no design/build.py")
    endif()
    file(GLOB_RECURSE pack_sources CONFIGURE_DEPENDS "${STORM_MOBILE_UI}/design/*"
         "${STORM_MOBILE_UI}/../game-settings/settings.json")
    list(FILTER pack_sources EXCLUDE REGEX "/__pycache__/")
    add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ui-pack.stamp"
        COMMAND "${Python3_EXECUTABLE}" "${STORM_MOBILE_UI}/design/build.py" --pack "${layers}/ui"
                --engine-root "${CMAKE_SOURCE_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/ui-pack.stamp"
        DEPENDS ${pack_sources}
        COMMENT "Installing the interface's pack in ${layers}/ui"
        VERBATIM)
    add_custom_target(storm_ui_pack DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/ui-pack.stamp")
    add_dependencies(engine storm_ui_pack)

    if(STORM_TOUCH_UI)
        # The touch interface's scripts as the APK carries them (the development build only: README.md, "Linux").
        set(layer_writer "${STORM_MOBILE_UI}/../tools/android/mobile_ui_assets.py")
        if(NOT EXISTS "${layer_writer}")
            message(FATAL_ERROR "STORM_MOBILE_UI=${STORM_MOBILE_UI}: no ${layer_writer}")
        endif()
        file(GLOB_RECURSE mobile_ui_sources CONFIGURE_DEPENDS "${STORM_MOBILE_UI}/PROGRAM/*" "${STORM_MOBILE_UI}/design/*")
        list(FILTER mobile_ui_sources EXCLUDE REGEX "/__pycache__/")
        add_custom_command(
            OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/mobile-ui.stamp"
            COMMAND "${Python3_EXECUTABLE}" "${layer_writer}" layer "${STORM_MOBILE_UI}" "${layers}/mobile-ui"
            COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/mobile-ui.stamp"
            DEPENDS ${mobile_ui_sources} "${layer_writer}"
            COMMENT "Installing the touch interface's layer in ${layers}/mobile-ui"
            VERBATIM)
        add_custom_target(storm_mobile_ui_layer DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/mobile-ui.stamp")
        add_dependencies(engine storm_mobile_ui_layer)
    else()
        # Our settings in the games' own options screens (the touch interface has a settings screen of its own).
        set(settings_source "${STORM_SCRIPT_PATCHES}/../game-settings")
        set(settings_writer "${STORM_SCRIPT_PATCHES}/../tools/android/game_settings_assets.py")
        file(GLOB_RECURSE settings_files CONFIGURE_DEPENDS "${settings_source}/*")
        add_custom_command(
            OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/game-settings.stamp"
            COMMAND "${Python3_EXECUTABLE}" "${settings_writer}" layer "${settings_source}" "${layers}/game-settings"
            COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/game-settings.stamp"
            DEPENDS ${settings_files} "${settings_writer}"
            COMMENT "Installing the settings of the games' own screens in ${layers}/game-settings"
            VERBATIM)
        add_custom_target(storm_game_settings_layer DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/game-settings.stamp")
        add_dependencies(engine storm_game_settings_layer)
    endif()
endif()

STORM_SETUP(
    TARGET_NAME weather
    TYPE storm_module
    DEPENDENCIES collide core geometry renderer scene_environment sea ship sound_service
)

# The engine's own environment data (data/, scene_environment's README) compiled in: a game without its own time of day
# takes it.
file(GLOB_RECURSE default_environment CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/*.json")
list(SORT default_environment)
set(STORM_DEFAULT_ENVIRONMENT "")
list(LENGTH default_environment STORM_DEFAULT_ENVIRONMENT_COUNT)
foreach(file IN LISTS default_environment)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    file(RELATIVE_PATH name "${CMAKE_CURRENT_SOURCE_DIR}/data" "${file}")
    file(READ "${file}" text)
    string(APPEND STORM_DEFAULT_ENVIRONMENT "        {\"${name}\", R\"environment_json(${text})environment_json\"},\n")
endforeach()
configure_file(src/default_environment.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/default_environment.hpp" @ONLY)
target_include_directories(weather PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

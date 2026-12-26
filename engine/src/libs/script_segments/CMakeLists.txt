# The interface scripts attached to a game's program: README.md.
STORM_SETUP(
    TARGET_NAME script_segments
    TYPE library
    DEPENDENCIES core util
)
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
target_link_libraries(script_segments PRIVATE nlohmann_json::nlohmann_json)

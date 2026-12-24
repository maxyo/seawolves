# Models whose locators place props of the game's object library: read here for locations, ships and islands.
STORM_SETUP(
    TARGET_NAME object_container
    TYPE library
    DEPENDENCIES core geometry
)
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
target_link_libraries(object_container PUBLIC nlohmann_json::nlohmann_json)

STORM_SETUP(
    TARGET_NAME sea_ai
    TYPE storm_module
    DEPENDENCIES collide core geometry island location model particles renderer sea ship
)
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
target_link_libraries(sea_ai PRIVATE nlohmann_json::nlohmann_json)

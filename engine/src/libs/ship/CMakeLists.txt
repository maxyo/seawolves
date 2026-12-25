STORM_SETUP(
    TARGET_NAME ship
    TYPE storm_module
    DEPENDENCIES collide core geometry island location model object_container sea sea_ai particles renderer scene_data sound_service
)

include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
target_link_libraries(ship PRIVATE nlohmann_json::nlohmann_json)

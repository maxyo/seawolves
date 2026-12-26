STORM_SETUP(
    TARGET_NAME xinterface
    TYPE storm_module
    DEPENDENCIES animation core geometry model renderer sound_service util video
    TEST_DEPENDENCIES catch2
)

include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
target_link_libraries(xinterface PRIVATE nlohmann_json::nlohmann_json)

STORM_SETUP(
    TARGET_NAME diagnostics
    TYPE library
    DEPENDENCIES core util spdlog
)# Logs/facts.log records are JSON objects (logging.cpp).
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
target_link_libraries(diagnostics PRIVATE nlohmann_json::nlohmann_json)

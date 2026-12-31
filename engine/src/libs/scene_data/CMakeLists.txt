# The scene data parsers (include/storm/scene_data/scene_data.hpp), over nlohmann/json.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
add_library(scene_data STATIC src/json_reader.cpp src/model_material.cpp src/model_text.cpp src/skin_scheme.cpp src/lighting_preset.cpp src/tone_mapping.cpp
    src/time_of_day.cpp src/game_adjustment.cpp src/atmosphere.cpp src/mesh_lod_profiles.cpp src/grass_cover.cpp src/sun_shadows.cpp src/texture_library.cpp
    src/fft_sea_settings.cpp src/surf_map.cpp src/interior_lighting.cpp
    src/terrain_paint.cpp src/spline_roads.cpp src/world_pickups.cpp)
target_compile_features(scene_data PUBLIC cxx_std_20)
target_include_directories(scene_data PUBLIC include PRIVATE src ${CMAKE_CURRENT_LIST_DIR}/../util/include)
target_link_libraries(scene_data PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(scene_data PROPERTIES POSITION_INDEPENDENT_CODE ON)

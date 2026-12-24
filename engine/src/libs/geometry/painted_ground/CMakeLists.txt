# A painted ground's mesh made ready to draw and the roads cut into it (painted_ground.hpp). No engine dependencies but
# GLM, the parsed files (scene_data) and the painted vertex: tests/painted_ground builds it alone.
add_library(storm_painted_ground STATIC painted_ground.cpp painted_ground.hpp road_strip.cpp road_strip.hpp)
target_compile_features(storm_painted_ground PUBLIC cxx_std_20)
include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/glm.cmake")
target_include_directories(storm_painted_ground PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../math/include" "${CMAKE_CURRENT_SOURCE_DIR}/../../renderer_bgfx/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../util/include") # sha256.hpp
target_link_libraries(storm_painted_ground PUBLIC glm::glm-header-only scene_data)
set_target_properties(storm_painted_ground PROPERTIES POSITION_INDEPENDENT_CODE ON)

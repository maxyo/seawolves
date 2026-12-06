STORM_SETUP(
    TARGET_NAME renderer
    TYPE storm_module
    DEPENDENCIES core util storm_bgfx storm_foliage
)

# Renderer-neutral resource contracts use bounded std::span views.
target_compile_features(renderer PUBLIC cxx_std_20)

# Renderer drives the bgfx shim's device directly (renderer_bgfx/src/shim): the two halves of one renderer.
target_include_directories(renderer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../renderer_bgfx/src")
# The checked .tx header (texture/core/tx_header.hpp).
target_link_libraries(renderer PRIVATE storm_texture_core)
# The engine's technique layer's file list (platform/storage.hpp).
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/nlohmann_json.cmake")
target_link_libraries(renderer PRIVATE nlohmann_json::nlohmann_json)
# The desktop's settings screen (src/settings_screen.cpp) draws with Dear ImGui (renderer_bgfx/CMakeLists.txt) and
# reads the game's language from the string service's interface.
if(NOT ANDROID)
    target_link_libraries(renderer PRIVATE storm_dear_imgui)
    target_include_directories(renderer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../xinterface/src")
endif()

# The far LOD simplifier (src/libs/geometry/far_lod) on synthetic models, and the GEOM runtime integration: the real
# geometry translation units, their posted bake advanced by hand, recording host fixtures for the services.
set(CMAKE_CXX_FLAGS "-O3 -DNDEBUG")
add_subdirectory("${src}/libs/geometry/far_lod" library)
storm_host_check(far_lod OPTIONS ${warnings} LIBS storm_far_lod CATCH2)
storm_host_check(far_lod.open_edges SOURCES open_edges_check.cpp OPTIONS ${warnings} LIBS storm_far_lod CATCH2)
storm_host_check(far_lod.runtime SOURCES runtime_check.cpp ${src}/libs/geometry/src/geom_far_lod.cpp
        ${src}/libs/geometry/src/geom_static.cpp ${src}/libs/geometry/src/geom_painted.cpp
        ${src}/libs/geometry/src/geom_text.cpp
        ${src}/libs/geometry/src/collide.cpp ${src}/libs/renderer_bgfx/fx/src/halo_shape.cpp
    INCLUDES ${glm_headers} ${src}/libs/geometry/src ${src}/libs/geometry/include ${src}/libs/core/include
             ${src}/libs/renderer_bgfx/include ${src}/libs/renderer_bgfx/fx/include
             ${src}/libs/renderer_bgfx/log/include ${src}/libs/scene_environment/include ${src}/libs/util/include
             ${fmt_headers}
    DEFINES FMT_HEADER_ONLY SPDLOG_FMT_EXTERNAL OPTIONS -Wall -Wextra -Wno-multichar
    LIBS storm_far_lod storm_painted_ground scene_data CATCH2)
# The models of an installed game ($STORM_GAME_DIR; not run without one).
storm_check_test(far_lod.runtime.corpus COMMAND far_lod.runtime "[corpus]" LABELS game TIMEOUT 1800)

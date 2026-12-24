# The painted ground's mesh and its roads (src/libs/geometry/painted_ground) on meshes made here; "[corpus]": every
# painted model of the installed game in $STORM_GAME_DIR.
add_subdirectory("${src}/libs/geometry/painted_ground" library)
storm_host_check(painted_ground OPTIONS ${warnings} -Wno-multichar LIBS storm_painted_ground CATCH2)
target_include_directories(painted_ground PRIVATE ${src}/libs/geometry/src ${util_include})
storm_check_test(painted_ground.corpus COMMAND painted_ground "[corpus]" LABELS game TIMEOUT 600)

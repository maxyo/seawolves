add_subdirectory(far_lod)
add_subdirectory(painted_ground)

STORM_SETUP(
    TARGET_NAME geometry
    TYPE storm_module
    DEPENDENCIES core renderer storm_far_lod storm_painted_ground scene_data
)
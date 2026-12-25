STORM_SETUP(
    TARGET_NAME sea
    TYPE storm_module
    DEPENDENCIES core renderer sea_ai scene_data
)

# The engine's own sea settings (data/default_sea.json) compiled in: a game without its own FFT settings takes them.
set(default_sea "${CMAKE_CURRENT_SOURCE_DIR}/data/default_sea.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${default_sea}")
file(READ "${default_sea}" STORM_DEFAULT_SEA_JSON)
configure_file(src/default_sea.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/default_sea.hpp" @ONLY)
target_include_directories(sea PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# The wave field's loops are written for vectors: GCC vectorises them only from -O3 (clang from -O2).
set_property(SOURCE src/ocean_fft.cpp src/ocean_synthesis.cpp src/ocean_foam.cpp src/ocean_field.cpp
    APPEND PROPERTY COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU>:-O3>")

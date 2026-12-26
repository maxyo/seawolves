# stb_image, the copy bimg bundles (pin bimg in engine/pins.json; bimg's sources only, nothing of bimg is built):
# storm_stb_image gives the include path of <stb/stb_image.h>; each user compiles its own static copy with the decoders
# it needs. Requires storm_fetch_pin (cmake/StormBuildCache.cmake). The engine build may have populated bimg already.
include_guard(GLOBAL)
include(FetchContent)
storm_fetch_pin(storm_bimg bimg STORM_POPULATE_ONLY)
FetchContent_MakeAvailable(storm_bimg)
add_library(storm_stb_image INTERFACE)
target_include_directories(storm_stb_image SYSTEM INTERFACE "${storm_bimg_SOURCE_DIR}/3rdparty")

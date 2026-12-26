# The reader of Caribbean Legend's own save files (README.md): their parts unpacked by core's save container
# (core/src/save_file.hpp, header-only, over zlib and zstd's decoder).
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/zstd.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/stb_image.cmake") # a save's JPEG picture
add_library(save_highseas STATIC src/save_file.cpp src/state.cpp src/events.cpp src/picture.cpp src/sea_state.cpp)
target_compile_features(save_highseas PUBLIC cxx_std_20)
target_include_directories(save_highseas PUBLIC include PRIVATE src ${CMAKE_CURRENT_LIST_DIR}/../util/include
    ${CMAKE_CURRENT_LIST_DIR}/../core/src)
target_link_libraries(save_highseas PRIVATE storm_zstd_decoder storm_stb_image z)
set_target_properties(save_highseas PROPERTIES POSITION_INDEPENDENT_CODE ON)

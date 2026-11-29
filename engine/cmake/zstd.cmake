# zstd's decoder (BSD-3-Clause, used under that licence of its dual BSD-3-Clause OR GPL-2.0-only; pin zstd in
# engine/pins.json): storm_zstd_decoder, the library's common and decompress parts only. Licence:
# third_party/licenses/zstd-BSD-3-Clause.txt. Requires storm_fetch_pin (cmake/StormBuildCache.cmake).
# Offline: -DFETCHCONTENT_SOURCE_DIR_STORM_ZSTD.
include_guard(GLOBAL)
include(FetchContent)
storm_fetch_pin(storm_zstd zstd STORM_POPULATE_ONLY)
FetchContent_MakeAvailable(storm_zstd)

set(zstd_lib "${storm_zstd_SOURCE_DIR}/lib")
add_library(storm_zstd_decoder STATIC
    "${zstd_lib}/common/debug.c"
    "${zstd_lib}/common/entropy_common.c"
    "${zstd_lib}/common/error_private.c"
    "${zstd_lib}/common/fse_decompress.c"
    "${zstd_lib}/common/xxhash.c"
    "${zstd_lib}/common/zstd_common.c"
    "${zstd_lib}/decompress/huf_decompress.c"
    "${zstd_lib}/decompress/zstd_ddict.c"
    "${zstd_lib}/decompress/zstd_decompress.c"
    "${zstd_lib}/decompress/zstd_decompress_block.c")
target_include_directories(storm_zstd_decoder SYSTEM PUBLIC "${zstd_lib}")
# The C Huffman decoder instead of its x86-64 assembly: one code path on every ABI, no assembler source to build.
target_compile_definitions(storm_zstd_decoder PRIVATE ZSTD_DISABLE_ASM)
# zstd.h marks its API visible by default: kept hidden, it is not exported from the engine's shared library.
target_compile_definitions(storm_zstd_decoder PUBLIC ZSTDLIB_VISIBLE= ZSTDERRORLIB_VISIBLE=)
set_target_properties(storm_zstd_decoder PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

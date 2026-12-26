# The reader of the newer game's save format (src/libs/save_highseas), compiled with the sanitizers for its checks;
# zstd's decoder is not. save_highseas.corpus reads the game's own saves in $STORM_HIGHSEAS_SAVES (Not Run without).
add_subdirectory("${src}/libs/save_highseas" library)
target_compile_options(save_highseas PRIVATE -O1 -g ${warnings} ${asan_strict})
storm_host_check(save_highseas.reader OPTIONS -g ${warnings} ${asan_strict} LIBS save_highseas z CATCH2
    INPUTS ${src}/libs/save_highseas ${src}/libs/core/src/save_file.hpp)
storm_host_check(save_highseas.sea SOURCES sea.cpp INCLUDES ${util_include} OPTIONS -g ${warnings} ${asan_strict}
    LIBS save_highseas z CATCH2 INPUTS ${src}/libs/save_highseas)
storm_host_check(save_highseas.fuzz SOURCES fuzz.cpp OPTIONS -O1 -g ${warnings} ${asan_strict} LIBS save_highseas z
    INPUTS ${src}/libs/save_highseas ${src}/libs/core/src/save_file.hpp)
storm_host_check(save_highseas.corpus SOURCES dump.cpp INCLUDES ${util_include} OPTIONS -O1 -g ${warnings} ${asan_strict}
    LIBS save_highseas LABELS game TIMEOUT 600)

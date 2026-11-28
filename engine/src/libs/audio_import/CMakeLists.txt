# FMOD Studio banks for the engine's sound events and the host import tool (README.md): FSB5 samples remuxed into Ogg
# Vorbis, the string table and the event data. No FMOD code; neither libogg nor libvorbis is linked.
add_library(audio_import STATIC src/bank.cpp src/bank_events.cpp src/fsb5.cpp src/ogg.cpp src/string_table.cpp
                                src/vorbis_remux.cpp)
target_include_directories(audio_import PUBLIC include)
target_compile_features(audio_import PUBLIC cxx_std_20)
# The platform's zlib on Android and on the host alike (cmake/android.cmake).
target_link_libraries(audio_import PRIVATE z)
set_target_properties(audio_import PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    target_compile_options(audio_import PRIVATE -Wall -Wextra)
endif()

# The Vorbis setup table (VorbisSetupTable::builtIn), made by the host tool from the pinned libvorbis. The tool itself
# builds only the library above.
if(NOT STORM_AUDIO_IMPORT_TOOL)
    include("${CMAKE_CURRENT_LIST_DIR}/cmake/vorbis_setups.cmake")
    add_library(audio_import_setups STATIC src/vorbis_setups.cpp)
    target_include_directories(audio_import_setups PRIVATE "${storm_vorbis_setups_dir}")
    target_link_libraries(audio_import_setups PUBLIC audio_import PRIVATE z)
    set_target_properties(audio_import_setups PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

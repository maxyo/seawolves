# storm-audio-import, a host tool: FMOD Studio banks (FSB5 Vorbis) and WAV files into Ogg Vorbis, the bank event data
# as JSON, and the Vorbis setup table the engine builds in (src/libs/audio_import/README.md). Its encoder library
# audio_import_encode (libvorbis) is never linked into the engine.
#   cmake -S tools/audio-import -B build/audio-import -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/audio-import
# The host checks build both inside their project (tests/CMakeLists.txt).
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.28)
    project(storm_audio_import LANGUAGES C CXX)
    include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/StormBuildCache.cmake")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/cmake/xiph.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/nlohmann_json.cmake")
if(NOT TARGET audio_import)
    set(STORM_AUDIO_IMPORT_TOOL ON)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../src/libs/audio_import" audio_import_core)
endif()

add_library(audio_import_encode STATIC src/vorbis_modes.c src/vorbis_setup.cpp src/wav_encode.cpp)
target_include_directories(audio_import_encode PUBLIC include)
target_link_libraries(audio_import_encode PUBLIC audio_import storm_vorbis storm_ogg PRIVATE z)
# libvorbis lib/codec_internal.h: the encoder modes' block flags for the setup table.
target_include_directories(audio_import_encode SYSTEM PRIVATE "${storm_vorbis_lib}")

add_executable(storm-audio-import main.cpp)
target_link_libraries(storm-audio-import PRIVATE audio_import_encode nlohmann_json::nlohmann_json)
if(NOT MSVC)
    target_compile_options(audio_import_encode PRIVATE -Wall -Wextra)
    target_compile_options(storm-audio-import PRIVATE -Wall -Wextra)
endif()

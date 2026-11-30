# Dependencies of the Windows desktop engine, cross-compiled on Linux with mingw-w64
# (-DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/windows-x86_64.cmake; README.md, "Windows"): the pinned sources
# (cmake/engine_dependencies.cmake), mimalloc, SDL2 and zlib built from their pins, FFmpeg's DLLs. Everything the engine
# loads lands beside engine.exe in the build directory.
if(NOT MINGW)
    message(FATAL_ERROR "The Windows engine is built with mingw-w64: -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/windows-x86_64.cmake")
endif()
enable_language(RC) # the manifest (src/apps/engine/windows)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
add_compile_options(-fsigned-char)
# Windows 10 or newer: the UTF-8 code page of the manifest (src/apps/engine/windows) needs 1903.
add_compile_definitions(_WIN32_WINNT=0x0A00 WINVER=0x0A00)
# The engine's main() is the program's entry point; SDL2main's is not used.
add_compile_definitions(SDL_MAIN_HANDLED)
# The compiler's runtimes (libstdc++, libgcc, winpthread, libgomp) linked in: nothing of the compiler beside engine.exe.
# find_library takes the static archives too, not the DLLs' import libraries.
add_link_options(-static)
set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
include(engine_dependencies)
# The notices of the runtimes linked in (the mingw-w64 CRT and winpthreads; libstdc++, libgcc and libgomp under the
# GCC Runtime Library Exception), as the toolchain's Debian and Ubuntu packages carry them.
foreach(pair "mingw-w64-common:mingw-w64-runtime" "gcc-mingw-w64-base:gcc-runtime")
    string(REPLACE ":" ";" pair "${pair}")
    list(GET pair 0 package)
    list(GET pair 1 name)
    set(notice "/usr/share/doc/${package}/copyright")
    if(NOT EXISTS "${notice}")
        message(FATAL_ERROR "${notice} is missing: the Windows build needs Debian's or Ubuntu's mingw-w64 packages, whose "
                            "licence notices the package ships")
    endif()
    configure_file("${notice}" "${storm_licenses}/${name}-copyright.txt" COPYONLY)
endforeach()

storm_fetch_pin(storm_sdl sdl STORM_POPULATE_ONLY)
FetchContent_MakeAvailable(storm_sdl)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
# SDL 2.0.18 asks for CMake 3.0's policies, which CMake 4 no longer has. Its Windows.Gaming.Input joystick backend
# does not compile against mingw-w64's headers; controllers go through XInput and DirectInput.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(HAVE_WINDOWS_GAMING_INPUT_H OFF CACHE INTERNAL "")
add_subdirectory("${storm_sdl_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/sdl" EXCLUDE_FROM_ALL)
unset(CMAKE_POLICY_VERSION_MINIMUM)
# The engine includes <SDL2/SDL.h> as well as <SDL_rwops.h>, as a system's SDL install lays them out.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/sdl-include")
file(CREATE_LINK "${storm_sdl_SOURCE_DIR}/include" "${CMAKE_BINARY_DIR}/sdl-include/SDL2" SYMBOLIC)
add_library(sdl INTERFACE)
target_include_directories(sdl INTERFACE "${CMAKE_BINARY_DIR}/sdl-include")
target_link_libraries(sdl INTERFACE SDL2)
set(SDL2_LIBRARIES sdl)
configure_file("${storm_sdl_SOURCE_DIR}/LICENSE.txt" "${storm_licenses}/SDL-LICENSE.txt" COPYONLY)

include(mimalloc)

# zlib's own build files would also build its examples and install rules: its library sources are compiled here, as
# the target `z`, the name the libraries link it by on Linux and Android (-lz).
storm_fetch_pin(storm_zlib zlib STORM_POPULATE_ONLY)
FetchContent_MakeAvailable(storm_zlib)
add_library(z STATIC)
foreach(name adler32 compress crc32 deflate gzclose gzlib gzread gzwrite infback inffast inflate inftrees trees uncompr
             zutil)
    target_sources(z PRIVATE "${storm_zlib_SOURCE_DIR}/${name}.c")
endforeach()
# zlib.h is a system header on Linux and Android, included by sources that do not link zlib themselves.
foreach(lang C CXX)
    list(APPEND CMAKE_${lang}_STANDARD_INCLUDE_DIRECTORIES "${storm_zlib_SOURCE_DIR}")
endforeach()
target_compile_options(z PRIVATE -w)
add_library(zlib INTERFACE)
target_link_libraries(zlib INTERFACE z)
configure_file("${storm_zlib_SOURCE_DIR}/LICENSE" "${storm_licenses}/zlib-LICENSE" COPYONLY)

include(ffmpeg)
storm_ffmpeg(windows-x86_64)
set(STORM_BUILD_PLATFORM Windows_x86_64) # the watermark's platform (cmake/build_stamp.cmake)

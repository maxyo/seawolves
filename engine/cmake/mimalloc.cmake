# mimalloc, the desktop engine's allocator (cmake/host.cmake, cmake/windows.cmake; Android keeps Bionic's), as a shared
# library: the desktop packages ship it with its licence in engine-licenses.
storm_fetch_pin(storm_mimalloc mimalloc STORM_POPULATE_ONLY)
FetchContent_MakeAvailable(storm_mimalloc)
set(MI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MI_BUILD_STATIC OFF CACHE BOOL "" FORCE)
set(MI_BUILD_OBJECT OFF CACHE BOOL "" FORCE)
set(MI_OVERRIDE OFF CACHE BOOL "" FORCE)
set(MI_WIN_REDIRECT OFF CACHE BOOL "" FORCE) # its prebuilt mimalloc-redirect.dll serves only an override
add_subdirectory("${storm_mimalloc_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/mimalloc" EXCLUDE_FROM_ALL)
configure_file("${storm_mimalloc_SOURCE_DIR}/LICENSE" "${storm_licenses}/mimalloc-LICENSE" COPYONLY)

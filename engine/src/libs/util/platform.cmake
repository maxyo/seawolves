# storm_platform: the operating system layer (include/platform/system.hpp, process_memory.hpp, module_build_id.hpp) for
# the libraries that take nothing else of util: its headers and, on Windows, their implementation. Included by every
# project that builds one of them (the engine through util, the renderer's stand-alone builds).
if(NOT TARGET storm_platform)
    if(WIN32)
        add_library(storm_platform STATIC "${CMAKE_CURRENT_LIST_DIR}/windows/system.cpp")
        target_include_directories(storm_platform PUBLIC "${CMAKE_CURRENT_LIST_DIR}/include")
        target_link_libraries(storm_platform PUBLIC psapi)
    else()
        add_library(storm_platform INTERFACE)
        target_include_directories(storm_platform INTERFACE "${CMAKE_CURRENT_LIST_DIR}/include")
    endif()
endif()

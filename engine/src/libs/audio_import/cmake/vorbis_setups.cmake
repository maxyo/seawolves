# vorbis_setups.inc: the Vorbis setup headers of the pinned libvorbis encoder, made once per machine by the host tool
# (tools/audio-import, `storm-audio-import setup-table`) into ${STORM_DEPS_CACHE}/vorbis-setups-<key>, under a lock so
# concurrent builds share one run; host and cross builds alike. The key covers the libogg/libvorbis pins and the
# tool's and library's sources. Sets storm_vorbis_setups_dir.
include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/StormBuildCache.cmake")
set(storm_vorbis_setups_root "${CMAKE_CURRENT_LIST_DIR}/../../../..")
set(key "")
foreach(pin libogg libvorbis)
    storm_pin(${pin} commit commit)
    string(APPEND key "${commit};")
endforeach()
file(GLOB_RECURSE storm_vorbis_setups_inputs "${storm_vorbis_setups_root}/tools/audio-import/*"
     "${CMAKE_CURRENT_LIST_DIR}/../include/*" "${CMAKE_CURRENT_LIST_DIR}/../src/*" "${CMAKE_CURRENT_LIST_DIR}/../CMakeLists.txt")
list(SORT storm_vorbis_setups_inputs)
foreach(input ${storm_vorbis_setups_inputs})
    file(SHA256 "${input}" digest)
    string(APPEND key "${digest};")
endforeach()
string(SHA256 key "${key}")
string(SUBSTRING "${key}" 0 16 key)
set(storm_vorbis_setups_dir "${STORM_DEPS_CACHE}/vorbis-setups-${key}")
set(table "${storm_vorbis_setups_dir}/vorbis_setups.inc")
if(NOT EXISTS "${table}")
    file(MAKE_DIRECTORY "${STORM_DEPS_CACHE}")
    file(LOCK "${storm_vorbis_setups_dir}.lock" TIMEOUT 3600)
    if(NOT EXISTS "${table}")
        message(STATUS "Making the Vorbis setup table once for these pins and sources: ${storm_vorbis_setups_dir}")
        set(build "${storm_vorbis_setups_dir}/build")
        foreach(step
                "-S;${storm_vorbis_setups_root}/tools/audio-import;-B;${build};-G;Ninja;-DCMAKE_BUILD_TYPE=Release;-DSTORM_DEPS_CACHE=${STORM_DEPS_CACHE}"
                "--build;${build};--target;storm-audio-import")
            execute_process(COMMAND "${CMAKE_COMMAND}" -E env ${STORM_HOST_BUILD_ENV} "CCACHE_BASEDIR=${build}"
                "${CMAKE_COMMAND}" ${step}
                RESULT_VARIABLE result)
            if(NOT result EQUAL 0)
                message(FATAL_ERROR "Building the host audio import tool in ${build} failed")
            endif()
        endforeach()
        execute_process(COMMAND "${build}/storm-audio-import" setup-table "${table}.part" RESULT_VARIABLE result)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "storm-audio-import setup-table failed")
        endif()
        file(RENAME "${table}.part" "${table}")
        file(REMOVE_RECURSE "${build}")
    endif()
    file(LOCK "${storm_vorbis_setups_dir}.lock" RELEASE)
endif()
message(STATUS "Vorbis setup table: ${table}")

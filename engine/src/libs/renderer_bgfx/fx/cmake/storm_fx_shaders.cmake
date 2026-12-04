# storm_fx_add_shader(<list-var> <name> <source> [DEFINES A B=1 ...] [GLES <profile>])
#
# Registers one shader variant. <name> must start with vs_, fs_ or cs_ (compute); several
# variants may share a source and differ only in their defines. GLES: its OpenGL ES profile when it needs a newer one
# than STORM_FX_SHADER_PROFILE (images, compute: 320_es); the renderer runs it only where the device has that version.
#
# storm_fx_build_shaders(TARGET <interface target> NAMESPACE <id> VARYING <varying.def.sc>
#                        INCLUDES <dir>... SHADERS <entries>)
#
# Compiles every registered variant with the pinned bgfx shaderc:
#   * for both backends of the engine under <build>/shaders-gen/<NAMESPACE>/: <name>.bin (OpenGL ES,
#     STORM_FX_SHADER_PROFILE, default 300_es, array <name>) and <name>.spv.bin (Vulkan, profile spirv, array
#     <name>_spv), held as data by the static library TARGET (renderer_bgfx/cmake/shader_blobs.py), which exposes
#     includes.inc (every blob) and table.inc (one FX_SHADER(name) line per variant);
#     storm/render/shader_blob.hpp picks the blob of the running backend;
#   * target `<TARGET>_all_profiles` additionally compiles each variant for Metal so that no shader
#     silently loses that backend.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/shader_blobs.cmake")
# A variant depends on the files it includes: shaderc_cache.py writes them to <output>.d (DEPFILE, absolute paths).
if(POLICY CMP0116)
    cmake_policy(SET CMP0116 NEW)
endif()

function(storm_fx_add_shader list_var name source)
    cmake_parse_arguments(arg "" "GLES" "DEFINES" ${ARGN})
    string(REPLACE ";" "," defines "${arg_DEFINES}")
    set(${list_var} ${${list_var}} "${name}|${source}|${defines}|${arg_GLES}" PARENT_SCOPE)
endfunction()

function(storm_fx_build_shaders)
    if(NOT STORM_SHADERC_LAUNCHER)
        message(FATAL_ERROR "STORM_SHADERC_LAUNCHER is not set: include renderer_bgfx/cmake/storm_shaderc.cmake first")
    endif()
    cmake_parse_arguments(arg "" "TARGET;NAMESPACE;VARYING" "INCLUDES;SHADERS" ${ARGN})
    set(gen_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders-gen/${arg_NAMESPACE}")
    set(check_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders-check/${arg_NAMESPACE}")
    file(MAKE_DIRECTORY "${gen_dir}" "${check_dir}/metal")
    set(include_args -i "${STORM_FX_BGFX_SHADER_INCLUDE}")
    foreach(dir ${arg_INCLUDES})
        list(APPEND include_args -i "${dir}")
    endforeach()
    set(outputs)
    set(check_outputs)
    set(names)
    set(table "")
    foreach(entry ${arg_SHADERS})
        string(REPLACE "|" ";" fields "${entry}|")
        list(GET fields 0 name)
        list(GET fields 1 source)
        list(GET fields 2 defines)
        list(GET fields 3 gles)
        if(NOT gles)
            set(gles ${STORM_FX_SHADER_PROFILE})
        endif()
        if(name MATCHES "^vs_")
            set(type vertex)
        elseif(name MATCHES "^fs_")
            set(type fragment)
        elseif(name MATCHES "^cs_")
            set(type compute)
        else()
            message(FATAL_ERROR "fx shader variant must be named vs_*, fs_* or cs_*: ${name}")
        endif()
        # FX_SHADER is always defined so the option never has an empty value; the
        # list is passed as one quoted argument (shaderc expects "A;B").
        string(REPLACE "," "$<SEMICOLON>" defines "FX_SHADER,${defines}")
        set(common --type ${type} --varyingdef "${arg_VARYING}" ${include_args})
        set(deps ${STORM_FX_SHADERC_DEPENDS} "${source}" "${arg_VARYING}" "${STORM_SHADERC_LAUNCHER_SCRIPT}")
        set(output "${gen_dir}/${name}.bin")
        add_custom_command(OUTPUT "${output}"
            COMMAND ${STORM_SHADERC_LAUNCHER} "${STORM_FX_SHADERC_COMMAND}" -f "${source}" -o "${output}"
                --platform android -p ${gles} -O 3 ${common} --define "${defines}"
            DEPENDS ${deps} DEPFILE "${output}.d" VERBATIM)
        list(APPEND outputs "${output}")
        set(output_spirv "${gen_dir}/${name}.spv.bin")
        add_custom_command(OUTPUT "${output_spirv}"
            COMMAND ${STORM_SHADERC_LAUNCHER} "${STORM_FX_SHADERC_COMMAND}" -f "${source}" -o "${output_spirv}"
                --platform android -p spirv -O 3 ${common} --define "${defines}"
            DEPENDS ${deps} DEPFILE "${output_spirv}.d" VERBATIM)
        list(APPEND outputs "${output_spirv}")
        add_custom_command(OUTPUT "${check_dir}/metal/${name}.bin"
            COMMAND ${STORM_SHADERC_LAUNCHER} "${STORM_FX_SHADERC_COMMAND}" -f "${source}" -o "${check_dir}/metal/${name}.bin"
                --platform ios -p metal ${common} --define "${defines}"
            DEPENDS ${deps} DEPFILE "${check_dir}/metal/${name}.bin.d" VERBATIM)
        list(APPEND check_outputs "${check_dir}/metal/${name}.bin")
        list(APPEND names "${name}")
        string(APPEND table "FX_SHADER(${name})\n")
    endforeach()
    file(GENERATE OUTPUT "${gen_dir}/table.inc" CONTENT "${table}")
    set(blobs ${outputs})
    # Every blob is highp (renderer_bgfx/cmake/shader_precision_check.py) when the renderer provides the check.
    if(STORM_SHADER_PRECISION_CHECK)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        set(precision_stamp "${gen_dir}/precision-check.stamp")
        add_custom_command(OUTPUT "${precision_stamp}"
            COMMAND Python3::Interpreter "${STORM_SHADER_PRECISION_CHECK}" "${precision_stamp}" ${outputs}
            DEPENDS ${outputs} ${STORM_SHADER_PRECISION_DEPENDS} VERBATIM)
        list(APPEND outputs "${precision_stamp}")
    endif()
    add_custom_target(${arg_TARGET}_build DEPENDS ${outputs})
    add_custom_target(${arg_TARGET}_all_profiles DEPENDS ${check_outputs})
    storm_shader_blob_library(${arg_TARGET} ${arg_NAMESPACE} "${gen_dir}" "${names}" "${blobs}")
    add_dependencies(${arg_TARGET} ${arg_TARGET}_build)
endfunction()

# Every shader variant of the fx package. Add a variant only together with the
# code path that selects it.
set(fx_sc "${CMAKE_CURRENT_LIST_DIR}")
set(fx_shaders)
storm_fx_add_shader(fx_shaders vs_fx_screen "${fx_sc}/vs_fx_screen.sc")
storm_fx_add_shader(fx_shaders fs_fx_copy "${fx_sc}/fs_fx_copy.sc")
storm_fx_add_shader(fx_shaders fs_fx_wobble "${fx_sc}/fs_fx_wobble.sc")
storm_fx_add_shader(fx_shaders fs_fx_bloom_prefilter "${fx_sc}/fs_fx_bloom_prefilter.sc")
storm_fx_add_shader(fx_shaders fs_fx_bloom_prefilter_g "${fx_sc}/fs_fx_bloom_prefilter.sc" DEFINES FX_GAME_BLOOM)
storm_fx_add_shader(fx_shaders fs_fx_bloom_down "${fx_sc}/fs_fx_bloom_down.sc")
storm_fx_add_shader(fx_shaders fs_fx_bloom_up "${fx_sc}/fs_fx_bloom_up.sc")
storm_fx_add_shader(fx_shaders fs_fx_shaft_mask "${fx_sc}/fs_fx_shaft_mask.sc")
storm_fx_add_shader(fx_shaders fs_fx_shaft_columns "${fx_sc}/fs_fx_shaft_columns.sc")
storm_fx_add_shader(fx_shaders fs_fx_shaft_share "${fx_sc}/fs_fx_shaft_share.sc")
storm_fx_add_shader(fx_shaders fs_fx_shaft_blur "${fx_sc}/fs_fx_shaft_blur.sc")
# Composite variants: every combination of bloom (b) and tone curve (t).
foreach(variant "" b t bt)
    set(defines)
    if(variant MATCHES "b")
        list(APPEND defines FX_BLOOM)
    endif()
    if(variant MATCHES "t")
        list(APPEND defines FX_TONEMAP)
    endif()
    if(variant)
        storm_fx_add_shader(fx_shaders fs_fx_composite_${variant} "${fx_sc}/fs_fx_composite.sc" DEFINES ${defines})
    else()
        storm_fx_add_shader(fx_shaders fs_fx_composite "${fx_sc}/fs_fx_composite.sc")
    endif()
endforeach()
# ... and with an ACES camera's table (a), with bloom (ab).
storm_fx_add_shader(fx_shaders fs_fx_composite_a "${fx_sc}/fs_fx_composite.sc" DEFINES FX_ACES)
storm_fx_add_shader(fx_shaders fs_fx_composite_ab "${fx_sc}/fs_fx_composite.sc" DEFINES FX_ACES FX_BLOOM)
# SMAA 1x (include/fx_smaa.sh): a vertex shader per pass for the reference's offsets.
storm_fx_add_shader(fx_shaders vs_fx_smaa_edges "${fx_sc}/vs_fx_smaa.sc" DEFINES FX_SMAA_EDGES)
storm_fx_add_shader(fx_shaders vs_fx_smaa_weights "${fx_sc}/vs_fx_smaa.sc" DEFINES FX_SMAA_WEIGHTS)
storm_fx_add_shader(fx_shaders vs_fx_smaa_blend "${fx_sc}/vs_fx_smaa_blend.sc")
foreach(pass edges weights blend)
    storm_fx_add_shader(fx_shaders fs_fx_smaa_${pass} "${fx_sc}/fs_fx_smaa_${pass}.sc")
endforeach()
# FSR 1 (include/fx_fsr.sh): EASU upscale, RCAS sharpening.
storm_fx_add_shader(fx_shaders fs_fx_easu "${fx_sc}/fs_fx_easu.sc")
storm_fx_add_shader(fx_shaders fs_fx_rcas "${fx_sc}/fs_fx_rcas.sc")
# ... the pass that writes the display-size picture last also writes the scene's depth there (render scale).
storm_fx_add_shader(fx_shaders fs_fx_easu_depth "${fx_sc}/fs_fx_easu.sc" DEFINES FX_DEPTH)
storm_fx_add_shader(fx_shaders fs_fx_rcas_depth "${fx_sc}/fs_fx_rcas.sc" DEFINES FX_DEPTH)
storm_fx_add_shader(fx_shaders fs_fx_copy_depth "${fx_sc}/fs_fx_copy.sc" DEFINES FX_DEPTH)


storm_fx_add_shader(fx_shaders fs_fx_sea_depth "${fx_sc}/fs_fx_sea_depth.sc")
# Arm ASR's passes (include/fx_asr.sh, temporal_upscale.hpp): images and compute, OpenGL ES 3.2.
foreach(pass reconstruct depth_clip accumulate)
    storm_fx_add_shader(fx_shaders fs_fx_asr_${pass} "${fx_sc}/fs_fx_asr_${pass}.sc" GLES 320_es)
endforeach()
foreach(pass lock luminance)
    storm_fx_add_shader(fx_shaders cs_fx_asr_${pass} "${fx_sc}/cs_fx_asr_${pass}.sc" GLES 320_es)
endforeach()
# The scene's motion vectors as the camera moved (velocity.hpp).
storm_fx_add_shader(fx_shaders fs_fx_velocity "${fx_sc}/fs_fx_velocity.sc")
storm_fx_add_shader(fx_shaders vs_fx_halo "${fx_sc}/vs_fx_halo.sc")
storm_fx_add_shader(fx_shaders fs_fx_halo "${fx_sc}/fs_fx_halo.sc")
storm_fx_add_shader(fx_shaders vs_fx_surface_halo "${fx_sc}/vs_fx_surface_halo.sc")
foreach(pass "" _blur _glow)
    storm_fx_add_shader(fx_shaders fs_fx_surface_halo${pass} "${fx_sc}/fs_fx_surface_halo${pass}.sc")
endforeach()
storm_fx_add_shader(fx_shaders vs_fx_wake "${fx_sc}/vs_fx_wake.sc")
storm_fx_add_shader(fx_shaders fs_fx_wake "${fx_sc}/fs_fx_wake.sc")

storm_fx_add_shader(fx_shaders vs_fx_sprite "${fx_sc}/vs_fx_sprite.sc")
storm_fx_add_shader(fx_shaders fs_fx_sprite "${fx_sc}/fs_fx_sprite.sc")
storm_fx_add_shader(fx_shaders vs_fx_shadow_caster "${fx_sc}/vs_fx_shadow_caster.sc")
storm_fx_add_shader(fx_shaders fs_fx_shadow_caster "${fx_sc}/fs_fx_shadow_caster.sc")
storm_fx_add_shader(fx_shaders fs_fx_sun_relight "${fx_sc}/fs_fx_sun_relight.sc")
storm_fx_add_shader(fx_shaders vs_fx_sky "${fx_sc}/vs_fx_sky.sc")
storm_fx_add_shader(fx_shaders fs_fx_sky "${fx_sc}/fs_fx_sky.sc")

storm_fx_build_shaders(TARGET storm_fx_shaders NAMESPACE storm_fx_shaders VARYING "${fx_sc}/varying.def.sc"
    INCLUDES "${fx_sc}/include" "${storm_smaa_SOURCE_DIR}" "${storm_fidelityfx_fsr_SOURCE_DIR}/ffx-fsr"
    "${storm_arm_asr_SOURCE_DIR}/include/gpu" SHADERS ${fx_shaders})

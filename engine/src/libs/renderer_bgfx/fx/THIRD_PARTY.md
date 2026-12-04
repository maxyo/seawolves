# Third-party code in the fx package

Only permissively licensed code is used; full texts are in `third_party/licenses/`.
List both on the application's licences screen.

| What | Where | Origin | Licence |
| --- | --- | --- | --- |
| AgX tone curve on grey (log2 range of Blender's AgX by Troy Sobotka, sigmoid polynomial of Benjamin Wrensch's "Minimal AgX") | `shaders/include/fx_tonemap.sh`, mirrored in `src/color_lut.cpp` | three.js `tonemapping_pars_fragment.glsl.js` (r160) | MIT, Copyright (c) 2010-2023 three.js authors — `threejs-MIT.txt` |
| ACES 1 colour-space matrices and the RRT's glow and red modifier; Stephen Hill's fit of the RRT and SDR ODT tone scale | `src/color_lut.cpp` (`AcesCameraTransform`) | Academy of Motion Picture Arts and Sciences, ampas/aces-dev v1.3; TheRealMJP/BakingLab `ACES.hlsl` | ACES licence, Copyright © 2015 A.M.P.A.S. — `ACES-AMPAS.txt`; MIT, Copyright (c) 2016 MJP — `BakingLab-MIT.txt` |
| Bounding volume hierarchy (sweep-SAH build, reinsertion pass, traversal) under the rays of the place's bakes | `src/sun_fit.cpp` `Occluders` (the headers fetched at the pin in `CMakeLists.txt`) | madmann91/bvh `src/bvh/v2` | MIT, Copyright 2022 Arsène Pérard-Gayot — `bvh-MIT.txt` |
| FSR 1: EASU upscale and RCAS sharpening (pixel-shader form; constants set up on the CPU with the same header) | `shaders/fs_fx_easu.sc`, `fs_fx_rcas.sc`, `include/fx_fsr.sh`, `src/post_chain.cpp` (`ffx_a.h`, `ffx_fsr1.h` fetched at the pin in `CMakeLists.txt`) | AMD FidelityFX Super Resolution 1, GPUOpen-Effects/FidelityFX-FSR | MIT, Copyright (c) 2021 Advanced Micro Devices, Inc.; `ffx_a.h` also Copyright (c) 2014 Michal Drobot — `FidelityFX-FSR-MIT.txt` |
| Arm ASR (Accuracy Super Resolution 25.06, from AMD FidelityFX Super Resolution 2): the temporal upscaler's passes, its tables (Lanczos 2, the largest upscale bias) and the constant setup | `shaders/fs_fx_asr_*.sc`, `cs_fx_asr_*.sc`, `include/fx_asr.sh`, `src/temporal_upscale.cpp`, `src/temporal.cpp` (its shader headers and `ffxm_fsr2_maximum_bias.h` fetched at the pin in `CMakeLists.txt`) | arm/accuracy-super-resolution-generic-library | MIT, Copyright (c) 2023 Advanced Micro Devices, Inc., Copyright (c) 2024-2025 Arm Limited — `Arm-ASR-MIT.txt` |
| SMAA 1x: edge detection, blending weights, neighbourhood blending, and the precomputed area and search tables | `shaders/fs_fx_smaa_*.sc`, `vs_fx_smaa.sc`, `include/fx_smaa.sh`, `src/post_chain.cpp` (`SMAA.hlsl`, `Textures/AreaTex.h`, `SearchTex.h` fetched at the pin in `CMakeLists.txt`) | Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro, Diego Gutierrez, iryoku/smaa | MIT, Copyright (C) 2013 the authors — `SMAA-MIT.txt` |
| Optimised percentage-closer filter (3x3 in four and 5x5 in nine hardware-filtered compare taps, after The Witness) of the lamp shadows | `../shaders/include/ff_lamps.sh` (`FF_LAMP_PCF3`, `FF_LAMP_PCF5`, rewritten for the lamp atlases) | Matt Pettineo, TheRealMJP/Shadows (`SampleShadowMapOptimizedPCF`) | MIT, Copyright (c) 2016 MJP — `MJP-Shadows-MIT.txt` |

Everything else is original work under the engine's licence, including:

- Bloom: the dual-filter (Kawase) down/up kernels are a published technique (Marius Bjørge, ARM, SIGGRAPH 2015);
  own code.
- Normal mapping without mesh tangents: the screen-space cotangent frame is a published technique
  (Christian Schüler, 2013); own code.
- The drawn sky and the sky state: the atmosphere, discs, stars, haze and height fog of Caribbean Legend's sky
  (its shell depths, coefficients, phase and sunset terms), re-expressed; own code.
- All textures (grading look-up tables, the clouds' noise) are generated
  procedurally at run time. The only bundled tables are SMAA's area and search textures (above), compiled in
  from the fetched headers.

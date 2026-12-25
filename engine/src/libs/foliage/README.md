# Foliage

Caribbean Legend 2.0 places trees on its islands and outdoor locations with files of its own. This library reads them
and decides which trees a density draws; it has no engine dependencies but GLM, nlohmann/json and zlib
(`util/include/zip_archive.hpp` reads the asset archives).

## Files

- `Resource/INI/foliage.json`: flat settings, land keys and `island_` twins (`Settings` keeps those this engine draws
  with; the other keys are not read).
- `<folder>.foliage`, one per location or island model folder, named after the folder: JSON `version` 1,
  `coordinates` `ENGINE_Y_UP` and `instances[]` of `id`, `resource` (`foliage/<name>.bmfoliage`) and a column-major
  4×4 `transform` in the world frame (any affine one: many of the ground's plants are tilted, stretched or mirrored).
- `<folder>.background.foliage`: the far trees around a location, hundreds of metres to kilometres away, drawn as
  impostors only, by the island's keys of the settings.
- `<model>.variant.foliage`: trees that join the folder's when the location loads that model.
- `Models/Foliage/<name>.bmfoliage`, a zip: `manifest.json` (materials, the meshes of each level, the textures, the
  attribute channel names), `meshes/N.bin` (`BFLM0001`: vertex count, index count, stride 40; position, normal, uv,
  occlusion, RGBA8; u32 triangle indices) and `attributes/N.bin` (`BFLA0001`: vertex count, 36 floats per vertex, two
  per channel), and the DDS textures. Levels may be skipped: a missing one is drawn as the nearest finer one. The last
  level may be the billboard: an atlas of views drawn with billboard materials, which no other level uses; an asset
  without it (climbing plants, potted plants) has meshes only, down to a single level.

Each reader checks its whole input and refuses it with the first problem named. An asset's meshes are read level by
level when asked for (`ReadLevel`): the islands draw only the billboard level on most presets.

## Selection

A tree's rank is the top 32 bits of its id's FNV-1a. A share `s` of the trees draws those ranked below `s · 2³²`: the
same trees every time, and a larger share only adds trees. The trees are kept on a square grid in xz with each cell's in
rank order, so the trees a share draws in a cell are a prefix of it.

## Impostors

An asset without billboards, or whose billboards are not the eight views (some small palms carry flattened outlines
instead), is drawn as meshes until it takes a hundredth of the screen's height.

`impostor.hpp`: the billboard level's eight vertical planes (one per 45° of azimuth) become the views an impostor
draws: per view the quad's width and height range and the atlas coordinates at its edges (the file's v points up; the
engine's down). The asset's right-handed frame is mirrored into the engine's left-handed one by negating z.

## Levels

`lods.hpp`: a tree near the camera is drawn as the mesh of one level, the level changing where the tree takes the
asset's `LodScreenHeights` of the screen's height (the screen share of a tree of height h at distance d is
h · projection scale / 2d), times a level scale; farther, as its impostor. Each level is drawn within a band of
distances and cross-fades into the next over a tenth of the edge's distance by screen-space dither: a pixel is drawn
by exactly one of the two levels. The meshes are mirrored into the engine's left-handed frame (z negated, winding
reversed, v down). Normal maps of the assets (and the atlas's, whose RGB is the normal in the frame of its view: x
along u, y up, z towards the viewer) have y against the engine's v.

## Drawing

`src/libs/foliage_draw` (`PlaceDrawer`): the island (`MSG_ISLAND_LOAD_GEO`, drawn once, in its nearest depth slice
— the trees' reach is far inside it, and a far plane nearer than the reach is logged —, sunk with it, not in the sea's
reflection) and the location (`MSG_LOCATION_MODELSPATH`) load their folder's trees. Each
asset's billboard textures go through the renderer's texture service (`TextureCreateFromFile`, named by their entry;
BC3 is transcoded where the GPU lacks it); the trees within the preset's mesh distance are drawn as mesh levels (read and
put into buffers when the place loads, their textures made when a level is first drawn; one instanced draw per level
and material, the trees whose sphere is outside the view left out), the rest as impostors, an instanced draw per asset
(renderer_bgfx README, "Instances"). Textures come without
the mip levels finer than the screen (`UnseenLevels`; in Jungle2 of the 2.0.3 files 438 MB become 310: a mesh is seen from a metre at the nearest, an impostor on land
from where the lowest preset's meshes end). Their material takes `foliage.json`'s land or island look (`Settings::Look`, as
Caribbean Legend's foliage shaders: the albedo's brightness, saturation and contrast, the SubsurfaceAo map's alpha to
the power `ao_strength` as the ambient's occlusion, the NormalGloss alpha's roughness and slope, the sun through the
leaves by the SubsurfaceAo colour; render::EffectsFoliageLook). A file with `shade_ao_strength` was tuned by later
rules, which the look then follows: `ao_strength` is the leaves' occlusion in the sun and `shade_ao_strength` the one in
the shade, each a share of the map's up to 1 and a deepening of its dark places above; with `color_mode` 1
`crown_strength` of the leaves' colour is `crown_color` at their own luminance; the leaves' normals turn to the viewer
and their faint reflections fade; bark (black in the SubsurfaceAo colour) takes none of the leaves' rules. A file
without the key keeps the earlier rules, also where it has a crown colour. The files' `sky_*` keys (the crowns darkening
the sky's light under them), `interaction*` (plants bent by characters) and `*impostor_mip_bias` are not read. The meshes
move in the wind (`render::EffectsSway::Foliage`, renderer_bgfx
README "Wind") with `foliage.json`'s land or island gains; the impostors stand still. On land on «Высокая» every tree
casts the sun's shadow as a still caster of its static layer (`render::SetEffectsFoliageCasters`) when `foliage.json`'s
`shadows` is on: its coarsest mesh level, the cards cut by their alpha (Jungle6: 1.18M triangles, 53 MB of tiles); the
sun map then has a far layer to `shadow_distance` from the shadowed region's centre (renderer_bgfx README, "Sun
shadows"). The trees drawn are those of the cells within the preset's distance (capped by
`foliage.json`), at the share: on islands `island_density` × the player's density × the preset's share, on land all.
They are picked again when the camera crosses a quarter of a cell or the distance or share changes. The per-preset
numbers are one table at the top of `place_drawer.cpp`.

## Checks

`python3 tools/ci/run_host_tests.py --only foliage`: the readers over small invented files, the selection and the
impostor's views;
`foliage.corpus` reads every foliage file of an installed game (`$STORM_GAME_DIR`; not run without one).

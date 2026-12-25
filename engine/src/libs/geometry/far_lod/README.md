# Far LODs

Islands, ships and outdoor locations are drawn with fewer triangles where they are far: every object of the model is
split into spatial clusters with a chain of simplified index-only levels, and each frame each cluster is drawn at the
coarsest level whose error stays under the preset's pixels (`fx::Settings::far_lod_pixels`; graphics option
`fx_far_lod` in tenths of a pixel, 0 = off). The levels are made from the player's own `.gm` files on first load by
[meshoptimizer](https://github.com/zeux/meshoptimizer) (MIT, `third_party/licenses/meshoptimizer-MIT.txt`) and kept in
the cache; nothing of the game is shipped. `far_lod.hpp` has no engine dependencies but GLM (`storm_glm.h`); the engine side is
`src/libs/geometry/src/geom_far_lod.*`.

Bump `kVersion` whenever `Build` or `Encode` changes their result: every cache entry is made again.

## Open edges of islands

An island's land ends at the waterline and some of its pieces leave narrow slits between them; through both the sky
shows behind the island as light lines. `open_edges.hpp` closes them when an island's model loads (GEOM, before the
device buffers, so the reflections and the far LODs take the closed geometry): open edges near the sea get a skirt
down under the waves' trough, open edges facing each other across a slit are joined when their pieces of the model are land by their size (not palm
leaves or boards of houses). The new vertices copy their
corner's normal and baked colour and continue its triangle's texture coordinates. One log line per model gives the
counts and the time.

## Composed models

A town on an island is hundreds of small models that stand still. `VGEOMETRY::ComposeModel`
(`src/libs/geometry/src/composed_model.hpp`) puts them together into one model when it loads: the objects that draw
alike become one object, so the town is a few hundred draws at most, and the model gets far LODs as an island does. The
composed file exists in memory only, under the folder `composed`; its levels are cached like any other model's. Its
textures come without the mip levels finer than the screen at the nearest it is seen (`ComposedModel::uv_density`,
`VRenderer::TextureCreateFar`).

## Checks

- `python3 tools/ci/run_host_tests.py --only far_lod`: host checks of the simplifier and the GEOM runtime on
  synthetic geometry (`ctest --test-dir build/host-ci -R '^far_lod'` once that build exists).
- `python3 tools/game_checks/far_lod/run.py <game directory>`: every model of the game that gets far LODs (game-data
  check, before a release; ~10 min), with the invariants of `tests/far_lod/verify.hpp`.

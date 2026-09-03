# 06 — Tile select and LOD

## Goal

Select visible tiles with horizon/frustum/SSE so LOD refines with zoom and the globe stays covered via ancestor/descendant fallbacks.

## Why

Without selection discipline you either over-fetch or show holes. Fallback draw ids are what make streaming feel solid.

## You will build

- Quadtree selection: horizon, OBB frustum, imagery SSE
- LoD multiplier UI
- Unmeshed OBBs (sea-level; height pad ready for elevation)
- Draw list with ancestor/descendant fallback
- Placeholders or coarse textures OK (decode polish = lesson 07)

## Concepts

*Stub.*

- Screen-space error (SSE) vs texel size
- Why OBB horizontal extent must not grow with height pad
- Parent vs children in the GPU draw set

Depth: [tile_selector.md](../../src/doc/tile_selector.md), [tile_obb.md](../../src/doc/tile_obb.md), [globe_renderer.md](../../src/doc/globe_renderer.md).

## Steps

*Stub.*

1. Build tile OBBs; test closest-point / extent cases.
2. Implement horizon + frustum cull.
3. Add SSE refinement + LoD multiplier.
4. Build draw-id fallback (ancestor/descendant) tests first if possible.
5. Manual pan/zoom/tilt checklist.

## Check yourself

**Native:** `--gtest_filter=Globe.*` + exe checklist below.

**WASM:** same checklist in the browser.

- [ ] Zoom in -> finer tiles; zoom out -> coarser
- [ ] Pan/orbit does not leave permanent holes
- [ ] Tilted close-up still shows multiple tiles
- [ ] LoD multiplier changes refinement

## Common mistakes

*Stub.*

- Empty selection when looking at Earth
- Jumping straight to max z on close zoom
- Drawing both parent and all children (overdraw / z-fight)

## Stretch

Debug overlay: selected tile ids and z histogram.

## Agent shortcut

[agents/reproduce/06-tile-select-lod.md](../../agents/reproduce/06-tile-select-lod.md)

## Next

[07-decode-mesh-gpu.md](07-decode-mesh-gpu.md)

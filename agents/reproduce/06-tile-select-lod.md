# 06 — Tile select and LOD

**Outcome:** Visible set follows camera on native and WASM; LOD + ancestor/descendant fallbacks; selection never empty when looking at Earth.

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 06 only.

Read first:
- agents/reproduce/06-tile-select-lod.md
- agents/reproduce/_dual-target.md
- src/doc/tile_selector.md, tile_obb.md, globe_renderer.md
- README imagery/LOD bullets

Goal:
- Quadtree selection: horizon, frustum via tile OBB, imagery SSE
- LoD multiplier (ImGui)
- Unmeshed OBBs; optional height pad for elevation later
- GPU draw list ancestor/descendant fallback
- Same selection behavior in native and browser builds

Out of scope: LERC elevation, atmosphere, histogram.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                                    | Out          |
| ------------------------------------- | ------------ |
| `select_tiles`, OBB, draw-id fallback | LERC, clouds |
| LoD multiplier UI                     | Camera path  |

## Preferred reading

- [tile_selector.md](../../src/doc/tile_selector.md), [tile_obb.md](../../src/doc/tile_obb.md)
- [_dual-target.md](_dual-target.md)
- Tests: `Globe.TileObb*`, `HorizonCull*`, `SelectTiles*`, `GpuDrawIds*`, `LodMultiplier*`

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim_tests.exe --gtest_filter=Globe.*
.\build\Release\flightsim.exe
```

- [ ] Zoom refines; pan has no permanent holes; tilted close-up still multi-tile; LoD multiplier works

## Verify (WASM)

```powershell
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] Same LOD / coverage checklist in the browser

## Freeze

- Selection + fallback rules: do not drop ancestor coverage later

## Handoff

Phase 07: decode/mesh/upload budget on both targets.

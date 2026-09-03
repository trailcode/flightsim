# 08 — Elevation

**Outcome:** Terrain3D LERC heights on meshes (Apply elevation / Elevation LoD) on native and WASM.

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 08 only.

Read first:
- agents/reproduce/08-elevation.md
- agents/reproduce/_dual-target.md
- README.md Imagery and elevation
- src/doc/lerc_decoder.md, mesh_terrain.md, tile_cache.md, tile_obb.md

Goal:
- Fetch Esri Terrain3D LERC (max z 16); decode via LERC (FetchContent on both targets)
- Apply elevation default on; off = sphere and no elev fetch
- Elevation LoD multiplier (default 0.5)
- Ancestor elev + UV remap; OBB height pad while unmeshed
- Unit tests (native); same elev behavior in WASM browser run

Out of scope: atmosphere, clouds.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                            | Out         |
| ----------------------------- | ----------- |
| LERC path, Apply elev, Elev LoD | Skybox, hist |

## Preferred reading

- [lerc_decoder.md](../../src/doc/lerc_decoder.md), [mesh_terrain.md](../../src/doc/mesh_terrain.md)
- [_dual-target.md](_dual-target.md)
- Tests: `Tiles.Elevation*`, `Tiles.MeshTerrain*`, `Globe.TileObbFitsMeshHeight`, `Globe.TileObbUnmeshedPad*`

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim_tests.exe --gtest_filter=Tiles.Elevation*:Tiles.MeshTerrain*:Globe.TileObb*
.\build\Release\flightsim.exe
```

- [ ] Elev on shows terrain; off is sphere; Elev LoD changes density; pick follows mesh

## Verify (WASM)

```powershell
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] Same Apply elevation / LoD checklist in browser

## Freeze

- Elev max z 16; imagery may be finer with ancestor elev fallback

## Handoff

Phase 09: sun / skybox / atmosphere on both targets.

# 04 — Static globe / first imagery

**Outcome:** Native and WASM show real map imagery on the sphere (at least z0 or a fixed tile set).

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 04 only.

Read first:
- agents/reproduce/04-static-globe.md
- agents/reproduce/_dual-target.md
- src/doc/globe_renderer.md (high level), decoder_imagery.md
- data/basemaps.json for Esri World Imagery URL pattern
- README preload / data staging notes

Goal:
- Render a textured Earth using Web Mercator imagery (JPEG/PNG)
- Minimum: z0 world tile or a small fixed set
- May use one-shot HTTP or fixture; full cache pipeline is phase 05
- UVs align with Mercator lon/lat; works in native and WASM (preload or fetch as appropriate)

Out of scope: quadtree LOD, full disk cache, elevation, atmosphere.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                                 | Out                |
| ---------------------------------- | ------------------ |
| Textured sphere / few static tiles | Selector SSE / OBB |
| Basic decode + GPU texture         | SQLite / Cache Storage full stack |

## Preferred reading

- [basemap_config.md](../../src/doc/basemap_config.md)
- [decoder_imagery.md](../../src/doc/decoder_imagery.md)
- [mesh_terrain.md](../../src/doc/mesh_terrain.md)
- [_dual-target.md](_dual-target.md)

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim.exe
```

- [ ] Recognizable Earth imagery; texture glued while orbiting; resize OK

## Verify (WASM)

```powershell
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] Same textured globe in browser (data preloaded or fetched)

## Freeze

- Imagery UV/mesh lon-lat mapping convention

## Handoff

Phase 05: HTTP + RAM/disk on **both** backends (WinHTTP/SQLite and Workers/Cache Storage).

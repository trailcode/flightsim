# 05 — Fetch and cache

**Outcome:** Tile bodies via concurrent HTTP + RAM cache + persistent store on **native (WinHTTP/SQLite)** and **WASM (Workers/fetch + Cache Storage)**; basemap catalog from JSON.

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 05 only.

Read first:
- agents/reproduce/05-fetch-cache.md
- agents/reproduce/_dual-target.md
- agents/conventions/tile-download.md
- src/doc/http_client.md, tile_store.md, tile_cache.md, basemap_config.md, config_download.md

Goal:
- Load basemaps.json (fallback catalog if missing); preload on WASM as needed
- Expand URL templates {z}/{y}/{x}
- Concurrent downloads:
  - Native: thread pool + WinHTTP
  - WASM: Web Workers + fetch (NOT pthreads)
- Completions on poll/render thread on both
- RAM tile cache with pin/evict suitable for streaming
- Persistent store: native SQLite (APPDATA); WASM Cache Storage
- Detect Esri no-data JPEG as failed (tests/data/esri_no_data.jpg if present)
- ImGui basemap combo / cache stats optional but preferred

Wire the globe to this stack (LOD still coarse/fixed OK).

Out of scope: full SSE quadtree, elevation LERC.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                                              | Out               |
| ----------------------------------------------- | ----------------- |
| HTTP client (both backends), store, cache, JSON | Tile_selector LOD |
| No-data imagery detection                       | Atmosphere        |

## Preferred reading

- [tile-download.md](../conventions/tile-download.md)
- [_dual-target.md](_dual-target.md)
- [http_client.md](../../src/doc/http_client.md), [tile_store.md](../../src/doc/tile_store.md), [tile_cache.md](../../src/doc/tile_cache.md)
- Tests: `Tiles.ExpandTileUrl`, `NoDataImagery*`, `LoadBasemapConfig*`, `Store*`, `CachePin*`, `DownloadConcurrencyConfig`

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim_tests.exe --gtest_filter=Tiles.ExpandTileUrl:Tiles.NoData*:Tiles.LoadBasemap*:Tiles.Store*:Tiles.CachePin*:Tiles.DownloadConcurrency*
.\build\Release\flightsim.exe
```

- [ ] Imagery from network; second launch hits disk cache when enabled
- [ ] Basemap switch (if UI) drops wrong provider tiles

## Verify (WASM)

```powershell
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] Tiles stream via Workers (prefer non-OSM if OSM 403s)
- [ ] Reload / revisit uses Cache Storage when disk cache on

## Freeze

- Completions only on poll/render thread
- WASM tile path = Workers + fetch (never pthreads)
- Disk cache off => skip persistent read/write without deleting store

## Handoff

Phase 06: selection/LOD on both targets.

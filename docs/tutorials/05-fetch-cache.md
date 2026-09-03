# 05 — Fetch and cache

## Goal

Load tile bodies through concurrent HTTP with RAM cache and persistent store on **native and WASM**; parse the basemap catalog.

## Why

Streaming needs a reliable body pipeline before LOD selection gets clever: URL expand, download pool, RAM, disk/Cache Storage, and Esri no-data detection — on both targets in this lesson.

## You will build

- `basemaps.json` load (+ fallback catalog; preload on WASM)
- URL template expansion `{z}/{y}/{x}`
- Native WinHTTP + thread pool **and** WASM Workers + `fetch` (not pthreads)
- Completions on poll/render thread on both
- RAM cache (pin/evict suitable for streaming)
- Persistent store: SQLite (native APPDATA) **and** Cache Storage (WASM)
- Esri no-data JPEG detection (see `tests/data/esri_no_data.jpg` if present)
- Optional ImGui basemap combo / cache stats

## Concepts

*Stub.*

- RAM miss -> disk miss -> HTTP
- Why completions must land on the render thread
- Cancel in-flight work when tiles leave the working set (preview)
- Provider attribution / usage policy

Depth: [tile-download.md](../../agents/conventions/tile-download.md), [http_client.md](../../src/doc/http_client.md), [tile_store.md](../../src/doc/tile_store.md), [tile_cache.md](../../src/doc/tile_cache.md).

## Steps

*Stub.*

1. Parse basemap catalog; unit-test URL expand.
2. Implement HTTP client + poll on the main loop.
3. Add RAM cache; wire the static globe to request through it.
4. Add disk store; verify second launch hits disk.
5. Detect Esri placeholder JPEG as failure/missing.

## Check yourself

**Native:** gtest filter `Tiles.ExpandTileUrl:Tiles.NoData*:Tiles.LoadBasemap*:Tiles.Store*:Tiles.CachePin*:Tiles.DownloadConcurrency*`; run exe.

- [ ] Imagery from network; second launch hits disk when enabled
- [ ] Basemap switch (if UI) does not keep wrong provider tiles

**WASM:** rebuild + localhost; prefer non-OSM if OSM 403s.

- [ ] Tiles stream via Workers; Cache Storage helps on revisit

## Common mistakes

*Stub.*

- Doing GPU uploads inside download callbacks on worker threads
- Treating HTTP 200 Esri “no data” JPEG as valid imagery
- Disk cache “off” deleting the store file (README: keep files, skip read/write)

## Stretch

ImGui hit/miss counters for RAM and disk.

## Agent shortcut

[agents/reproduce/05-fetch-cache.md](../../agents/reproduce/05-fetch-cache.md)

## Next

[06-tile-select-lod.md](06-tile-select-lod.md)

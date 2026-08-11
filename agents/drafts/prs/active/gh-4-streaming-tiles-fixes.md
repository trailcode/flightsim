---
github_pr: 4
status: active
paired_draft: ../../issues/active/gh-3-streaming-tiles-fixes.md
---

## Summary

Closes #3.

Adds the ArcGIS/OSM-style streaming-tile ECEF globe viewer and fixes a series of bugs found while testing the native (Windows) and Emscripten (WASM/WebGPU) builds side by side:

- **Culling / LOD**: relaxed close-up frustum culling so the camera near/under a tile's OBB no longer over-culls (previously nothing rendered past ~z14); tile selection now falls back to a single tile at the look-at point instead of ever returning empty; raised `max_z` and `max_tiles`.
- **Camera**: dynamic per-frame near/far planes computed from the visible tile OBBs (replacing a fixed heuristic that clipped close-up terrain); new `c_min_camera_altitude_m = 3.0` constant so you can zoom in to 3 m.
- **Color correctness**: tile textures now pick `RGBA8UnormSrgb` vs `RGBA8Unorm` based on the *actual negotiated* swapchain format at runtime (native is typically sRGB; browser WebGPU canvases typically aren't), fixing washed-out colors on native and banding/darkening on WASM that a naive always-sRGB fix introduced.
- **Basemap catalog**: basemaps are now defined in `data/basemaps.json` (id, name, URL template, attribution, per-provider `max_z`) instead of a hardcoded enum; the ImGui combo lists them dynamically. Added Esri World Street/Topo, OpenTopoMap, CARTO Positron/Dark Matter, and Sentinel-2 Cloudless (EOX) alongside the existing Esri World Imagery and OSM. Native loads the file from disk (staged next to the exe); WASM gets it via `--preload-file`; falls back to a built-in 2-entry catalog if missing/invalid.
- **Tile cache**: switched eviction from an LRU list to frame-stamp-based (oldest `last_used` first, never evicts `Loading`), added `cancel_unneeded_downloads()` so in-flight downloads for tiles that fell out of the desired working set get cancelled, and raised cache capacity.
- **Emscripten build fixes**:
  - Release link no longer hangs on `wasm-opt`'s ASYNCIFY pass indefinitely (tuned `-sASSERTIONS`; documented the ASYNCIFY vs JSPI tradeoff — JSPI isn't broadly available yet).
  - Fixed a CMake footgun where two identical `"--preload-file" "path"` list entries in `target_link_options` silently collapsed to one flag (breaking the link with `em++: error: ... was expected to be an input file`); switched to the `--preload-file=path` single-token form.
  - WASM tile-fetch Web Workers (spawned from a `blob:` URL) now explicitly set `referrer` to the real page URL on `fetch()`, since a blob-worker's own `self.location` otherwise produces an invalid/missing `Referer` — one of OSM's documented tile-block triggers. (Browsers still don't allow a custom `User-Agent` from script, so this doesn't fully eliminate occasional 403s; see README note.)
- **UI**: ImGui panel now reports tile cache status (entries/ready/loading/failed/MB), GPU tile count, and computed near/far; basemap combo + dynamic attribution text; warns when OSM is selected under WASM.
- **Style**: `docs/code_style.md` control-flow-polarity rule made absolute ("more probable events first").

## Test plan

- [x] `flightsim_tests.exe` — 18/18 tests pass (native, RelWithDebInfo).
- [x] Native build: verified basemap switching, zoom to 3 m altitude, and correct (non-washed) colors across all 8 basemaps.
- [x] Emscripten Release build: verified link completes, app loads, colors are correct (no banding), and `data/basemaps.json` loads via `--preload-file`.
- [x] Manually fetched sample tiles from each new basemap provider to confirm URL templates are correct before adding them to the catalog.

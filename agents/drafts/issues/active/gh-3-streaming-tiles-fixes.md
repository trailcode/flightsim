---
github_issue: 3
status: active
paired_draft: ../../prs/active/gh-4-streaming-tiles-fixes.md
---

## Summary

Tracking issue for the streaming-tiles work on `Trailcode/strm_tiles`: an ECEF globe viewer that streams ArcGIS/OSM-style XYZ imagery with quadtree LOD, horizon/frustum culling, and a dynamic camera, plus a round of bug fixes found while testing both the native (Windows) and Emscripten (WASM/WebGPU) builds.

## Problems addressed

- **Over-culling at high zoom**: zooming in past ~z14 made the globe render nothing (frustum culling was too aggressive when the camera was near/under a tile's OBB), and empty tile selections had no fallback.
- **Fixed camera near/far planes**: clipped close-up terrain and couldn't zoom below ~192 m.
- **Max zoom capped at 18**: couldn't zoom in further even though the camera/near-far work supported it.
- **Color rendering (sRGB) bug**: imagery looked washed out on native (double gamma: sRGB-encoded JPEG/PNG bytes sampled as linear then re-encoded by an sRGB swapchain) and, once "fixed" naively, banded/darkened on WASM (browser canvases are typically *not* sRGB, so the fix needs to be conditional on the actual negotiated surface format).
- **Single hardcoded basemap**: only Esri World Imagery; no way to add more providers without code changes.
- **Emscripten Release link hang**: `-sASYNCIFY=1` + Release `wasm-opt` could stall the link step for minutes with no CPU usage; needed `-sASSERTIONS=0` tuning and a documented tradeoff vs `-sJSPI=1` (JSPI isn't broadly available yet).
- **Duplicate `--preload-file` flags collapsed by CMake**: adding a second `--preload-file` entry to `target_link_options` silently dropped one of the two flags, breaking the Emscripten link (`em++: error: ... was expected to be an input file`).
- **OSM tiles 403-blocked under WASM only**: browsers can't set a custom `User-Agent` (unlike the native WinHTTP path), and tile-fetch Web Workers spawned from a `blob:` URL sent an invalid/missing `Referer`, tripping OSM's anti-abuse block (https://wiki.openstreetmap.org/wiki/Blocked).
- **Tile cache eviction/downloads**: switched from a plain LRU list to frame-stamp-based eviction (oldest `last_used` first) and added cancellation of in-flight downloads that are no longer in the desired working set.

## Acceptance criteria

- [x] Zooming in to the minimum camera altitude (3 m) renders imagery without dropouts.
- [x] Native and WASM builds both render correct (non-washed, non-banded) colors for all basemaps.
- [x] Zoom is no longer capped below what the LOD/camera work supports (up to z22, provider-dependent via each basemap's `max_z`).
- [x] Basemaps are defined in a JSON catalog (`data/basemaps.json`) rather than hardcoded, and the ImGui combo lists them dynamically.
- [x] Emscripten Release build links successfully and reproducibly.
- [x] WASM OSM tile requests send a valid page `Referer` (best-effort given browser UA restrictions).

## Related

- PR: #4

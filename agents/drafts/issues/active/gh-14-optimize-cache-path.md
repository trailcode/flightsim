---
github_issue: 14
github_pr: 15
status: active
paired_draft: ../../prs/active/gh-15-optimize-cache-path.md
---

# Camera path, disk cache size, cache prefs, GPU upload budget

**Suggested labels:** `enhancement`

## Title (GitHub)

Camera path, disk-cache size, cache-pane prefs, and GPU upload budget

## Body (GitHub)

Filed: https://github.com/trailcode/flightsim/issues/14

### Summary

Record and replay camera paths (with a tile URL log and disk prefetch), cap native SQLite disk-cache size from the cache pane, persist cache-pane knobs, and keep pan/zoom hitching down with a shared GPU-upload budget. Z/X roll is a constant FPS-based rate (no altitude scale).

### Problem

- No way to record a camera take or prefetch the tiles it used.
- Disk cache had no user-facing size cap.
- Cache pane **Total** / **Hide RAM** reset every launch; hit/miss totals could not be cleared without toggling **Total**.
- Z/X roll used the same altitude scale as arrow pan, so it crawled near the surface.
- Mesh/texture/stitch GPU creates in one frame still hitch after moving decode/mesh to `Job_cpu`.

### Implemented scope

**Code changes:**

- Shared **GPU uploads / frame** budget; mesh/stitch stay on `Job_cpu`; no same-frame 4-quad placeholder.
- `camera::Camera_path` record / replay / save / load; `Globe_camera::set_pose`.
- `tiles::Tile_manifest` replay URL log and **Load tiles** disk ensure.
- Native **Disk cache size** (GB) -> SQLite LRU `set_max_bytes`.
- Cache pane: **Clear hits**; **Total** and **Hide RAM** default on; `prefs_cache` persist.
- Z/X `roll_about_radial` uses FPS and **Keyboard speed** only.

**Documentation:**

- `README.md`, `src/doc/*` module pages, `src/doc/plans/optimize.md`.

### Acceptance criteria

- [ ] Camera **Record** / **Replay** / **Save** / **Load** work on native; WASM Save downloads / Load uses a picker.
- [ ] **Replay** writes `camera_path_tiles.txt`; **Load tiles** fills missing bodies in the disk store.
- [ ] **Disk cache size** clamps SQLite LRU (native); WASM field stays disabled.
- [ ] Cache pane knobs persist; **Clear hits** zeros counters; **Total** / **Hide RAM** default on.
- [ ] Z/X roll rate is independent of altitude and tracks FPS / Keyboard speed.
- [ ] `Tiles.CachePrefsRoundtripAndClamp` and other new tests pass.
- [ ] User-facing docs match behavior.

### Files touched

- `src/camera_path.*`, `src/tile_manifest.*`, `src/prefs_cache.*`
- `src/globe_camera.*`, `src/globe_renderer.*`, `src/mesh_terrain.*`
- `src/tile_cache.*`, `src/tile_store.*`, `src/main.cpp`
- `tests/smoke_test.cpp`, `README.md`, `src/doc/*`, `src/doc/plans/optimize.md`
- `agents/drafts/issues/active/gh-14-optimize-cache-path.md` (this draft)

### Related

- PR: https://github.com/trailcode/flightsim/pull/15
- Branch: `Trailcode/optimize`
- Follow-on GPU/RAM work: `src/doc/plans/optimize.md`
- Keyboard pan/roll: https://github.com/trailcode/flightsim/issues/12

### Test plan

- [ ] Native Debug/Release build and `flightsim_tests`.
- [ ] Record a short path, Replay, Save, Load.
- [ ] Replay then **Load tiles**; disk cache entry count rises for missing URLs.
- [ ] Change **Disk cache size**, **Worker threads**, **Hide RAM**; restart; values return.
- [ ] Hold Z/X near the surface; roll is usable, not crawling.
- [ ] Docs review ([user-docs-sync.md](../../conventions/user-docs-sync.md)).

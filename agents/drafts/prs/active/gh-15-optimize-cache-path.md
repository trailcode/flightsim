---
github_pr: 15
github_issue: 14
status: active
paired_draft: ../../issues/active/gh-14-optimize-cache-path.md
---

# PR - Trailcode/optimize

## Title

Camera path, disk-cache size, cache-pane prefs, and GPU upload budget

## Summary

- Closes #14.
- Camera **path** record/replay/save/load, replay tile URL log, and **Load tiles** disk prefetch.
- Native **Disk cache size** SQLite LRU cap; cache pane persist (**Total** / **Hide RAM** default on, **Clear hits**).
- Shared **GPU uploads / frame** budget after Job_cpu mesh/decode; Z/X roll is FPS x Keyboard speed (no altitude scale).
- Open next-pass notes in `src/doc/plans/optimize.md` (uniform batching, buffer reuse, drop CPU pixels).

## Files Changed

- `src/camera_path.h` / `src/camera_path.cpp`
- `src/tile_manifest.h` / `src/tile_manifest.cpp`
- `src/prefs_cache.h` / `src/prefs_cache.cpp`
- `src/globe_camera.h` / `src/globe_camera.cpp`
- `src/globe_renderer.h` / `src/globe_renderer.cpp`
- `src/mesh_terrain.h` / `src/mesh_terrain.cpp`
- `src/tile_cache.h` / `src/tile_cache.cpp`
- `src/tile_store.h` / `src/tile_store.cpp`
- `src/main.cpp`
- `tests/smoke_test.cpp`
- `README.md`
- `src/doc/*`, `src/doc/plans/optimize.md`, `agents/conventions/token-lean.md`
- `agents/drafts/issues/active/gh-14-optimize-cache-path.md`
- `agents/drafts/prs/active/gh-15-optimize-cache-path.md` (this draft)

## Related

- Issue: https://github.com/trailcode/flightsim/issues/14
- PR: https://github.com/trailcode/flightsim/pull/15
- Branch: `Trailcode/optimize`

## Test Plan

- [ ] Native Debug/Release build and `flightsim_tests`.
- [ ] Record / Replay / Save / Load a camera path.
- [ ] **Load tiles** from a replay manifest into the disk cache.
- [ ] Change cache pane knobs, restart, confirm persist.
- [ ] Z/X roll near the surface is FPS-based and usable.
- [ ] Docs review for user-visible cache/camera controls.

## Notes

- Commits: `9cbffad` Start, `c31fd92` Record path, `5e8d84e` Doc, `002529a` Disk cache limit, `22b710a` Improve.
- Local draft files were added after the branch was pushed; commit them only if you want them in the PR.

## Post-merge (checklist for the author)

- [ ] Close #14 if fully addressed.
- [ ] Move drafts to `archive/`.

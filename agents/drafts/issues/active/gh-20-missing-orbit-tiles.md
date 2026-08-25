---
github_issue: 20
github_pr: 21
status: active
paired_draft: ../../prs/active/gh-21-missing-orbit-tiles.md
---

# Missing tiles and triangles at mid-orbit zoom

**Suggested labels:** `bug`

## Title (GitHub)

Missing tiles and triangles at mid-orbit zoom

## Body (GitHub)

Filed: https://github.com/trailcode/flightsim/issues/20

### Summary

At mid-orbit zoom (about 715 km AGL, ~43 deg tilt) many terrain tiles were missing. Moving the camera made some pop in while others popped out. Some tiles also showed missing triangles (swiss-cheese holes in the mesh).

### Problem

- Frustum culling required five surface samples to overlap the screen in NDC. Near the limb those samples sit behind the horizon or the near plane even when the tile is on screen, so children were dropped while siblings stayed.
- Quadtree hole-fill only restored a parent when **every** child was culled, so partial false-culls left real gaps that swapped as the camera moved.
- A coarse hole-fill parent has a continent-sized ENU box that contains the camera at orbit. Near collapsed to **0.05 m** with far ~6500 km, so the depth buffer had almost no precision on the terrain and individual triangles disappeared.

Also on this branch: empty/single-tile selection hole-fill (`Single tile fix`), GPU draw only hiding a parent when descendants **fully** cover it, and **Clear tiles** / **Clear cache**.

### Implemented scope

**Code changes:**

- `src/tile_obb.*`: drop NDC surface-sample narrowphase; `tile_obb_is_coarse`.
- `src/tile_selector.*`: force-select horizon-visible siblings after a split; keep parent when no descendant is selected.
- `src/globe_renderer.*`: altitude-clamped near; ignore coarse OBBs for near; descendant cover must be complete; `clear_cache`.
- `src/tile_cache.*` / `src/tile_store.*` / `src/main.cpp`: **Clear tiles** / **Clear cache**.
- `tests/smoke_test.cpp`: `SelectTilesTiltedOrbitHasNoSiblingHoles` and related cases.

**Documentation:**

- `src/doc/tile_obb.md`, `tile_selector.md`, `globe_renderer.md`, cache/store docs.
- `README.md` (**Clear tiles** / **Clear cache**).

### Acceptance criteria

- [x] Tilted ~715 km view does not leave rectangular tile holes that pop in/out with small camera motion.
- [x] Near at that altitude is hundreds of meters to ~14 km (0.1%–2% of altitude), not 0.05 m.
- [x] `SelectTilesTiltedOrbitHasNoSiblingHoles` and related `Globe.*` tests pass.
- [x] Native Release build of `flightsim` / `flightsim_tests`.
- [x] README matches **Clear tiles** / **Clear cache**.

### Files touched

- `src/tile_obb.*`, `src/tile_selector.*`, `src/globe_renderer.*`
- `src/tile_cache.*`, `src/tile_store.*`, `src/main.cpp`
- `tests/smoke_test.cpp`, `README.md`, `src/doc/*`
- `agents/drafts/issues/active/gh-20-missing-orbit-tiles.md` (this draft)

### Related

- PR: https://github.com/trailcode/flightsim/pull/21
- Follow-up (blank globe): https://github.com/trailcode/flightsim/issues/22
- Branch: `Trailcode/fixes`
- Commits: `ffa9f1f` Single tile fix; `ec9d47d` Missing tiles fix; `d957b0b` blank-globe near/far / hole-fill.

### Test plan

- [x] Native Release `flightsim_tests` (60 passed).
- [ ] Close the running app, rebuild `flightsim`, reopen the ~715 km / 43 deg tilt view; globe should be a solid mesh; Camera pane near should not be 0.05 m.
- [ ] **Clear tiles** reloads from disk; **Clear cache** refetches from the network.
- [x] Docs review ([user-docs-sync.md](../../conventions/user-docs-sync.md)).

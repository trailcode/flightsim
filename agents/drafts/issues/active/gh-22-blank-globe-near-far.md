---
github_issue: 22
github_pr: 21
status: active
paired_draft: ../../prs/active/gh-21-missing-orbit-tiles.md
---

# No tiles render after orbit hole-fill / near-plane fix

**Suggested labels:** `bug`

## Title (GitHub)

No tiles render after orbit hole-fill / near-plane fix

## Body (GitHub)

Filed: https://github.com/trailcode/flightsim/issues/22

### Summary

After the mid-orbit hole fix (#20 / PR #21), the globe often drew no terrain tiles. Sky/atmosphere still appeared.

### Problem

- Near was floored at 0.1% of ellipsoid altitude after a 0.1 m straddle sentinel. That floor can sit above real AGL, so every mesh was clipped.
- Hole-fill force-selected horizon-visible children the frustum had already dropped. Off-screen boxes drove near/far and the GPU upload budget.
- Far could collapse to altitude + 1 m with tight mesh-fitted boxes and clip the look-at surface under tilt.

### Implemented scope

**Code changes:**

- `src/globe_renderer.cpp`: skip coarse/straddling boxes for near; cap near at 2% of altitude (no altitude floor); far at least horizon + heuristic far.
- `src/tile_selector.cpp`: restore parent only when a split left no selected descendant.
- `tests/smoke_test.cpp`: `SelectedTilesSurviveNearFar`; sibling-hole check uses frustum.

**Documentation:**

- `src/doc/globe_renderer.md`, `src/doc/tile_selector.md`

### Acceptance criteria

- [x] Default and mid-orbit views select tiles in front of the camera (`SelectedTilesSurviveNearFar`).
- [ ] Manual: tiles visible; Camera Near not 0.05 m and not clipping underfoot mesh.
- [x] `flightsim_tests` (61 passed).

### Related

- https://github.com/trailcode/flightsim/issues/20
- https://github.com/trailcode/flightsim/pull/21
- Branch: `Trailcode/fixes` (`d957b0b`)

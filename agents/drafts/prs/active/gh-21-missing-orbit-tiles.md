---
github_pr: 21
github_issue: 20
github_issue_followup: 22
status: active
paired_draft: ../../issues/active/gh-20-missing-orbit-tiles.md
---

# PR - Trailcode/fixes

## Title

Fix missing orbit tiles and blank-globe near/far regression

## Summary

- Closes #20 and #22.
- Stop frustum NDC surface samples from dropping on-screen tiles at orbit/horizon; keep OBB vs side planes (coarse and underfoot still skip the OBB).
- After a split, restore the parent only when no descendant was selected. Do not force-select horizon-visible children the frustum already rejected.
- Near: ignore coarse and straddling OBBs; cap at 2% of altitude; do not floor by ellipsoid height.
- Far: at least geometric horizon and the altitude-heuristic far.
- Also: single-tile/empty-selection hole-fill; hide a selected parent on zoom-out only when descendants fully cover it; **Clear tiles** / **Clear cache**.

## Files Changed

- `src/tile_obb.cpp` / `src/tile_obb.h`
- `src/tile_selector.cpp` / `src/tile_selector.h`
- `src/globe_renderer.cpp` / `src/globe_renderer.h`
- `src/tile_cache.cpp` / `src/tile_cache.h`
- `src/tile_store.cpp` / `src/tile_store.h`
- `src/main.cpp`
- `tests/smoke_test.cpp`
- `README.md`
- `src/doc/tile_obb.md`, `src/doc/tile_selector.md`, `src/doc/globe_renderer.md`, cache/store/main docs
- `agents/drafts/issues/active/gh-20-missing-orbit-tiles.md`
- `agents/drafts/prs/active/gh-21-missing-orbit-tiles.md` (this draft)

## Related

- Issue: https://github.com/trailcode/flightsim/issues/20
- Follow-up: https://github.com/trailcode/flightsim/issues/22
- PR: https://github.com/trailcode/flightsim/pull/21
- Branch: `Trailcode/fixes`

## Test Plan

- [x] Native Release `flightsim_tests` (61 passed), including `Globe.SelectTilesTiltedOrbitHasNoSiblingHoles` and `Globe.SelectedTilesSurviveNearFar`.
- [ ] Rebuild `flightsim` (close the running exe first). Default view and ~715 km / ~40 deg tilt should show tiles; Camera Near should not be 0.05 m and should not clip the underfoot mesh.
- [ ] **Clear tiles** vs **Clear cache** as documented in README.
- [x] Docs review ([user-docs-sync.md](../../conventions/user-docs-sync.md)).

## Notes

- Drafts were added after the branch was pushed; commit them on `Trailcode/fixes` if they should land in the PR.
- `flightsim.exe` may be locked while the app is running.

## Post-merge (checklist for the author)

- [ ] Close #20 if GitHub did not auto-close.
- [ ] Move drafts to `archive/`.

---
github_pr: 19
github_issue: 18
status: active
paired_draft: ../../issues/active/gh-18-planetary-cloud-shell.md
---

# PR - Trailcode/clouds

## Title

Planetary volumetric cloud shell (second-pass raymarch)

## Summary

- Closes #18.
- First-pass **planetary cloud shell** (1-8 km default): beer-lambert in-scatter, nested sun march, dual HG, 2D wrapping coverage noise. Default off.
- Sampleable `Depth32Float`; pass 1 globe+atmosphere, pass 2 `draw_clouds`, pass 3 ImGui. **clouds** pane under **View**.
- Docs: `src/doc/clouds.md`, `src/doc/plans/clouds.md`, README; **Related** tables in `src/doc`. Does not copy Clouds-URP.
- Includes a `Format src` clang-format pass.

## Files Changed

- `src/globe_renderer.h` / `src/globe_renderer.cpp`
- `src/main.cpp`
- `README.md`
- `src/doc/clouds.md`, `src/doc/plans/clouds.md`, `src/doc/globe_renderer.md`, `src/doc/main.md`, `src/doc/architecture.md`
- `src/doc/*.md` Related tables
- clang-format on other `src/` / `tests/` files
- `agents/drafts/issues/active/gh-18-planetary-cloud-shell.md`
- `agents/drafts/prs/active/gh-19-planetary-cloud-shell.md` (this draft)

## Related

- Issue: https://github.com/trailcode/flightsim/issues/18
- PR: https://github.com/trailcode/flightsim/pull/19
- Branch: `Trailcode/clouds`

## Test Plan

- [ ] Native Debug/Release build and `flightsim_tests`.
- [ ] Enable **Clouds**; deck over terrain and from orbit; lighting does not blow out to white continents.
- [ ] Terrain occludes the march; ImGui still works with clouds on.
- [ ] **Sun offset** still drives lighting; planet occults the sun in the light march.
- [ ] Docs review for the **clouds** pane and README.

## Notes

- Commits: `7c2de4a` Start, `21d8ab6` Doc, `bd12a50` Doc update, `084737b` Format src.
- Local draft files were added after the branch was pushed; commit them only if you want them in the PR.

## Post-merge (checklist for the author)

- [ ] Close #18 if fully addressed.
- [ ] Move drafts to `archive/`.

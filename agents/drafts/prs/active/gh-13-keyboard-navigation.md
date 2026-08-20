---
github_pr: 13
github_issue: 12
status: active
paired_draft: ../../issues/active/gh-12-keyboard-navigation.md
---

# PR - Trailcode/keyboard-navigation

## Title

Add keyboard pan and radial roll

## Summary

- Closes #12.
- Optional **Arrow keys pan** (on by default): Up/Down/Left/Right pan with the inverted LMB arcball (viewport-center pick). Uncheck to restore ImGui arrow navigation.
- **Z / X** roll the view about Earth-center -> camera (`roll_about_radial`); looking at Earth, Z is clockwise and X is counterclockwise.

## Files Changed

- `src/main.cpp`
- `src/globe_camera.h`
- `src/globe_camera.cpp`
- `README.md`
- `src/doc/main.md`
- `src/doc/globe_camera.md`
- `src/doc/architecture.md`
- `agents/drafts/issues/active/gh-12-keyboard-navigation.md`
- `agents/drafts/prs/active/gh-13-keyboard-navigation.md` (this draft)

## Related

- Issue: https://github.com/trailcode/flightsim/issues/12
- PR: https://github.com/trailcode/flightsim/pull/13
- Branch: `Trailcode/keyboard-navigation`

## Test Plan

- [ ] Native Release build.
- [ ] Hold arrows with **Arrow keys pan** on; globe pans (Up = LMB-drag-down).
- [ ] Uncheck **Arrow keys pan**; arrows navigate ImGui.
- [ ] Hold Z/X; horizon rolls about Earth-center-to-camera.
- [ ] LMB drag while holding arrows: mouse owns the gesture.
- [ ] README controls table matches on-screen help line.

## Notes

- Commits on the branch: `75a5b42` Start, `c750708` Rotate view.
- Local draft files were added after the branch was pushed; commit them only if you want them in the PR.

## Post-merge (checklist for the author)

- [ ] Close #12 if fully addressed.
- [ ] Move drafts to `archive/`.

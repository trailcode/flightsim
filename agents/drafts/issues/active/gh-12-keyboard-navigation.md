---
github_issue: 12
github_pr: 13
status: active
paired_draft: ../../prs/active/gh-13-keyboard-navigation.md
---

# Keyboard pan and radial roll

**Suggested labels:** `enhancement`

## Title (GitHub)

Add keyboard pan (arrow keys) and radial roll (Z/X)

## Body (GitHub)

Filed: https://github.com/trailcode/flightsim/issues/12

### Summary

Add optional arrow-key pan and Z/X roll so the globe can be steered without the mouse.

### Implemented scope

**Code changes:**

- `src/main.cpp`: **Arrow keys pan** (on by default); inverted LMB arcball from viewport center; Z/X call `roll_about_radial`.
- `src/globe_camera.h` / `src/globe_camera.cpp`: `roll_about_radial` rotates target/up about Earth-center -> eye.

**Documentation:**

- `README.md` controls table and prose.
- `src/doc/main.md`, `src/doc/globe_camera.md`, `src/doc/architecture.md`.

### Acceptance criteria

- [ ] Arrow keys pan when **Arrow keys pan** is on; unchecking restores ImGui keyboard nav.
- [ ] Z rolls clockwise and X counterclockwise when looking at Earth.
- [ ] Mouse LMB/RMB/MMB still take priority over arrow pan while dragging.
- [ ] User-facing docs match behavior.
- [ ] Native Release build succeeds.

### Files touched

- `src/main.cpp`
- `src/globe_camera.h`
- `src/globe_camera.cpp`
- `README.md`
- `src/doc/main.md`
- `src/doc/globe_camera.md`
- `src/doc/architecture.md`
- `agents/drafts/issues/active/gh-12-keyboard-navigation.md` (this draft)

### Related

- PR: https://github.com/trailcode/flightsim/pull/13
- Branch: `Trailcode/keyboard-navigation`

### Test plan

- [ ] Hold arrows with **Arrow keys pan** on; globe pans (Up = LMB-drag-down).
- [ ] Uncheck **Arrow keys pan**; arrows navigate ImGui.
- [ ] Hold Z/X; horizon rolls about Earth-center-to-camera.
- [ ] LMB drag while holding arrows: mouse owns the gesture.
- [ ] Docs review.

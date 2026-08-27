---
github_issue: 23
github_pr: 24
status: active
paired_draft: ../../prs/active/gh-24-fpv-gamepad-nav.md
---

# FPV camera mode and Xbox gamepad navigation

**Suggested labels:** `enhancement`

## Title (GitHub)

FPV camera mode and Xbox gamepad navigation

## Body (GitHub)

Filed: https://github.com/trailcode/flightsim/issues/23

### Summary

Add an **FPV** camera mode next to Orbit, native Xbox/GLFW gamepad steering, Shift+RMB (and pad LB) rotate-about-camera-to-pick, Orbit WASD pan, debug Draw axes, and analog RT zoom-in in Orbit.

### Problem

- Navigation was Orbit-only (pick-and-drag). There was no first-person fly/look mode.
- Native GLFW already exposes mapped gamepads, but the camera did not read them.
- RMB tilt/spin had no camera-to-pick roll (useful when the radial spin axis is a poor match).

### Implemented scope

**Code changes:**

- `src/globe_camera.*`: `look_fpv`, `translate_fpv`, `roll_about_radial`, `orbit_about_origin`; `tilt_drag(..., eye_to_pick)` keeps the eye and rolls about camera-to-pick.
- `src/main.cpp`: **Camera mode** combo; FPV click-to-capture / Esc; Orbit WASD; GLFW `glfwGetGamepadState` (first mapped pad; WASM stubbed); Orbit R-stick tilt (screen-center / limb pick), LB or Shift = camera-to-pick; RT analog zoom in; LT multiplies L-stick 1-4x; FPV LB remaps look-X to radial roll.
- `src/globe_renderer.*`: optional **Draw axes** (orange camera-to-Earth, blue ECEF +Z).
- `tests/smoke_test.cpp`: `Camera.FpvLookAndTranslate`, `Camera.TiltShiftRotatesAboutEyeToPick`.

**Documentation:**

- `README.md` Orbit / FPV / gamepad tables.
- `src/doc/main.md`, `globe_camera.md`, `globe_renderer.md`, `architecture.md`.

### Acceptance criteria

- [x] **Camera mode** Orbit (default) and FPV in the **flightsim** pane.
- [x] FPV: click empty view to look, Esc releases, WASD fly, Shift 4x, Ctrl+mouse X rolls about camera-to-Earth.
- [x] Orbit: WASD pans like arrows; Shift+RMB rolls about camera-to-pick; R-stick matches RMB tilt; LB+R-stick is the pad Shift+RMB; RT analog zoom in.
- [x] Native pad polling; WASM does not steer from a gamepad.
- [x] User-facing docs match controls.
- [x] Native Release compile of `flightsim` / tests (`Camera.TiltShiftRotatesAboutEyeToPick`).

### Files touched

- `src/globe_camera.cpp`, `src/globe_camera.h`
- `src/main.cpp`
- `src/globe_renderer.cpp`, `src/globe_renderer.h`
- `tests/smoke_test.cpp`
- `README.md`, `src/doc/main.md`, `src/doc/globe_camera.md`, `src/doc/globe_renderer.md`, `src/doc/architecture.md`
- `agents/drafts/issues/active/gh-23-fpv-gamepad-nav.md` (this draft)

### Related

- PR: https://github.com/trailcode/flightsim/pull/24
- Branch: `Trailcode/camera-nav`

### Test plan

- [ ] Close a running `flightsim.exe` and rebuild Release so the linker can replace the binary.
- [ ] Orbit: LMB/RMB/scroll unchanged; WASD pan; Shift+RMB camera-to-pick; yellow pivot while RMB/MMB/R-stick tilt.
- [ ] FPV: click-capture look, Esc, WASD, Shift, Ctrl+mouse roll.
- [ ] Xbox pad: L-stick pan/fly, LT boost, R-stick tilt/look, LB modifier, RT zoom in; **camera** pane `Pad:` shows `LB` / `RT` while held.
- [ ] Replay still ignores mouse, keyboard, and pad view controls.
- [x] Docs review ([user-docs-sync.md](../../conventions/user-docs-sync.md)).

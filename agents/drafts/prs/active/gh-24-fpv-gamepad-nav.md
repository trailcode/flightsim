---
github_pr: 24
github_issue: 23
status: active
paired_draft: ../../issues/active/gh-23-fpv-gamepad-nav.md
---

# PR - Trailcode/camera-nav

## Title

Add FPV camera mode and Xbox gamepad navigation

## Summary

- Closes #23.
- Add **Camera mode** Orbit (default) and FPV: click-to-capture look, WASD fly, Shift 4x, Ctrl+mouse radial roll, Esc release.
- Orbit: WASD pan, Shift+RMB (and pad **LB** + R-stick) rotate about camera-to-pick, R-stick tilt/spin, analog **RT** zoom in.
- Native GLFW gamepad (first mapped pad); WASM stubbed. Optional **Draw axes** in flightsim Debug.

## Files Changed

- `src/globe_camera.cpp` / `src/globe_camera.h`
- `src/main.cpp`
- `src/globe_renderer.cpp` / `src/globe_renderer.h`
- `tests/smoke_test.cpp`
- `README.md`
- `src/doc/main.md`, `src/doc/globe_camera.md`, `src/doc/globe_renderer.md`, `src/doc/architecture.md`
- `agents/drafts/issues/active/gh-23-fpv-gamepad-nav.md`
- `agents/drafts/prs/active/gh-24-fpv-gamepad-nav.md` (this draft)

## Related

- Issue: https://github.com/trailcode/flightsim/issues/23
- PR: https://github.com/trailcode/flightsim/pull/24
- Branch: `Trailcode/camera-nav`

## Test Plan

- [ ] Close a running `flightsim.exe`, rebuild Release, relaunch.
- [ ] Orbit mouse/keyboard: LMB arcball, RMB tilt, Shift+RMB camera-to-pick, WASD pan, Z/X roll.
- [ ] FPV: click empty view, look, WASD, Shift, Ctrl+mouse X roll, Esc.
- [ ] Xbox pad: L-stick, LT, R-stick, LB, RT; **camera** pane `Pad:` shows `LB` / `RT` while held.
- [ ] Path **Replay** ignores view controls.
- [x] `Camera.FpvLookAndTranslate` and `Camera.TiltShiftRotatesAboutEyeToPick` in `flightsim_tests`.
- [x] Docs review ([user-docs-sync.md](../../conventions/user-docs-sync.md)).

## Notes

- Drafts were added after the branch was pushed; commit them on `Trailcode/camera-nav` if they should land in the PR.
- `flightsim.exe` may be locked while the app is running (LNK1104).

## Post-merge (checklist for the author)

- [ ] Close #23 if GitHub did not auto-close.
- [ ] Move drafts to `archive/`.

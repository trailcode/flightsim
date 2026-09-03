# 03 — Camera orbit

## Goal

Navigate an ECEF camera with README Orbit controls and see a simple Earth sphere move under you.

## Why

Streaming tiles only make sense once pick, orbit, tilt, and zoom feel right on a sphere. Input must respect ImGui.

## You will build

- ECEF eye / target / up
- LMB arcball; RMB tilt/spin (Shift = camera-to-pick); scroll/MMB zoom
- WASD / arrows pan; Z/X roll
- Ray vs sphere pick; skip camera when ImGui wants the mouse
- Minimal sphere (or grid) draw

## Concepts

*Stub.*

- Arcball about Earth center vs tilt about surface pick
- Keeping a surface point under the cursor while zooming
- View/proj matrices from ECEF pose

Depth: [globe_camera.md](../../src/doc/globe_camera.md); README Controls — Orbit.

## Steps

*Stub.*

1. Represent camera pose in ECEF; build view matrix.
2. Draw a unit/sphere Earth for feedback.
3. Wire mouse gestures one at a time (orbit, then zoom, then tilt).
4. Add keyboard pan/roll; gate on ImGui.
5. Manual checklist below.

## Check yourself

**Native:** run exe; Orbit checklist below.

**WASM:** rebuild `build-em`, serve localhost; same checklist in the browser.

- [ ] LMB orbits about Earth
- [ ] Scroll zooms toward point under cursor
- [ ] RMB tilt/spin; Shift+RMB uses camera-to-pick
- [ ] WASD pans; Z/X rolls
- [ ] Dragging ImGui does not move the camera

## Common mistakes

*Stub.*

- Mixing world-up with ECEF up incorrectly near poles
- Applying camera motion while ImGui is capturing the mouse
- Zoom that slides sideways off the pick

## Stretch

Show a small marker at the current pick point while dragging.

## Agent shortcut

[agents/reproduce/03-camera-orbit.md](../../agents/reproduce/03-camera-orbit.md)

## Next

[04-static-globe.md](04-static-globe.md)

# 10a — FPV and gamepad

## Goal

Add Camera mode FPV (mouse look + WASD fly) and native Xbox/GLFW gamepad mappings per the README.

## Why

Orbit is for inspecting the globe; FPV is the flight-sim navigation mode. Gamepad is native-only polish but part of documented behavior.

## You will build

- Orbit / FPV mode toggle (flightsim pane)
- FPV: click-to-capture look; WASD fly (Shift = 4x); Ctrl+mouse X radial roll
- Native gamepad: L-stick pan/fly, LT speed, R-stick look or tilt/spin, RT zoom (Orbit), LB modifiers
- Unit tests if you mirror oracle `Camera.Fpv*` / tilt-shift cases

## Concepts

*Stub.*

- Capture mouse vs UI hit-testing
- Radial roll about camera-to-Earth
- GLFW gamepad mapping vs raw joystick

Depth: [globe_camera.md](../../src/doc/globe_camera.md); README Controls — FPV / gamepad.

## Steps

*Stub.*

1. Add camera mode enum; keep Orbit path working.
2. Implement FPV look/translate/roll.
3. Map gamepad axes/buttons to the same operations.
4. Show Pad status in camera pane when mapped.

## Check yourself

**Native:** `--gtest_filter=Camera.*` + exe checklist (gamepad if present).

**WASM:** FPV checklist in browser (no Xbox gamepad requirement).

- [ ] FPV: click capture, look, WASD, Shift speed
- [ ] Exit capture / UI click behaves sanely
- [ ] Gamepad (native, if present): stick + triggers + LB modifiers
- [ ] Orbit mode still matches lesson 03 expectations

## Common mistakes

*Stub.*

- Leaving mouse captured when ImGui needs it
- Applying Orbit and FPV gestures in the same frame
- Hard-coding one controller layout without GLFW mappings

## Stretch

Invert-Y or sensitivity sliders (optional).

## Agent shortcut

Part of [agents/reproduce/10-features.md](../../agents/reproduce/10-features.md) (section A/B)

## Next

[10b-prefs-session.md](10b-prefs-session.md)

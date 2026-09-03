# 03 — Camera orbit

**Outcome:** Orbit about Earth on native and WASM; pick-based pan/tilt/zoom matches README Orbit controls (sphere pick OK).

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 03 only. Assume geo math works; both targets build.

Read first:
- agents/reproduce/03-camera-orbit.md
- agents/reproduce/_dual-target.md
- README.md Controls (Orbit section)
- src/doc/globe_camera.md (oracle)

Goal:
- ECEF eye / target / up camera
- Orbit: LMB arcball; RMB tilt/spin (Shift = camera-to-pick); scroll/MMB zoom
- WASD / arrows pan; Z/X roll
- Ray vs sphere pick; ImGui-wants-mouse skips camera drag
- Draw a simple Earth sphere so motion is visible
- Same behavior in native exe and browser build (pointer/button mapping via GLFW)

Out of scope: tile streaming, FPV mode, gamepad, elevation meshes.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                          | Out                   |
| --------------------------- | --------------------- |
| Camera orbit + input wiring | Tile cache, FPV, path |
| Minimal sphere draw         | LOD, HTTP             |

## Preferred reading

- [globe_camera.md](../../src/doc/globe_camera.md)
- [_dual-target.md](_dual-target.md)
- [README.md](../../README.md) Controls — Orbit

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim.exe
```

- [ ] LMB orbits; scroll zooms to cursor pick; RMB tilt/spin; Shift+RMB camera-to-pick
- [ ] WASD pans; Z/X rolls; ImGui drag does not move camera

## Verify (WASM)

```powershell
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] Same Orbit checklist in the browser on localhost

## Freeze

- ECEF camera pose as source of truth for view matrix

## Handoff

Phase 04: texture the globe (both targets).

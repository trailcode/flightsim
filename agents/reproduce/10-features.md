# 10 — Remaining features

**Outcome:** README features not covered in 01-09: FPV, gamepad (native), prefs, histogram/curves, camera path, clouds — on **both** native and WASM (gamepad native-only).

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 10 only. Phases 01-09 already work on native and WASM.

Read first:
- agents/reproduce/10-features.md
- agents/reproduce/_dual-target.md
- README.md (Panels, Controls FPV, Cache)
- src/doc: prefs_*.md, hist_viewport.md, camera_path.md, clouds.md

Implement in priority order (human may split chats):

A. Camera mode Orbit/FPV + unit tests if oracle has Camera.Fpv*
B. Native Xbox/GLFW gamepad mappings per README (skip on WASM)
C. Prefs: cache/ui/session — native APPDATA; WASM localStorage / Cache Storage analogues already from earlier phases
D. Histogram + curve R/G/B LUT; Fit/Smooth/Pretty/Log
E. Camera path record/save/load/replay + Load tiles / request log (WASM: download/file picker as in README)
F. Clouds shell (default off)

Out of scope: redesigning LOD/elevation; introducing WASM for the first time (that was phases 01+).
Keep both targets green. Do not git commit/push.
```

## Scope

| In                                      | Out                         |
| --------------------------------------- | --------------------------- |
| README panels/controls not yet done     | Rewriting tile select       |
| Dual-target for each feature            | New basemap providers       |

## Preferred reading

- [prefs_cache.md](../../src/doc/prefs_cache.md), [prefs_ui.md](../../src/doc/prefs_ui.md), [prefs_session.md](../../src/doc/prefs_session.md)
- [hist_viewport.md](../../src/doc/hist_viewport.md), [camera_path.md](../../src/doc/camera_path.md), [clouds.md](../../src/doc/clouds.md)
- Tests: `Camera.*`, `Hist.*`, `UiPrefs.*`, `SessionPrefs.*`, `Tiles.CachePrefs*`, `Tiles.Manifest*`
- [_dual-target.md](_dual-target.md)

## Verify (native)

```powershell
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\flightsim.exe
.\scripts\check-nonascii-src.ps1
```

- [ ] FPV: click capture, look, WASD, Shift speed
- [ ] Gamepad (if device present): stick pan/fly, triggers, LB modifiers
- [ ] Restart restores window + camera (session prefs)
- [ ] Cache pane polish: disk, workers, uploads/frame, clear tiles/cache
- [ ] Histogram + curves; Fit works
- [ ] Path record/replay; Load tiles pulls missing bodies
- [ ] Clouds off by default; enabling shows shell without hard crash

## Verify (WASM)

```powershell
. C:\src\emsdk\emsdk_env.ps1
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] FPV works in browser (pointer lock / click capture as designed)
- [ ] Prefs/camera survive reload via localStorage
- [ ] Path save/load via download/picker (README behavior)
- [ ] Histogram/curves/clouds work or degrade per documented WASM limits
- [ ] No gtest expected on WASM

## Freeze / done

Playbook complete when README behavior matches on **native and WASM** and native tests pass.

## Handoff

Day-to-day work returns to [AGENTS.md](../../AGENTS.md) and module docs — not this folder.

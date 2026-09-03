# 09 — Sky, atmosphere, lighting

**Outcome:** Sun shading, star skybox, atmosphere on native and WASM.

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 09 only.

Read first:
- agents/reproduce/09-sky-atmosphere-lighting.md
- agents/reproduce/_dual-target.md
- README.md Lighting and sky
- src/doc/globe_renderer.md; plans/atmosphere.md if present

Goal:
- Sun offset 0-360; smooth terrain normals
- Skybox from data/starmap/ (default on); fade ~80-100 km — stage/preload for WASM
- Atmosphere ~100 km shell (sky inside / limb from orbit)
- flightsim pane knobs; attribution as appropriate
- Verify both targets

Out of scope: cloud shell (phase 10), histogram.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                      | Out               |
| ----------------------- | ----------------- |
| Sun, skybox, atmosphere | Clouds raymarch   |
| `data/starmap/` staging | Camera path       |

## Preferred reading

- [README.md](../../README.md) Lighting and sky
- [globe_renderer.md](../../src/doc/globe_renderer.md)
- [_dual-target.md](_dual-target.md)

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim.exe
```

- [ ] Sun offset; atmosphere limb; skybox fade; toggles safe

## Verify (WASM)

```powershell
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] Same lighting/sky checklist; starmap available in browser build

## Freeze

- ~100 km atmosphere height as user-facing behavior

## Handoff

Phase 10: remaining features (FPV, prefs, hist, path, clouds) — still both targets.

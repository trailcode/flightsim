# 09 — Sky, atmosphere, lighting

## Goal

Add directional sun shading, the NASA star skybox fade, and a ~100 km atmosphere (sky inside / limb from orbit).

## Why

Lighting and atmosphere sell the “from space / near surface” feel once terrain streams. Keep clouds for a later lesson — they are GPU-heavy.

## You will build

- Sun offset (0-360) relative to camera longitude; smooth terrain normals
- Skybox from `data/starmap/` (default on); fade ~80-100 km
- Atmosphere shell (~100 km): in-atmosphere sky + orbital limb
- flightsim pane toggles/knobs
- Attribution (NASA/GSFC SVS, Gaia) as appropriate

## Concepts

*Stub.*

- View-dependent sun azimuth trick
- Cubemap fade with altitude
- Cheap atmosphere models vs full aerial perspective

Depth: [globe_renderer.md](../../src/doc/globe_renderer.md), [plans/atmosphere.md](../../src/doc/plans/atmosphere.md) if present, README Lighting and sky.

## Steps

*Stub.*

1. Add directional light + normal-based shading.
2. Stage/load star cubemap; fade by altitude.
3. Implement atmosphere pass/knobs.
4. Wire ImGui toggles; verify off paths.

## Check yourself

**Native and WASM** (stage/preload `data/starmap/` for the browser build):

- [ ] Sun offset changes shading direction
- [ ] From orbit: limb visible when atmosphere on
- [ ] Near/above ~100 km: stars fade in
- [ ] Skybox/atmosphere toggles do not crash
- [ ] Draw axes (if present) show camera-radial and Earth NS

## Common mistakes

*Stub.*

- Atmosphere that clips the globe (depth/pass order)
- Forgetting to ship `data/starmap/` next to the exe
- Jumping into clouds before lighting is stable

## Stretch

Sun disk or simple exposure control (optional; not required by README).

## Agent shortcut

[agents/reproduce/09-sky-atmosphere-lighting.md](../../agents/reproduce/09-sky-atmosphere-lighting.md)

## Next

[10a-fpv-gamepad.md](10a-fpv-gamepad.md) (feature pack; order flexible after 09)

# 08 — Elevation

## Goal

Drape Esri Terrain3D LERC heights on tile meshes with Apply elevation and Elevation LoD behavior matching the README.

## Why

Flat sphere is fine for orbit demos; flight-sim foundation needs terrain. Elevation has its own max z, cache keys, and ancestor fallback.

## You will build

- Terrain3D LERC fetch/decode (max z 16)
- Apply elevation (default on); off = sphere and no elev fetch
- Elevation LoD multiplier (default 0.5)
- Ancestor elev + UV remap when fine missing
- OBB height pad while unmeshed
- Tests for URL/max z, mesh res, UV remap, sea-level vs height

## Concepts

*Stub.*

- Imagery z vs elevation z
- LERC grids -> height samples on Mercator UV
- Why unmeshed OBBs need a height range for frustum tests

Depth: [lerc_decoder.md](../../src/doc/lerc_decoder.md), [mesh_terrain.md](../../src/doc/mesh_terrain.md), README Imagery and elevation.

## Steps

*Stub.*

1. Add LERC dependency; decode a fixture or sample tile.
2. Request elev tiles alongside imagery.
3. Sample heights into mesh build; toggle Apply elevation.
4. Implement Elevation LoD multiplier.
5. Pad OBBs; confirm pick follows mesh when ready.

## Check yourself

**Native:** elev-related gtests + exe checklist.

**WASM:** same Apply elevation / Elev LoD checklist in the browser.

- [ ] Apply elevation on: terrain visible up close
- [ ] Apply elevation off: smooth sphere; no elev spam
- [ ] Elevation LoD 0.5 vs 1.0 changes density / elev zoom
- [ ] Orbit pick follows elevated mesh when loaded

## Common mistakes

*Stub.*

- Fetching elev beyond z 16 without fallback
- Growing OBB horizontal extent when padding height
- Leaving elev requests on when Apply elevation is off

## Stretch

Debug color by elev tile z.

## Agent shortcut

[agents/reproduce/08-elevation.md](../../agents/reproduce/08-elevation.md)

## Next

[09-sky-atmosphere-lighting.md](09-sky-atmosphere-lighting.md)

# 04 — Static globe / first imagery

## Goal

Put real map imagery on the sphere (at least z0 or a fixed tile set) so lon/lat UVs are proven before streaming complexity.

## Why

If textures do not glue to the globe now, LOD and cache bugs later look like “renderer” issues. Keep fetch dumb; alignment is the lesson.

## You will build

- Textured Earth from Web Mercator JPEG/PNG
- Minimum z0 (or few static tiles)
- One-shot HTTP or checked-in fixture (full cache = lesson 05)
- UV mapping consistent with geo helpers

## Concepts

*Stub — fill when authoring the full lesson.*

- Mercator UV <-> lon/lat on a sphere mesh
- sRGB texture views for imagery
- Why a single z0 tile is enough to validate seams later

Depth: [basemap_config.md](../../src/doc/basemap_config.md), [decoder_imagery.md](../../src/doc/decoder_imagery.md), [mesh_terrain.md](../../src/doc/mesh_terrain.md).

## Steps

*Stub.*

1. Build a sea-level ECEF mesh with Mercator UVs.
2. Load one imagery tile (fixture or single download).
3. Decode and upload a GPU texture; draw.
4. Orbit and confirm continents stay fixed on Earth.

## Check yourself

**Native and WASM** (rebuild both; serve WASM on localhost):

- [ ] Recognizable Earth imagery on the sphere
- [ ] Orbit keeps texture glued to Earth
- [ ] Resize does not crash

## Common mistakes

*Stub.*

- OpenGL-style V flip assumptions on WebGPU
- Lon/lat seams at the antimeridian for multi-tile layouts
- Blocking the UI thread on a huge decode (preview of lesson 07)

## Stretch

Draw tile outlines in wireframe for the static set.

## Agent shortcut

[agents/reproduce/04-static-globe.md](../../agents/reproduce/04-static-globe.md)

## Next

[05-fetch-cache.md](05-fetch-cache.md)

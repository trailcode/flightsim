# 02 — Geo

## Goal

Implement sphere-Earth geodetic/ECEF helpers and Web Mercator tile ids with solid unit tests.

## Why

Camera, meshes, OBBs, and tile URLs all share one coordinate story. Wrong radius, ellipsoid habit, or tile Y convention will haunt every later lesson.

## You will build

- Constants (mean Earth radius, Mercator helpers)
- Geodetic <-> ECEF round-trip; ENU basis as needed
- `Tile_id` (z, y, x; Y from north), bounds, parent, UV-in-ancestor
- `Geo.*` (or equivalent) tests

## Concepts

*Stub.*

- Sphere vs WGS84 ellipsoid (this project: sphere)
- Height = meters above sphere surface
- TMS/ArcGIS Y-from-north vs XYZ-from-south
- Why `parent_tile` / UV remapping matter for cache fallbacks

Depth: [geo.md](../../src/doc/geo.md).

## Steps

*Stub.*

1. Add failing tests for ECEF round-trips and known tiles.
2. Implement constants + ECEF.
3. Implement Web Mercator helpers.
4. Run `--gtest_filter=Geo.*`.

## Check yourself

**Native:** build Release; `--gtest_filter=Geo.*`; ASCII check.

**WASM:** `cmake --build build-em` still succeeds.

## Common mistakes

*Stub.*

- Using ellipsoid formulas “because GPS”
- Flipping tile Y when building URLs
- Degrees vs radians at API boundaries

## Stretch

Plot a few tile bounds on paper at z=2.

## Agent shortcut

[agents/reproduce/02-geo.md](../../agents/reproduce/02-geo.md)

## Next

[03-camera-orbit.md](03-camera-orbit.md)

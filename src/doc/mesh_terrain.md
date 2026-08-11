# `tiles::build_mesh_terrain`

Developer reference for building a grid mesh for one Web Mercator tile in ECEF, with positions relative to a per-tile origin for GPU precision. API: [`mesh_terrain.h`](../mesh_terrain.h), [`mesh_terrain.cpp`](../mesh_terrain.cpp).

Maintainers: update this file when mesh topology, origin policy, or elevation sampling change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Types

- `Mesh_terrain_vertex` -- `px,py,pz` (float, relative to origin) + `u,v`
- `Mesh_terrain` -- vertices, indices, `tile_id`, `origin_x/y/z` (double ECEF)

## `build_mesh_terrain(tile, elevation, mesh_res)`

- `mesh_res` -- quads per edge (vertices = `mesh_res + 1`). Renderer default: **32**.
- Samples lon/lat across the tile bounds; converts to ECEF on the sphere.
- If `elevation` is non-null, bilinear sample `Elevation_tile::heights_m` for height above the sphere.
- **Live path passes `nullptr`** -- sea-level meshes only ([lerc_decoder.md](lerc_decoder.md)).

UVs are 0-1 across the tile; the renderer remaps them when drawing ancestor imagery fallbacks.

## Naming

Canonical stem is **`mesh_terrain`** (not `terrain_mesh`). See [file-naming.md](../../agents/conventions/file-naming.md).

## Related

- [globe_renderer.md](globe_renderer.md)
- [geo.md](geo.md)
- [lerc_decoder.md](lerc_decoder.md)

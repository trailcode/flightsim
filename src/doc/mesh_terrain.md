# `tiles::build_mesh_terrain`

Developer reference for building a grid mesh for one Web Mercator tile in ECEF, with positions relative to a per-tile origin for GPU precision. API: [`mesh_terrain.h`](../mesh_terrain.h), [`mesh_terrain.cpp`](../mesh_terrain.cpp).

Maintainers: update this file when mesh topology, origin policy, or elevation sampling change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Types

- `Mesh_terrain_vertex` -- `px,py,pz` (float, relative to origin), `nx,ny,nz` (ECEF smooth normal), `u,v`
- `Mesh_terrain` -- vertices, indices, `line_indices` (wireframe line list), `tile_id`, `mesh_res`, `origin_x/y/z` (double ECEF)
- `Tile_contact` / `tile_contact(a, b)` -- shared edge (including mixed zoom / parent fallback) or corner; used to stitch normals
- `apply_smooth_normals(mesh, neighbors, count)` -- area-weighted average of connected triangle normals, plus neighbor / parent-fallback triangles on shared edges

## `build_mesh_terrain(tile, elevation, mesh_res, elev_uv)`

- `mesh_res` -- quads per edge (vertices = `mesh_res + 1`). The renderer picks this from `elevation_mesh_res` (16 when elevation z matches the imagery tile; halves per coarser elevation zoom, min 4).
- Samples lon/lat across the tile bounds; converts to ECEF on the sphere.
- If `elevation` is non-null, bilinear sample `Elevation_tile::heights_m` for height above the sphere.
- `elev_uv` remaps mesh UV into an ancestor elevation grid (identity `{0,0,1}` when the elevation tile matches the mesh id).
- Origin stays at the sea-level tile center (float-safe offsets). Missing / failed elevation -> height 0.

UVs are 0-1 across the tile. The renderer remaps them in the vertex shader (`uv_rect` in the tile UBO) when the bound texture is an ancestor.

`build_mesh_terrain` fills intra-tile smooth normals and wireframe `line_indices`. The renderer keeps a CPU copy of each GPU mesh and restitches with `apply_smooth_normals` on a `Job_cpu` worker when a touching visible tile (same z, children, or coarser parent fallback) is added, removed, or rebuilt -- looked up from the 8 adjacent slots, not by comparing every visible pair -- then re-uploads vertices on the render thread.

`ray_hit_mesh_terrain` ray-tests that CPU mesh (closest triangle, both faces) so pan, tilt, and zoom can pivot on elevated terrain. The renderer also fits that tile's OBB to the mesh vertices (`set_tile_obb_from_mesh`) for cull, SSE, and debug draw.

## Naming

Canonical stem is **`mesh_terrain`** (not `terrain_mesh`). See [file-naming.md](../../agents/conventions/file-naming.md).

## Related

| Doc                                    | Notes           |
| -------------------------------------- | --------------- |
| [globe_renderer.md](globe_renderer.md) | GPU upload      |
| [geo.md](geo.md)                       | ECEF / tiles    |
| [lerc_decoder.md](lerc_decoder.md)     | Height grids    |

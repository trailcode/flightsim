# `globe` tile OBBs and culls

Developer reference for oriented boxes and visibility tests for Web Mercator tiles on the sphere. Used by the tile selector for horizon/frustum culling and imagery SSE. API: [`tile_obb.h`](../tile_obb.h), [`tile_obb.cpp`](../tile_obb.cpp).

Maintainers: update this file when OBB construction or cull/SSE math change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## `Tile_obb`

| Field          | Meaning                                                                 |
| -------------- | ----------------------------------------------------------------------- |
| `center`       | ECEF center                                                             |
| `axis[3]`      | Unit ENU axes at tile center (E, N, U)                                  |
| `half`         | Half-extents along those axes                                           |
| `corners`      | Eight ECEF corners                                                      |
| `height_min_m` | Geodetic height for frustum samples (unmeshed range or mesh ENU-z min)  |
| `height_max_m` | Geodetic height for frustum samples (unmeshed range or mesh ENU-z max)  |

`make_tile_obb(id)` / `set_tile_obb_from_mesh(id, mesh)` -- unmeshed box until a mesh is published, then an ENU box around that mesh's vertices. Unmeshed boxes start from the sea-level 9-sample footprint and extend **ENU Z only** by a height range so `half.x` / `half.y` (imagery SSE) do not grow. Height range is a decoded Elevation ancestor when `set_unmeshed_obb_height_pad(true, cache)` is set, else Terrain3D min/max (`c_terrain_height_min_m` / `c_terrain_height_max_m`) when pad is on and no grid is in cache. Pad off (tests, Apply elevation off) keeps a thin sea-level box. Sea-level / padded entries may be dropped when the cache exceeds 16384; mesh-fitted boxes are kept until that cap is all mesh entries. Unmeshed boxes rebuild when the height range changes (grid arrives after a Terrain3D fallback).

## Visibility

| Function                    | Role                                                                 |
| --------------------------- | -------------------------------------------------------------------- |
| `tile_horizon_visible`      | Lon/lat rectangle intersect visible spherical cap around eye nadir (~0.05 rad pad). Uses the geographic rect, not OBB corners, so coarse tiles are not over-culled. |
| `tile_obb_is_coarse`        | Lon/lat span > 20 deg (ENU OBB is a poor fit).                                                       |
| `tile_frustum_visible`      | OBB vs side planes. Coarse and underfoot tiles skip the OBB tests.                                   |
| `project_tile_obb_screen`   | Project corners; axis-aligned screen bounds (y down). False if all behind near. |
| `tile_obb_closest_point`    | Closest point on the box to a query (the query when inside).         |
| `tile_obb_view_depth_range` | Min/max signed depth along a unit look direction (near-plane support). |
| `tile_obb_sse_pixels`       | Max projected OBB AABB extent in pixels (SSE proxy).                 |

## Invariants

- Horizon test is geographic; frustum/near use the OBB (height-padded when unmeshed and pad is on; mesh-fitted when a mesh has been published), except coarse cells (span > 20 deg) and the underfoot tile, which stay visible after horizon so the quadtree can split. Frustum does not require surface-sample NDC overlap: those samples miss horizon tiles at orbit and left holes that popped as the camera moved.
- Imagery SSE uses the **horizontal** footprint (`half.x` / `half.y` and the east/north rectangle at sea-level or mean terrain, not the raised OBB center). Geometric distance is to that rectangle (min 1 m), not `max(ellipsoid altitude, distance_to_obb)`. Projected extent may raise SSE when all four corners are in front with sane NDC.
- `tile_obb_sse_pixels` (full eight-corner AABB) is not used by `select_tiles`.

## Related

| Doc                                    | Notes                                                                              |
| -------------------------------------- | ---------------------------------------------------------------------------------- |
| [tile_selector.md](tile_selector.md)   | Cull and SSE caller                                                                |
| [globe_renderer.md](globe_renderer.md) | Pad, Elevation atlas prefetch, pins for unmeshed heights                           |
| [tile_cache.md](tile_cache.md)         | `peek_elevation_height_range` / `elevation_uv_height_range`                        |
| [geo.md](geo.md)                       | Sphere / ECEF helpers                                                              |

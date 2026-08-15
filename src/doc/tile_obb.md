# `globe` tile OBBs and culls

Developer reference for oriented boxes and visibility tests for Web Mercator tiles on the sphere. Used by the tile selector for horizon/frustum culling and imagery SSE. API: [`tile_obb.h`](../tile_obb.h), [`tile_obb.cpp`](../tile_obb.cpp).

Maintainers: update this file when OBB construction or cull/SSE math change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## `Tile_obb`

| Field     | Meaning                                |
| --------- | -------------------------------------- |
| `center`  | ECEF center                            |
| `axis[3]` | Unit ENU axes at tile center (E, N, U) |
| `half`    | Half-extents along those axes          |
| `corners` | Eight ECEF corners                     |

`make_tile_obb(id)` fits the box from sea-level surface samples, then expands the up axis to `c_terrain_height_min_m` .. `c_terrain_height_max_m` so elevated meshes stay inside cull and near/far boxes. Results are memoized per `Tile_id` (cleared if the cache grows past 16384 entries).

## Visibility

| Function                  | Role                                                                 |
| ------------------------- | -------------------------------------------------------------------- |
| `tile_horizon_visible`    | Lon/lat rectangle intersect visible spherical cap around eye nadir (~0.05 rad pad). Uses the geographic rect, not OBB corners, so coarse tiles are not over-culled. |
| `tile_frustum_visible`    | Broadphase: OBB vs frustum side planes. Narrowphase: sea-level surface samples must overlap the NDC viewport (rejects fat OBBs that poke the frustum while the surface is off-screen). Close-up shortcut when the eye is near/under the tile. Elevated meshes rely on the OBB height pad plus that shortcut. |
| `project_tile_obb_screen` | Project corners; axis-aligned screen bounds (y down). False if all behind near. |
| `tile_obb_sse_pixels`     | Max projected OBB AABB extent in pixels (SSE proxy).                 |

## Invariants

- Horizon test is geographic; frustum/SSE use the OBB.
- Narrowphase still projects **sea-level** surface samples; the height pad keeps mountains inside the broadphase box.
- Imagery SSE uses geometric meters-per-texel with distance `max(altitude, distance_to_obb)` so a camera inside the ~9 km up pad does not see dist = 0. Projected horizontal extent is optional and ignored when NDC is wild.

## Related

- [tile_selector.md](tile_selector.md)
- [globe_renderer.md](globe_renderer.md) -- near/far from OBB corners; optional OBB debug draw
- [geo.md](geo.md)

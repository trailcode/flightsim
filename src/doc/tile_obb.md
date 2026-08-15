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

`make_tile_obb(id)` / `set_tile_obb_from_mesh(id, mesh)` -- sea-level box until a mesh is published, then an ENU box around that mesh's vertices so debug draw, frustum cull, near/far, and SSE see the real terrain thickness. Sea-level entries may be dropped when the cache exceeds 16384; mesh-fitted boxes are kept until that cap is all mesh entries.

## Visibility

| Function                    | Role                                                                 |
| --------------------------- | -------------------------------------------------------------------- |
| `tile_horizon_visible`      | Lon/lat rectangle intersect visible spherical cap around eye nadir (~0.05 rad pad). Uses the geographic rect, not OBB corners, so coarse tiles are not over-culled. |
| `tile_frustum_visible`      | Broadphase: OBB vs frustum side planes. Narrowphase: sea-level surface samples must overlap the NDC viewport (rejects fat OBBs that poke the frustum while the surface is off-screen). Close-up shortcut when the eye is near/under the tile. Elevated meshes rely on the mesh-fitted OBB plus that shortcut. |
| `project_tile_obb_screen`   | Project corners; axis-aligned screen bounds (y down). False if all behind near. |
| `tile_obb_closest_point`    | Closest point on the box to a query (the query when inside).         |
| `tile_obb_view_depth_range` | Min/max signed depth along a unit look direction (near-plane support). |
| `tile_obb_sse_pixels`       | Max projected OBB AABB extent in pixels (SSE proxy).                 |

## Invariants

- Horizon test is geographic; frustum/SSE use the OBB (`make_tile_obb`, mesh-fitted when a mesh has been published).
- Narrowphase still projects **sea-level** surface samples; the mesh-fitted up-extent keeps mountains inside the broadphase box.
- Imagery SSE uses geometric meters-per-texel with distance `max(altitude, distance_to_obb)` so a camera inside a tall mesh box does not see dist = 0. Projected horizontal extent is optional and ignored when NDC is wild.

## Related

- [tile_selector.md](tile_selector.md)
- [globe_renderer.md](globe_renderer.md) -- near/far from OBB support along the look direction + corners; optional OBB debug draw
- [geo.md](geo.md)

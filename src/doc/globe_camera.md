# `camera::Globe_camera`

Developer reference for the double-precision ECEF camera (eye, target, up on the sphere Earth model). Public headers: [`globe_camera.h`](../globe_camera.h), [`globe_camera.cpp`](../globe_camera.cpp).

Maintainers: update this file when interaction, picking, or projection contracts change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## State

| Member       | Meaning                                  |
| ------------ | ---------------------------------------- |
| `m_eye`      | Camera position (ECEF meters)            |
| `m_target`   | Look-at point (ECEF; often near surface) |
| `m_up`       | Up vector (orthonormalized after moves)  |
| `m_fovy_rad` | Fixed FOV (~45 deg)                      |

Constants: `c_default_fovy_rad`, `c_min_camera_altitude_m` (3 m above sea level). Eye is clamped outside the sphere (`clamp_eye_outside_globe_`). RMB tilt uses `Globe_renderer::pick_terrain` (elevated meshes) with sea-level sphere fallback. A yellow Phong-shaded 10px sphere marks that pivot while tilting. Zoom/arcball still pick the sea-level sphere.

## Matrices

- `view_matrix()` -- look-at from eye/target/up.
- `projection_matrix(aspect)` -- altitude-heuristic near/far (picking and before tiles exist).
- `projection_matrix(aspect, near_m, far_m)` -- explicit planes (globe renderer tightens these from the tile set, and caps near by altitude so close-up views are not clipped by height-padded OBBs).

## Interaction

| Input    | API                                     | Behavior                                                                                      |
| -------- | --------------------------------------- | --------------------------------------------------------------------------------------------- |
| LMB drag | `arcball`                               | Rotate about Earth center                                                                     |
| RMB drag | `begin_tilt` / `tilt_drag` / `end_tilt` | Pick surface; vertical = tilt about screen R->L; horizontal = spin about center->pick         |
| Scroll   | `zoom`                                  | Scale about globe point under cursor (fallback: along eye->target)                            |
| MMB drag | `begin_zoom` / `zoom_drag` / `end_zoom` | Same pivot idea; amount from distance to press point                                          |

Picking: RMB tilt: host `world_ray` -> `pick_terrain` on drawn GPU meshes, else `pick_sea_level`, then `begin_tilt_at`. Zoom/arcball stay on the sea-level sphere (`begin_tilt` / `zoom` camera-only paths).

Helpers for UI/stats: `range()` (approx altitude), `tilt_deg()`, `eye_lat` / `eye_lon`, `look_at_lat` / `look_at_lon`.

## Related

- [main.md](main.md) -- who calls the input APIs
- [geo.md](geo.md) -- ECEF / geodetic helpers
- [globe_renderer.md](globe_renderer.md) -- consumes view; supplies near/far for draw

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

Constants: `c_default_fovy_rad`, `c_min_camera_altitude_m` (3 m above sea level). Eye is clamped outside the sphere (`clamp_eye_outside_globe_`). LMB pan, RMB/pad tilt, and zoom pick elevated meshes at gesture start (`Globe_renderer::pick_terrain`) with sea-level sphere fallback. A yellow Phong-shaded 7px sphere marks the tilt or MMB-zoom pivot while that gesture is active.

## Matrices

- `view_matrix()` -- look-at from eye/target/up.
- `projection_matrix(aspect)` -- altitude-heuristic near/far (picking and before tiles exist).
- `projection_matrix(aspect, near_m, far_m)` -- explicit planes (globe renderer tightens these from the tile set, and caps near by altitude so close-up views are not clipped by height-padded OBBs).

## Interaction

| Input             | API                                            | Behavior                                                                   |
| ----------------- | ---------------------------------------------- | -------------------------------------------------------------------------- |
| LMB drag          | `begin_arcball_at` / `arcball` / `end_arcball` | Pick once; rotate about Earth center so the grab tracks the cursor         |
| Arrow keys (host) | `orbit_about_origin`                           | Optional **Arrow keys pan**; rate = 1/FPS * altitude * **Keyboard speed** (Shift = half) |
| WASD orbit (host) | `orbit_about_origin`                           | Same pan as arrows in **Orbit** (always on; not gated by **Arrow keys pan**)             |
| Z / X (host)      | `roll_about_radial`                            | Earth-center -> eye; FPS * **Keyboard speed** (90 deg/s at 1.0; Shift = half). No altitude scale. |
| FPV mouse (host)  | `look_fpv` / `roll_about_radial`               | Yaw/pitch about the eye; **Ctrl** + mouse X rolls about Earth-center -> eye |
| WASD FPV (host)   | `translate_fpv`                                | Fly along look / right; rate ~ altitude * **Keyboard speed** (Shift = 4x)                 |
| Gamepad (host)    | same APIs                                      | Native GLFW pad: L-stick analog pan/fly, LT multiplies stick 1-4x, R-stick look (FPV) or RMB tilt (Orbit; **LB**/Shift = camera-to-pick), **RT** analog zoom in (Orbit), D-pad = arrows |
| RMB drag          | `begin_tilt_at` / `tilt_drag` / `end_tilt`     | Pick once; vertical = tilt about screen R->L; horizontal = spin about pick. **Shift**: rotate about camera -> pick. |
| Scroll            | `zoom_about`                                   | Scale about mesh/sphere point under cursor (fallback: along eye->target)   |
| MMB drag          | `begin_zoom_at` / `zoom_drag` / `end_zoom`     | Same pivot; amount from distance to press point                            |

Picking (host `world_ray` -> `pick_terrain` on drawn GPU meshes, else `pick_sea_level`): at LMB press (`begin_arcball_at`), RMB press (`begin_tilt_at`), MMB press (`begin_zoom_at`), and each scroll tick (`zoom_about`). Camera-only `begin_tilt` / `begin_zoom` / `zoom` still use the sea-level sphere. LMB drag then intersects the grab-radius sphere (or a tangent plane if the eye is inside that sphere).

Helpers for UI/stats: `range()` (approx altitude), `tilt_deg()`, `eye_lat` / `eye_lon`, `look_at_lat` / `look_at_lon`. `set_pose(eye, target, up)` snaps the view (path replay); ends pan/tilt/zoom and clamps the eye outside the globe.

## Related

| Doc                                    | Notes                                              |
| -------------------------------------- | -------------------------------------------------- |
| [main.md](main.md)                     | Who calls the input APIs                           |
| [camera_path.md](camera_path.md)       | Record / replay                                    |
| [geo.md](geo.md)                       | ECEF / geodetic helpers                            |
| [globe_renderer.md](globe_renderer.md) | Consumes view; supplies near/far for draw          |
| [prefs_session.md](prefs_session.md)   | Persist eye/target/up on exit                      |

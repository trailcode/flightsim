# `globe::Globe_renderer`

Developer reference for streaming XYZ imagery onto sea-level ECEF tile meshes. Owns the HTTP imagery cache, GPU tile map, WGSL pipeline, and depth buffer. Public API: [`globe_renderer.h`](../globe_renderer.h), [`globe_renderer.cpp`](../globe_renderer.cpp).

Maintainers: update this file when update/draw, GPU tile lifetime, or near/far policy change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Responsibilities

| Concern      | Behavior                                                      |
| ------------ | ------------------------------------------------------------- |
| Selection    | Calls `select_tiles` each update (unless **Lock tile set**)   |
| Cache / HTTP | `tiles::Tile_cache` over `tiles::Http_client` (capacity 2048) |
| GPU tiles    | Per-id mesh, texture, UBO, bind group; evict when invisible   |
| Color        | `tile_texture_format_()` -- sRGB texture iff swapchain is sRGB |
| Near / far   | `compute_near_far_` from selected tile OBBs; else altitude heuristic |
| Debug        | Draw tile OBBs; lock frustum; faint Earth sphere while locked |

Stats (`Globe_stats`) feed the ImGui panel: LOD range, cull counts, cache, GPU tile count, near/far.

## `update(cam)`

1. `m_imagery.poll()` -- frame stamp + drain HTTP completions.
2. Build `Tile_select_params` (view-proj, viewport, LoD multiplier, `max_z` from current basemap).
3. `select_tiles` -> `m_visible` (or keep locked set).
4. For each visible id: `find_render_source` -> `rebuild_tile_` when missing / imagery changed / fallback upgraded.
5. `evict_invisible_`; `compute_near_far_`; `cancel_unneeded_downloads`.

## `rebuild_tile_`

1. `build_mesh_terrain(id, nullptr, m_mesh_res)` -- elevation off (`nullptr`); default `m_mesh_res = 32`.
2. Remap UVs if imagery is an ancestor fallback.
3. `decode_image_rgba` -> upload texture; placeholder if not ready.
4. Create/update vertex, index, uniform buffers and bind group. Positions stay relative to an ECEF tile origin for precision; draw uses a relative-to-eye view.

## `draw(pass, cam, aspect)`

Relative-to-eye look-at; optional ghost Earth sphere when **Lock tile set** is on (drawn first, very transparent); per-tile MVP in UBO; optional OBB / lock-frustum line overlays after the globe.

## Public knobs (from `main`)

`set_basemap_catalog` / `set_basemap`, `set_lod_multiplier`, `set_max_concurrent_downloads`, `set_debug_draw_obbs`, `set_lock_tile_set`, `clear_tiles`, `set_clear_color`.

## Related

- [tile_selector.md](tile_selector.md), [tile_obb.md](tile_obb.md)
- [tile_cache.md](tile_cache.md), [decoder_imagery.md](decoder_imagery.md), [mesh_terrain.md](mesh_terrain.md)
- [main.md](main.md)

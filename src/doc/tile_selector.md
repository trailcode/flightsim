# `globe::select_tiles`

Developer reference for quadtree LOD: start at coarse roots, cull, refine by imagery screen-space error until budget or max z. API: [`tile_selector.h`](../tile_selector.h), [`tile_selector.cpp`](../tile_selector.cpp).

Maintainers: update this file when selection policy, SSE, or fallbacks change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## API

| Symbol                        | Contents / result                                                                              |
| ----------------------------- | ---------------------------------------------------------------------------------------------- |
| `Tile_select_params`          | Camera, `view_proj`, viewport size, `min_z` / `max_z`, `maximum_sse`, `lod_multiplier`, `max_tiles` |
| `Tile_selector_stats`         | Level range, visited/culled/refined counts                                                     |
| `select_tiles(params, stats)` | `std::vector<geo::Tile_id>`                                                                    |

The renderer typically passes `maximum_sse = 1` (aim ~1 screen pixel per texel at `lod_multiplier = 1`) and caps `max_tiles` (e.g. 1024). Per-basemap `max_z` is applied by the renderer before calling.

## Algorithm

DFS (near-to-far children when refining):

| Step    | Action                                                                                         |
| ------- | ---------------------------------------------------------------------------------------------- |
| Horizon | `tile_horizon_visible` (lon/lat rect intersect spherical cap)                                  |
| Frustum | `tile_frustum_visible` (OBB + sea-level narrowphase)                                           |
| SSE     | If imagery error > `maximum_sse / lod_multiplier` and z < `max_z` and budget allows -> refine into four children; else **select** this tile |
| Budget  | If refining would exceed `max_tiles`, keep the parent instead of partial children              |

SSE combines a geometric meters-per-texel estimate with projected OBB extent / 256 ([tile_obb.md](tile_obb.md)).

## Empty selection fallback

If nothing survives (extreme zoom / aggressive cull), pick a look-at tile at an altitude-derived z so the globe never draws empty.

## Related

- [tile_obb.md](tile_obb.md) -- cull and SSE primitives
- [globe_renderer.md](globe_renderer.md) -- caller; LoD multiplier UI
- [globe_camera.md](globe_camera.md)

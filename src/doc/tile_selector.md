# `globe::select_tiles`

Developer reference for quadtree LOD: start at coarse roots, cull, refine by imagery screen-space error until budget or max z. API: [`tile_selector.h`](../tile_selector.h), [`tile_selector.cpp`](../tile_selector.cpp).

Maintainers: update this file when selection policy, SSE, or fallbacks change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## API

| Symbol                        | Contents / result                                                                                   |
| ----------------------------- | --------------------------------------------------------------------------------------------------- |
| `Tile_select_params`          | Camera, `view_proj`, viewport, `min_z` / `max_z`, `maximum_sse`, `lod_multiplier`, `max_tiles`      |
| `Tile_selector_stats`         | Level range, visited/culled/refined counts                                                          |
| `select_tiles(params, stats)` | `std::vector<geo::Tile_id>`                                                                         |

The renderer typically passes `maximum_sse = 1` (aim ~1 screen pixel per texel at `lod_multiplier = 1`) and caps `max_tiles` (e.g. 1024). Per-basemap `max_z` is applied by the renderer before calling.

## Algorithm

BFS (near-to-far among siblings when enqueueing children):

| Step    | Action                                                                                                                          |
| ------- | ------------------------------------------------------------------------------------------------------------------------------- |
| Horizon | `tile_horizon_visible` (lon/lat rect intersect spherical cap)                                                                   |
| Frustum | `tile_frustum_visible` (height-range OBB + surface samples at min/max height; OBB is mesh-fitted when a mesh exists) |
| SSE     | If imagery error > `maximum_sse / lod_multiplier` and z < `max_z` and four children fit in `max_tiles`, enqueue children; else **select** |
| Budget  | Split only when `selected + remaining work + 4 <= max_tiles`; otherwise keep the parent (no holes from a hard cap)              |

BFS so one nadir branch cannot consume the whole budget at `max_z` while the rest of the screen is dropped. DFS near-to-far did that at close-up.

SSE is geometric meters-per-texel using distance to the **horizontal** tile rectangle (east/north, at mean terrain height, or sea-level when the unmeshed box is still the Terrain3D fallback slab). That is not ellipsoid altitude: at Denver the ellipsoid height is ~1.8 km while AGL is a few hundred meters, and flooring by altitude made zoom-in pick coarser parents. Distance to a tall height-padded box is 0 when the eye is inside; using that (clamped to 1 m) made SSE explode and LOD jump to `max_z`. Projected horizontal extent / 256 may raise SSE when all four corners are in front with sane NDC ([tile_obb.md](tile_obb.md)).

## Empty selection fallback

If nothing survives (extreme zoom / aggressive cull), pick a look-at tile at an altitude-derived z so the globe never draws empty.

## Related

| Doc                                    | Notes                         |
| -------------------------------------- | ----------------------------- |
| [tile_obb.md](tile_obb.md)             | Cull and SSE primitives       |
| [globe_renderer.md](globe_renderer.md) | Caller; LoD multiplier UI     |
| [globe_camera.md](globe_camera.md)     | Eye / view                    |

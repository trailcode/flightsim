# `tiles::Tile_cache`

Developer reference for the CPU-side tile store: request imagery (and reserved elevation), keep Ready bytes, fall back to coarser ancestors, evict by frame stamp, cancel stale downloads. API: [`tile_cache.h`](../tile_cache.h), [`tile_cache.cpp`](../tile_cache.cpp).

Maintainers: update this file when cache keys, fallback, eviction, or basemap switch behavior change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Keys and status

- `Tile_key` -- `Tile_layer` (`Imagery` | `Elevation`) + `geo::Tile_id`
- `Tile_status` -- `Missing` -> `Loading` -> `Ready` | `Failed`
- `Tile_data` -- status, `last_used` stamp, `http_id`, `bytes`

## Render lookup

`find_render_source(key)`:

1. Always `request` the exact tile (start fetch if needed). `Failed` and `Loading` are not retried every frame.
2. If exact is Ready -> return it (`is_fallback = false`).
3. Else walk ancestors; first Ready ancestor wins with `geo::tile_uv_rect_in_ancestor` UVs (`is_fallback = true`).

Esri World Imagery often returns HTTP 200 with a gray JPEG ("Map data not yet available") where coverage stops. That payload is detected by `is_no_data_imagery` and stored as `Failed`, so this walk uses the previous zoom.

`try_get` returns Ready data only (may kick a fetch); used less often than `find_render_source` on the draw path.

## Frame stamp / eviction / cancel

- `poll()` increments `m_frame`, then drains `Http_client` completions.
- Successful use calls `touch_` -> `last_used = m_frame`.
- Over capacity -> evict oldest `last_used` first (Ready/Failed; Loading cancelled as needed).
- After the visible set is touched: `cancel_unneeded_downloads()` cancels Loading entries not used this frame.
- `Failed` stays failed until eviction, clear, or basemap switch (no per-frame refetch).

## Basemaps

`set_basemap_catalog` / `set_basemap(index)` -- switching drops **Imagery** entries only so provider tiles never mix. Elevation URL is hard-coded Esri WorldElevation3D (`elevation_url`); not selected by the ImGui combo.

`imagery_url` expands the current basemap template via `expand_tile_url`.

## Related

- [http_client.md](http_client.md), [basemap_config.md](basemap_config.md)
- [globe_renderer.md](globe_renderer.md) -- owner; capacity 2048
- [geo.md](geo.md) -- ancestor UV helpers
- [decoder_imagery.md](decoder_imagery.md) -- bytes -> RGBA at rebuild time; no-data JPEG detect

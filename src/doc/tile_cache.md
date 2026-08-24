# `tiles::Tile_cache`

Developer reference for the CPU-side tile store: request imagery and elevation, keep Ready bytes, fall back to coarser ancestors, evict by frame stamp, cancel stale downloads. Persistent bodies live in [`tile_store.md`](tile_store.md). API: [`tile_cache.h`](../tile_cache.h), [`tile_cache.cpp`](../tile_cache.cpp).

Maintainers: update this file when cache keys, fallback, eviction, or basemap switch behavior change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Keys and status

- `Tile_key` -- `Tile_layer` (`Imagery` | `Elevation`) + `geo::Tile_id`
- `Tile_status` -- `Missing` -> `Loading` -> `Ready` | `Failed`
- `Tile_data` -- status, `last_used`, `store_id`, `http_id`, `bytes`, `pin_count`; Elevation `decoded_elev` (shared_ptr) / pending / failed; Imagery `decoded_img` / pending / failed. Decode runs on `Job_cpu`.

## Render lookup

`find_render_source(key)`:

1. Always `request` the exact tile (start fetch if needed). `Failed` and `Loading` are not retried every frame.
2. If exact is Ready, `kick_decode_` (CPU worker). If **decoded** -> return it (`is_fallback = false`).
3. Else walk ancestors; first Ready **and decoded** ancestor wins with `geo::tile_uv_rect_in_ancestor` UVs (`is_fallback = true`). Undecoded Ready ancestors still get `kick_decode_` so they become usable on a later frame.

Esri World Imagery often returns HTTP 200 with a gray JPEG ("Map data not yet available") where coverage stops. That payload is detected by `is_no_data_imagery` and stored as `Failed`, so this walk uses the previous zoom.

`try_get` returns Ready data only (may kick a fetch); used less often than `find_render_source` on the draw path.

`peek_elevation_height_range(imagery_id, ...)` walks Elevation ancestors already in the map (no new HTTP). Ready-but-undecoded grids get `kick_decode_`. The first decoded ancestor with finite heights in `tile_uv_rect_in_ancestor` wins. `elevation_uv_height_range` is the grid scan (skips `no_data` / non-finite). The globe renderer uses this to pad unmeshed OBBs and pins those source keys for the frame.

## Frame stamp / eviction / cancel

- `poll()` increments `m_frame`, drains `Tile_store` then `Http_client` completions, then `Job_cpu::poll()`.
- `request` on a RAM miss starts a store `get` (status `Loading`) when **Disk cache** is on. A hit becomes Ready (and decode); a miss starts HTTP. HTTP 200 (not no-data) `put`s the body. When Disk cache is off, RAM misses go straight to HTTP and bodies are not written; existing store files stay. `on_store_` / `on_http_` ignore completions whose id does not match the current in-flight id (stale after cancel + re-request). A Loading entry with no store or HTTP id is treated as stalled and restarted. Native **Disk cache size** forwards to `Tile_store::set_max_bytes`.
- `begin_request_log` / `end_request_log` -- unique URLs from `request` (RAM hits included). Used by camera **Replay** to write [`tile_manifest.md`](tile_manifest.md).
- `start_disk_ensure(urls)` -- store `get` then HTTP `put` for missing bodies (no decode). **Load tiles** in the camera pane.
- Successful use calls `touch_` -> `last_used = m_frame`.
- `pin` / `unpin` -- refcount on an entry so LRU will not drop it (`pin` is a no-op if the key is not in the map).
- Over capacity -> evict oldest `last_used` first (Ready/Failed; Loading cancelled as needed). Entries with `pin_count > 0` are skipped, so a GPU-pinned Elevation grid stays while newer unpinned tiles are dropped instead. If every other entry is pinned or decode-pending, the newly inserted key is the victim and the map stays at capacity.
- After the visible set is touched: `cancel_unneeded_downloads()` cancels Loading entries not used this frame.
- `Failed` stays failed until eviction, clear, or basemap switch (no per-frame refetch).
- `clear()` drops RAM entries (disk kept). `clear_disk()` stops **Load tiles** ensure and `Tile_store::clear()`. ImGui **Clear tiles** is RAM/GPU only; **Clear cache** also wipes disk.
- Hit/miss tallies (Rasters = Imagery, Elevation): **RAM hit** when `request` finds a Ready tile not yet touched this frame; **RAM miss** when a new disk or HTTP fetch starts. **Disk hit/miss** from `on_store_` (skipped when Disk cache is off). Frame counters reset in `poll`. Session totals accumulate only while ImGui **Total** is on (`set_tally_totals_enabled`, default on); toggling resets them. ImGui **Clear hits** calls `clear_tally` (zeros frame and session counters without changing **Total**).

## Basemaps

`set_basemap_catalog` / `set_basemap(index)` -- switching drops **Imagery** entries only so provider tiles never mix. Elevation URL is hard-coded Esri WorldElevation3D (`elevation_url`); not selected by the ImGui combo. Service LODs stop at `c_elevation_max_z` (16). `elevation_request_id(imagery_id, lod_multiplier)` walks to that cap, then drops zoom levels when the Elevation LoD multiplier is below 1. `elevation_mesh_res` halves quads-per-edge for each dropped zoom (`c_elevation_mesh_res_at_match` = 16, min 4).

`imagery_url` expands the current basemap template via `expand_tile_url`.

## Related

| Doc                                          | Notes                                                      |
| -------------------------------------------- | ---------------------------------------------------------- |
| [http_client.md](http_client.md)             | GET                                                        |
| [tile_store.md](tile_store.md)               | Disk bodies                                                |
| [basemap_config.md](basemap_config.md)       | Catalog                                                    |
| [tile_manifest.md](tile_manifest.md)         | Replay URL log / disk ensure                               |
| [globe_renderer.md](globe_renderer.md)       | Owner; capacity 4096                                       |
| [geo.md](geo.md)                             | Ancestor UV helpers                                        |
| [job_cpu.md](job_cpu.md)                     | Decode off the render thread                               |
| [decoder_imagery.md](decoder_imagery.md)     | Bytes to RGBA on a CPU worker; no-data JPEG detect         |
| [lerc_decoder.md](lerc_decoder.md)           | Elevation bytes to height grid on a CPU worker             |

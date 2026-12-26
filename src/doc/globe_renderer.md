# `globe::Globe_renderer`

Developer reference for streaming XYZ imagery onto ECEF tile meshes with Esri Terrain3D elevation. Owns the HTTP tile cache (imagery + elevation), GPU tile map, WGSL pipeline, and depth buffer. Public API: [`globe_renderer.h`](../globe_renderer.h), [`globe_renderer.cpp`](../globe_renderer.cpp).

Maintainers: update this file when update/draw, GPU tile lifetime, or near/far policy change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Responsibilities

| Concern      | Behavior                                                                                          |
| ------------ | ------------------------------------------------------------------------------------------------- |
| Selection    | Calls `select_tiles` each update (unless **Lock tile set**)                                       |
| Cache / HTTP | `tiles::Tile_cache` over `tiles::Tile_store` + `tiles::Http_client` (RAM 4096; Imagery + Elevation) |
| GPU tiles    | Per-id mesh, texture, UBO, bind group; LRU keep-alive around the view (see below)                 |
| Color        | `tile_texture_format_()` -- sRGB texture iff swapchain is sRGB                                    |
| Near / far   | OBB depths; near capped by altitude; far includes horizon (must not clip the globe)               |
| Lighting     | **Sun offset** about Earth's axis relative to camera longitude; Lambert from smooth vertex normals (stitched across tile edges) |
| Sky          | NASA cubemap above the Karman fade (80-100 km); scattering sky / limb inside the 100 km shell     |
| Clouds       | Optional spherical shell (default 1-8 km): 2D coverage noise, beer-lambert + dual HG; second pass samples depth |
| Debug        | Draw tile OBBs; **Draw axes** (camera-Earth + Earth N-S); wireframe tile meshes; lock frustum; faint Earth sphere while locked |
| OSM buildings | Optional curated Simple 3D Buildings meshes ([buildings_osm.md](buildings_osm.md)); drawn after tiles, before atmosphere |

`evict_invisible_` runs after `build_draw_list_` and keeps `m_visible` plus `m_draw`. Cap is `max(128, visible*2)` up to 512 among the rest (LRU). `m_draw` comes from `gpu_draw_ids`: exact selected tiles (own imagery, and elevation when **Apply elevation** is on); ancestor meshes for holes with no exact children; exact descendant meshes while a coarser selected tile is still fallback-only or missing (zoom-out / rotate). A fallback parent suppresses its selected children so they do not overlap. Exact descendants of a non-exact selected tile are drawn on zoom-out; that selected tile (or a coarser ancestor) is hidden only when the descendants fully cover it (all four children, or an equivalent grandchild set). Partial leftover children sit on the parent so they do not leave holes. That descendant fill can exceed the selected-tile triangle count. When **Apply elevation** is on, a GPU tile still at sea level is treated as a hole when an ancestor mesh exists, so zoom-in keeps the parent terrain until elevation (exact or cache-fallback) is applied. When it is off, meshes are sea-level sphere grids (`build_mesh_terrain` with a null height tile) and Elevation HTTP is not requested. `max_gpu_uploads_per_frame` (default 16, ImGui **GPU uploads / frame**) is a shared budget per `update` for texture uploads, mesh-buffer applies, and stitch vertex writes. Missing tiles are rebuilt before upgrades; leftover work waits until the next frame.

Stats (`Globe_stats`) feed the ImGui **Stats**, **camera** (near/far), and **cache** panes: LOD range, cull counts, RAM/disk cache, Rasters/Elevation frame hit-miss (and totals when **Total** is on), GPU tile count, mesh res range, near/far.

## `update(cam)`

1. `m_imagery.poll()` -- frame stamp, HTTP completions, CPU decode `done` callbacks. Mesh and stitch `done` callbacks only enqueue results (no GPU yet).
2. If **Apply elevation**: `set_unmeshed_obb_height_pad` + prefetch a 3x3 Elevation atlas at z8 around the eye nadir (pins those keys). Else pad off (thin sea-level unmeshed boxes).
3. Build `Tile_select_params` (view-proj, viewport, LoD multiplier, `max_z` from current basemap).
4. `select_tiles` -> `m_visible` (or keep locked set). Unmeshed OBBs use ancestor elevation height range when decoded, else Terrain3D min/max.
5. Apply pending mesh uploads from `Job_cpu`, then for each visible id: `find_render_source` Imagery (and Elevation when **Apply elevation** is on; Ready **and decoded**) -> `rebuild_tile_` (missing first, then upgrades). Shared `max_gpu_uploads_per_frame` budget. Decode, mesh builds, wireframe indices, and neighbor normal stitch run on `Job_cpu`; this thread only creates GPU objects and `QueueWrite*`.
6. Poll again (WASM runs newly submitted mesh jobs on this thread), apply any further completed meshes, `queue_stitch_jobs_` / poll / apply stitch vertex uploads with remaining budget.
7. `build_draw_list_` (`gpu_draw_ids`, including descendant fill); `evict_invisible_` (LRU among tiles not in `m_visible` or `m_draw`, until the GPU map is at the cap); `compute_near_far_`; pin Elevation grids used for unmeshed OBB heights; `cancel_unneeded_downloads`.

## `rebuild_tile_`

1. `find_render_source` Imagery and Elevation (decoded payloads only; undecoded Ready tiles stay invisible to the renderer until a CPU worker finishes).
2. Elevation (skipped when **Apply elevation** is off): `Tile_data::decoded_elev` shared_ptr when present. Ancestor elevation uses `tile_uv_rect_in_ancestor` into the mesh job. The GPU tile `pin`s that Elevation cache key until it switches source or is released, so LRU cannot drop the grid children still need.
3. `submit_cpu_mesh_` -> `build_mesh_terrain` on a worker (elevation UV remap, intra-tile normals, wireframe line indices). If elevation is not decoded yet and a parent GPU mesh exists, skip the sea-level mesh -- `gpu_draw_ids` keeps the parent. Otherwise the tile is a hole until the worker result is applied under the GPU upload budget (`write_tile_mesh_`). Mesh UVs stay 0-1. `write_tile_mesh_` publishes a mesh-fitted OBB (`set_tile_obb_from_mesh`) so later `select_tiles` / debug draw / near-far use the real height range.
4. Imagery pixels: reuse this tile's texture; else **borrow** the ancestor GPU texture; else upload `decoded_img` (already decoded on a worker).
5. Bind group / UBO updates stay on the render thread.

## `draw(pass, cam, aspect)`

Relative-to-eye look-at; optional NASA sky cubemap (fullscreen triangle, depth write off) then optional ghost Earth sphere when **Lock tile set** is on (very transparent); `m_draw` (not raw `m_visible`) so ancestor GPU tiles fill holes until children exist, and so exact descendants stay on screen while a coarser selected tile still has only fallback imagery or a sea-level mesh (the parent stays until those descendants fully cover it); per-tile MVP and imagery UV rect (`tile_uv_rect_in_ancestor` vs `imagery_source`) in the UBO so ancestor textures line up the frame the texture is bound; **Wireframe tiles** swaps the triangle pipeline for a line-list grid; optional OSM 3D landmarks ([buildings_osm.md](buildings_osm.md)) when **Show OSM buildings** is on; optional Karman-shell atmosphere (fullscreen raymarch, blended, depth test vs tiles); optional OBB / lock-frustum line overlays after the globe; optional **Draw axes** (orange camera-to-Earth, blue Earth north-south) without depth test; while RMB/pad tilt or MMB zoom has a grab pivot, a yellow Phong-shaded pick marker (7px screen-space radius, depth-tested) at that point.

Depth is `Depth32Float` with `RenderAttachment | TextureBinding` (`depth_attachment_format()`). `draw` does not sample it. When **Clouds** is on, `main` ends that pass and `draw_clouds` runs a second pass (load color, no depth attach) that `textureLoad`s the depth view, marches the cloud shell, and blends premultiplied `rgb = lightEnergy`, `a = 1 - T`. ImGui then runs in a later pass (load color + load depth) unless the offscreen path is on (**histogram** open or a non-identity RGB LUT), in which case globe/clouds target an offscreen color and `main` blits then draws ImGui ([hist_viewport.md](hist_viewport.md)).

## Public knobs (from `main`)

`set_basemap_catalog` / `set_basemap`, `set_lod_multiplier`, `set_apply_elevation`, `set_disk_cache_enabled`, `set_disk_cache_max_bytes`, `begin_request_log` / `end_request_log` / `start_disk_ensure`, `set_tally_totals_enabled`, `clear_tally`, `set_elevation_lod_multiplier`, `set_sun_offset_deg`, `set_sky_enabled`, `set_atm_enabled`, `set_clouds_enabled` / cloud base-top / coverage / density / steps / wind / scale, `set_osm_buildings_enabled` / `osm_landmarks`, `sky_space_factor`, `set_max_concurrent_downloads`, `set_max_gpu_uploads_per_frame`, `set_debug_draw_obbs`, `set_debug_draw_axes`, `set_debug_wireframe`, `set_lock_tile_set`, `clear_tiles`, `clear_cache`, `set_clear_color`.

**GPU uploads / frame** (default 16, range 1-64, **cache** pane): shared cap on GPU writes per `update` -- `rebuild_tile_` texture uploads, `write_tile_mesh_` buffer creates, and stitch vertex re-uploads. Lower steadies frame time; higher fills holes faster after pan/zoom.

**Apply elevation** (default on): Terrain3D heights on tile meshes. Off builds sphere meshes and does not fetch Elevation tiles.

**Disk cache** (default on, **cache** pane): SQLite / Cache Storage `get` before HTTP and `put` of successful bodies. Off uses RAM then HTTP only; existing store files are kept. **Disk cache size** (native, GB double, default 2, range 0.05-64) sets the SQLite LRU cap (`set_disk_cache_max_bytes`); lowering evicts oldest tiles. WASM keeps the origin quota. **Clear tiles** drops GPU/RAM (`clear_tiles`); **Clear cache** also wipes the store (`clear_cache`).

**Total** (default on, **cache** pane): accumulate Rasters/Elevation RAM and disk hit-miss until unchecked. Toggling resets the totals. **Clear hits** zeros frame and session counters without changing **Total**.

**Hide RAM** (default on, **cache** pane): hide RAM working-set and RAM hit/miss rows. Disk rows stay.

Cache pane knobs (**Total**, **Hide RAM**, **Disk cache**, **Disk cache size**, **Worker threads**, **GPU uploads / frame**) persist via [prefs_cache.md](prefs_cache.md).

**Elevation LoD multiplier** (default 0.5): elevation zoom **and mesh tessellation** relative to the imagery tile. `1.0` requests the same z (still capped at 16) with 16 quads per edge; `0.5` / `0.25` drop one / two zoom levels and halve / quarter the grid (min 4). Disabled in the UI while Apply elevation is off.

**Sun offset** (default 0 deg): directional light rotating about Earth's +Z, azimuth = camera ECEF longitude + offset. 0 deg keeps the sun behind the camera (same longitude). Terrain normals are area-weighted averages of connected triangles, including neighbor tiles and coarser parent fallbacks; they update when that set changes. The same direction drives the sky sun disk.

**Skybox** (default on): NASA cubemap under [`data/starmap/`](../../data/starmap/) fades in from 80 km to the FAI Karman line at 100 km. Missing faces leave black. Off leaves the pass clear color (black).

**Atmosphere** (default on): raymarched Karman shell (WGS84 mean radius + 100 km). Same idea as O'Neil (GPU Gems 2): camera inside the shell gets a scattering sky; camera outside gets the blue limb on rays that miss the planet. Density is `exp(-h / 8.5 km)`. The sun-offset light also shadows the night side. A mesh halo is not used -- from orbit the 100 km shell is thinner than a coarse sphere's facets.

**Clouds** (default off): see [clouds.md](clouds.md) (shell, lighting, **clouds** pane, credits). GPU-heavy; keep off or lower steps on WASM.

Credit: NASA/GSFC SVS; Gaia DR2 ESA/Gaia/DPAC. Source: https://svs.gsfc.nasa.gov/4851/

Tile OBBs start as sea-level footprints with ENU-Z padded by a height range (decoded ancestor Elevation, else Terrain3D -500..9000 m) while **Apply elevation** is on, then are refit to each GPU mesh on build/rebuild. Imagery SSE stays on the horizontal footprint. Near uses OBB support along the look direction, capped at `2%` of altitude (and never below 0.05 m) so a tilt does not clip a closer tile face. Coarse OBBs (span > 20 deg) and boxes that contain or straddle the eye are ignored for the near plane -- those would collapse near to centimeters (holes) or, if floored by ellipsoid altitude, clip every mesh. Far is at least the geometric horizon and the altitude-heuristic far so a tight cluster of mesh-fitted boxes cannot clip the globe. Back-face cull is off so a camera under the mesh still draws.

## Related

| Doc                                                                 | Notes                                      |
| ------------------------------------------------------------------- | ------------------------------------------ |
| [tile_selector.md](tile_selector.md) / [tile_obb.md](tile_obb.md)   | LOD cull and SSE                           |
| [tile_cache.md](tile_cache.md)                                      | Imagery + elevation streaming              |
| [tile_manifest.md](tile_manifest.md)                                | Replay URL log / disk ensure               |
| [decoder_imagery.md](decoder_imagery.md)                            | JPEG/PNG decode                            |
| [mesh_terrain.md](mesh_terrain.md)                                  | ECEF mesh + stitch                         |
| [lerc_decoder.md](lerc_decoder.md)                                  | Elevation grids                            |
| [main.md](main.md)                                                  | Host pass split, ImGui                     |
| [hist_viewport.md](hist_viewport.md)                                | Viewport RGB histogram / display-stretch LUT |
| [clouds.md](clouds.md)                                              | Cloud shell, **clouds** pane, credits      |
| [plans/atmosphere.md](plans/atmosphere.md)                          | Karman shell next pass                     |
| [plans/clouds.md](plans/clouds.md)                                  | Cloud shell next pass                      |

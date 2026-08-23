# Plan: Frame-time and streaming optimizations

Open list after moving JPEG/LERC decode, terrain mesh builds, wireframe line indices, and neighbor normal stitch onto `Job_cpu`. GPU creates/uploads still run on the render thread under `max_gpu_uploads_per_frame`. Current behavior: [globe_renderer.md](../globe_renderer.md), [job_cpu.md](../job_cpu.md), [architecture.md](../architecture.md).

## Goal

Cut remaining pan/zoom hitches and steady-state CPU/GPU cost without changing LOD, streaming correctness, or moving WebGPU off the render thread.

WebGPU `GPUDevice` / `GPUQueue` stay on the poll/render thread (native and WASM). Workers keep preparing CPU payloads; this thread only creates resources and `QueueWrite*`.

## Already landed

| Work                                                         | Where                                                                |
| ------------------------------------------------------------ | -------------------------------------------------------------------- |
| JPEG / LERC decode on `Job_cpu`                              | [tile_cache.md](../tile_cache.md)                                    |
| `build_mesh_terrain` + line indices on `Job_cpu`             | [mesh_terrain.md](../mesh_terrain.md), `submit_cpu_mesh_`            |
| Neighbor `apply_smooth_normals` on `Job_cpu`                 | `queue_stitch_jobs_` / `submit_cpu_stitch_`                          |
| Shared GPU-upload budget (textures, meshes, stitch vertices) | ImGui **GPU uploads / frame**, `m_max_gpu_uploads_per_frame`         |
| No same-frame 4-quad placeholder on the render thread        | `rebuild_tile_`; ancestor GPU meshes cover holes                     |

## Highest impact

Order is a suggestion; 1-3 are the next pass if picking a chunk.

### 1. Batch tile uniforms (every frame, every draw)

Every drawn tile does `wgpuQueueWriteBuffer` of its MVP / sun / UV UBO **inside** the render pass (`Globe_renderer::draw`). Hundreds of queue writes per frame even when nothing streamed.

Do one of:

- A storage or uniform array written once before `BeginRenderPass`, indexed per draw.
- A ring buffer with dynamic offsets (one `WriteBuffer`, `SetBindGroup` with offset).

Do not keep per-tile `WriteBuffer` during the pass.

### 2. Reuse mesh GPU buffers

`write_tile_mesh_` always `Release` + `CreateBuffer` for vertices, indices, and line indices, then writes. If the byte size is unchanged, keep the buffers and only `WriteBuffer`. `CreateBuffer` is a large part of the remaining hitch after the Job_cpu move.

### 3. Drop CPU pixels after they are on the GPU

Each Ready imagery tile keeps JPEG `bytes` **and** decoded RGBA (`256x256x4`). After `WriteTexture`, `decoded_img` is unused until a rebuild; JPEG is already in the disk store when **Disk cache** is on. `kick_decode_` also copies `d.bytes` into the worker.

Free RGBA after a successful GPU upload. Free JPEG after decode when the body is already on disk (or can be re-fetched). Biggest RAM win; less allocator traffic on pan.

### 4. Copy less for stitch jobs

`submit_cpu_stitch_` copies `cpu_mesh` plus every neighbor, including indices and line indices that stitch never touches. Copy vertices (and `tile_id` / `mesh_res` / origin) only, or share meshes with `shared_ptr` so workers do not memcpy topology.

### 5. Do not look up render sources twice

`update()` calls `find_render_source` for imagery and elevation on every visible id, then `rebuild_tile_` walks ancestors, `request`, and `kick_decode_` again. Pass the sources already found into rebuild.

## Medium (steady-state CPU)

### 6. Skip `select_tiles` when the view is unchanged

Selection is a BFS with horizon, frustum, SSE, and extra `make_tile_obb` calls for child ordering. If eye / view-proj / LoD / elevation flags are unchanged, keep `m_visible`. **Lock tile set** already skips selection but still re-walks the cache for every visible tile.

### 7. Cache elevation min/max at decode time

`elevation_uv_height_range` scans the height grid when padding unmeshed OBBs. Store min/max on `Elevation_tile` so `peek_elevation_height_range` is O(1) after decode.

### 8. Prioritize `Job_cpu` work

Decode, mesh, and stitch share one queue (default 4 workers). A pan can enqueue a stitch job per visible tile and delay JPEG/LERC. Prefer decode > mesh > stitch, or two queues.

On WASM, `poll()` still runs at most 4 jobs on the UI thread, so this matters more there.

### 9. Do not rescan the RAM cache for stats every frame

`Tile_cache::stats()` walks up to 4096 entries to count Ready/Loading/Failed and sum `ready_bytes` for the cache pane. Keep running counters; query store totals when the pane is open.

### 10. Wireframe indices only when needed

Line lists are generated for every mesh and uploaded even when **Wireframe tiles** is off. Build and upload them only when that mode is on (or on first toggle).

## Smaller / situational

| Item                         | Why it matters                                                                                               |
| ---------------------------- | ------------------------------------------------------------------------------------------------------------ |
| Ray pick                     | Gesture start tests every triangle on `m_draw` with no OBB reject. Spikes on high `mesh_res` + many tiles.   |
| Atmosphere                   | Fullscreen 8x4 raymarch every frame (`c_atm_shader_wgsl`). GPU-bound when on; LUT is in [atmosphere.md](atmosphere.md). |
| Clouds                       | Fullscreen nested march when **Clouds** is on (default 16x4). Half-res is in [clouds.md](clouds.md).                 |
| `cancel_unneeded_downloads`  | Linear scan of the RAM map every frame. Fine at 4096; could track Loading keys instead.                      |
| `compute_near_far_`          | `make_tile_obb` again for every visible tile (usually a cache hit). Could reuse selection OBBs.              |
| Draw-call count              | One bind group + draw per tile. Instancing or a mega-mesh is a larger refactor; UBO batching (item 1) first. |

## Dead weight (not frame time)

- Unused triangle `Renderer` in `renderer.cpp` still links into `flightsim_lib`.
- `Sky_theme` setters unused after the atmosphere change; see [atmosphere.md](atmosphere.md).

## Suggested next pass

Do **1 + 2 + 3** together: batch tile uniforms, reuse mesh buffers, drop decoded RGBA after upload. Those hit frame time and memory without changing LOD or streaming behavior.

## Related

| Doc                                                                              | Notes                                 |
| -------------------------------------------------------------------------------- | ------------------------------------- |
| [globe_renderer.md](../globe_renderer.md)                                        | `update` / `draw` / GPU upload budget |
| [job_cpu.md](../job_cpu.md)                                                      | worker vs render-thread split         |
| [tile_cache.md](../tile_cache.md)                                                | `find_render_source`, decode, stats   |
| [mesh_terrain.md](../mesh_terrain.md)                                            | mesh + stitch                         |
| [tile_selector.md](../tile_selector.md) / [tile_obb.md](../tile_obb.md)          | selection cost                        |
| [atmosphere.md](atmosphere.md)                                                   | fullscreen raymarch / LUT             |
| [clouds.md](../clouds.md)                                                        | cloud shell / half-res follow-up      |

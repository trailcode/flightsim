# `tiles::Job_cpu`

Developer reference for off-render-thread CPU work: JPEG/LERC decode, terrain mesh builds, and neighbor normal stitch. Completions (`done`) always run on the thread that calls `poll()`. API: [`job_cpu.h`](../job_cpu.h), [`job_cpu.cpp`](../job_cpu.cpp).

Maintainers: update this file when the pool, epoch/cancel, or WASM fallback change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Why

WebGPU (and ImGui) stay on the render thread. Download workers used to return **bytes only**, so `Globe_renderer::update` decoded JPEG/LERC and built meshes there -- that is the pan/zoom hitch. JPEG/LERC decode, terrain mesh builds (including wireframe line indices), and neighbor normal stitch are pure CPU and run here instead. GPU buffer/texture **uploads** still happen in `update` on the render thread, under `max_gpu_uploads_per_frame`. Mesh and stitch `done` callbacks only enqueue; the renderer applies them when budget remains.

## Platforms

| Platform | `work` runs on                         | `done` / `poll`      |
| -------- | -------------------------------------- | -------------------- |
| Native   | `std::thread` pool (default 4 workers) | Caller of `poll()`   |
| WASM     | Same thread as `poll()`, up to 4 jobs  | Same (no pthreads)   |

WASM still uses Web Workers for **HTTP** only ([tile-download.md](../../agents/conventions/tile-download.md)). Putting C++ decode in those JS fetch workers would require a second wasm instance per worker.

## API

| Method         | Role                                              |
| -------------- | ------------------------------------------------- |
| `submit(w, d)` | Queue `w` then `d`                                |
| `poll()`       | Run due `done` callbacks (native: after workers)  |
| `bump_epoch()` | Skip `done` for in-flight jobs (cache `clear()`)  |
| `shutdown()`   | Join workers; drop queued work                    |

## Related

| Doc                                    | Notes                                                     |
| -------------------------------------- | --------------------------------------------------------- |
| [tile_cache.md](tile_cache.md)         | JPEG/LERC `kick_decode_`                                  |
| [globe_renderer.md](globe_renderer.md) | Mesh `submit_cpu_mesh_` / stitch `submit_cpu_stitch_`     |
| [http_client.md](http_client.md)       | Separate pool for GET                                     |

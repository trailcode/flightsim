# `tiles::Job_cpu`

Developer reference for off-render-thread CPU work: JPEG/LERC decode and terrain mesh builds. Completions (`done`) always run on the thread that calls `poll()`. API: [`job_cpu.h`](../job_cpu.h), [`job_cpu.cpp`](../job_cpu.cpp).

Maintainers: update this file when the pool, epoch/cancel, or WASM fallback change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Why

WebGPU (and ImGui) stay on the render thread. Download workers used to return **bytes only**, so `Globe_renderer::update` decoded JPEG/LERC and built meshes there -- that is the pan/zoom hitch. Those two steps are pure CPU and run here instead. GPU buffer/texture **uploads** still happen in `done` / `update` on the render thread.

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

- [tile_cache.md](tile_cache.md) -- JPEG/LERC `kick_decode_`
- [globe_renderer.md](globe_renderer.md) -- mesh `submit_cpu_mesh_`
- [http_client.md](http_client.md) -- separate pool for GET

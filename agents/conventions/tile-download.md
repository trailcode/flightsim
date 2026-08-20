# Tile download concurrency

HTTP tile fetches use a fixed-size pool:

| Platform | Backend                                      |
| -------- | -------------------------------------------- |
| Native   | `std::thread` pool + WinHTTP                 |
| WASM     | Web Workers + `fetch` (**not** pthreads)     |

Pool size: `c_default_concurrent_tile_downloads` (bounds `c_min` / `c_max`) in [`src/config_download.h`](../../src/config_download.h). The ImGui **Worker threads** slider changes it at runtime via `Http_client::set_max_concurrent_downloads`.

Completions are always delivered on the thread that calls `Http_client::poll()` (the main/render thread). Do GPU / ImGui work only there.

JPEG/LERC decode and terrain mesh builds use a separate [`Job_cpu`](../../src/doc/job_cpu.md) pool (native threads; WASM runs a few jobs during `poll`). Same rule: `done` callbacks run on the render thread, which is the only place that touches WebGPU.

Persistent tile bodies (after a RAM miss) are served by [`Tile_store`](../../src/doc/tile_store.md) (native SQLite / WASM Cache Storage) before HTTP. Native SQLite dequeues `get` before `put` so writeback does not stall lookups.

**Cancel:** `Tile_cache` marks downloads for tiles no longer touched this frame (`cancel_unneeded_downloads`). Store lookups and HTTP are both cancelled. When the pool pulls a work item, `Http_client` skips the fetch if that request was `cancel`ed (queued jobs never hit the network; in-flight results are discarded).

# Tile download concurrency

HTTP tile fetches use a fixed-size pool:

| Platform | Backend                                      |
| -------- | -------------------------------------------- |
| Native   | `std::thread` pool + WinHTTP                 |
| WASM     | Web Workers + `fetch` (**not** pthreads)     |

Pool size: `tiles::c_max_concurrent_tile_downloads` in [`src/tiles/config_download.h`](../../src/tiles/config_download.h).

Completions are always delivered on the thread that calls `Http_client::poll()` (the main/render thread). Do GPU / ImGui work only there.

**Cancel:** `Tile_cache` marks downloads for tiles no longer touched this frame (`cancel_unneeded_downloads`). When the pool pulls a work item, `Http_client` skips the fetch if that request was `cancel`ed (queued jobs never hit the network; in-flight results are discarded).

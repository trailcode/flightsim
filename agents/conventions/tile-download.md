# Tile download concurrency

HTTP tile fetches use a fixed-size pool:

| Platform | Backend                                      |
| -------- | -------------------------------------------- |
| Native   | `std::thread` pool + WinHTTP                 |
| WASM     | Web Workers + `fetch` (**not** pthreads)     |

Pool size: `tiles::c_max_concurrent_tile_downloads` in [`src/tiles/config_download.h`](../../src/tiles/config_download.h).

Completions are always delivered on the thread that calls `Http_client::poll()` (the main/render thread). Do GPU / ImGui work only there.

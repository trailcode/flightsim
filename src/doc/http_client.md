# `tiles::Http_client`

Developer reference for async HTTP GET with a resizable concurrency pool. Completions are always delivered on the thread that calls `poll()` (the main/render thread). API: [`http_client.h`](../http_client.h), [`http_client.cpp`](../http_client.cpp).

Maintainers: update this file when the async model, cancel rules, or platform backends change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## API

| Method                            | Role                                           |
| --------------------------------- | ---------------------------------------------- |
| `get(url, cb)`                    | Queue a GET; returns opaque `request_id`       |
| `cancel(id)`                      | Mark queued/in-flight work cancelled           |
| `poll()`                          | Drain completed callbacks on the caller thread |
| `shutdown()`                      | Stop workers; reject further work              |
| `set_max_concurrent_downloads(n)` | Resize the pool (clamped; see config_download) |
| `max_concurrent_downloads()`      | Current pool size                              |

`Http_response` -- `status`, `body`, `error`, `request_id`. Cancelled work completes with `error == "cancelled"` (and is ignored by the cache when appropriate).

## Platforms

| Platform | Backend                                                          |
| -------- | ---------------------------------------------------------------- |
| Native   | `std::thread` pool + WinHTTP (`User-Agent: flightsim/1.0`)       |
| WASM     | Web Workers + `fetch` (page `Referer`; **no** custom UA)         |

Pool size: [config_download.md](config_download.md) (default 8; ImGui **Worker threads** slider). WASM must not use pthreads for this path.

## Cancel semantics

1. `cancel(id)` records the id.
2. When a worker dequeues that id, the download is **skipped** (never hits the network).
3. If already in flight, the result is discarded on completion.

`Tile_cache::cancel_unneeded_downloads` drives this after each frame's working set is touched.

## Related

| Doc                                                                              | Notes        |
| -------------------------------------------------------------------------------- | ------------ |
| [config_download.md](config_download.md)                                         | Limits       |
| [tile_cache.md](tile_cache.md)                                                   | Caller       |
| [agents/conventions/tile-download.md](../../agents/conventions/tile-download.md) | Concurrency  |

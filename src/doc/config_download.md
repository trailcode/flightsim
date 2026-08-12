# `tiles::c_max_concurrent_tile_downloads`

Developer reference for the HTTP tile fetch concurrency knob. Header: [`config_download.h`](../config_download.h).

```cpp
constexpr unsigned c_max_concurrent_tile_downloads = 8;
```

Maintainers: update this file when the constant or its consumers change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

Used as:

- Native: size of the `Http_client` `std::thread` pool
- WASM: number of Web Worker fetch slots

Completions always run on the thread that calls `Http_client::poll()` (render thread). Do not touch WebGPU or ImGui from workers.

Broader download/cancel rules: [agents/conventions/tile-download.md](../../agents/conventions/tile-download.md).

## Related

- [http_client.md](http_client.md)
- [tile_cache.md](tile_cache.md)

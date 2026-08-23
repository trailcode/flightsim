# `tiles` concurrent tile downloads

Developer reference for the HTTP tile fetch concurrency knobs. Header: [`config_download.h`](../config_download.h).

```cpp
constexpr unsigned c_default_concurrent_tile_downloads = 8;
constexpr unsigned c_min_concurrent_tile_downloads     = 1;
constexpr unsigned c_max_concurrent_tile_downloads     = 32;
```

Maintainers: update this file when the constants or their consumers change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

`Http_client` starts at the default. The ImGui **Worker threads** slider calls `set_max_concurrent_downloads`, clamped to `[min, max]`. The value is persisted with other **cache** pane knobs ([prefs_cache.md](prefs_cache.md)).

Used as:

- Native: size of the `Http_client` `std::thread` pool (extra threads park when the count drops)
- WASM: number of Web Worker fetch slots (idle extras terminate; in-flight extras finish then retire)

Completions always run on the thread that calls `Http_client::poll()` (render thread). Do not touch WebGPU or ImGui from workers.

Broader download/cancel rules: [agents/conventions/tile-download.md](../../agents/conventions/tile-download.md).

## Related

| Doc                              | Notes   |
| -------------------------------- | ------- |
| [http_client.md](http_client.md) | Pool    |
| [tile_cache.md](tile_cache.md)   | Workers |
| [main.md](main.md)               | UI      |

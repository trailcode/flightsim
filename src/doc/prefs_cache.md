# `tiles::Cache_prefs`

Developer reference for the ImGui **cache** pane persist file. API: [`prefs_cache.h`](../prefs_cache.h), [`prefs_cache.cpp`](../prefs_cache.cpp).

Maintainers: update this file when keys, defaults, or storage paths change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md). Host wiring: [main.md](main.md).

## Stores

| Key           | Cache pane              | Default |
| ------------- | ----------------------- | ------- |
| `totals`      | **Total**               | on      |
| `hide_ram`    | **Hide RAM**            | on      |
| `disk`        | **Disk cache**          | on      |
| `disk_gb`     | **Disk cache size**     | 2 GB    |
| `workers`     | **Worker threads**      | 8       |
| `gpu_uploads` | **GPU uploads / frame** | 16      |

**Clear hits**, **Clear tiles**, and **Clear cache** are actions, not saved.

Native file: `%LOCALAPPDATA%\flightsim\cache_prefs.txt` (temp fallback). WASM: `localStorage` key `flightsim-cache-prefs`. Header `flightsim-cache-prefs 1`. Missing file uses defaults. `main` writes on checkbox/slider commit and on native shutdown.

## Related

| Doc                                          | Notes          |
| -------------------------------------------- | -------------- |
| [tile_cache.md](tile_cache.md)               | RAM / totals   |
| [tile_store.md](tile_store.md)               | Disk cap       |
| [config_download.md](config_download.md)     | Worker count   |
| [globe_renderer.md](globe_renderer.md)       | GPU uploads    |

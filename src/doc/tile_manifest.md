# `tiles::Tile_manifest`

Developer reference for the replay tile URL log and disk-cache prefetch. API: [`tile_manifest.h`](../tile_manifest.h), [`tile_manifest.cpp`](../tile_manifest.cpp). Recording and `start_disk_ensure` live on [`tile_cache.md`](tile_cache.md). Host UI: [`main.cpp`](../main.cpp) (**camera** pane).

Maintainers: update this file when the file format or default path change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## File

Header `flightsim-tile-manifest 1`, then one tile-body URL per line (`#` comments). Duplicates are dropped on load. Native default `%LOCALAPPDATA%\flightsim\camera_path_tiles.txt`. WASM Save downloads; **Load tiles** uses a file picker.

## Replay log

**Replay** calls `Tile_cache::begin_request_log`. Each `request` records its imagery or elevation URL (unique, insertion order), including RAM hits. When replay ends (Stop or last sample), `main` writes the file.

## Load tiles / disk ensure

**Load tiles** parses the file and `Tile_cache::start_disk_ensure`. Each URL: store `get`; on miss, HTTP GET; HTTP 200 bodies that are not Esri no-data JPEGs are `put` into the disk store. No RAM decode / GPU upload. In-flight work is capped at `max_concurrent_downloads`. Completions from a replaced/stopped run are ignored (`m_ensure_gen`).

## Related

| Doc                                  | Notes                           |
| ------------------------------------ | ------------------------------- |
| [camera_path.md](camera_path.md)     | Replay that produces the log    |
| [tile_cache.md](tile_cache.md)       | `request` / ensure              |
| [tile_store.md](tile_store.md)       | URL-keyed bodies                |
| [main.md](main.md)                   | ImGui buttons                   |

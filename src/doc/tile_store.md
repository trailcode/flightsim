# `tiles::Tile_store`

Developer reference for the persistent tile-body store (HTTP bytes keyed by URL). RAM working set stays in [`tile_cache.md`](tile_cache.md). API: [`tile_store.h`](../tile_store.h), [`tile_store.cpp`](../tile_store.cpp).

Maintainers: update this file when the native/WASM backend, keying, or quota policy change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Role

`Tile_cache::request` looks here on a RAM miss before HTTP when Disk cache is on. Successful HTTP 200 bodies (not Esri no-data JPEGs) are written through. Completions run on the thread that calls `poll()`. `Tile_cache::set_disk_cache_enabled(false)` skips `get`/`put` (store files are not deleted).

Native IO is a single SQLite thread. `get` is dequeued before unrelated `put`s so writeback does not stall visible-tile lookups. A `get` still applies any queued `put` for the same URL first. Pending puts are capped at `c_tile_store_max_queued_puts` (oldest dropped). Gets do not bump LRU (`last_used` is set on put). Byte/entry stats are maintained incrementally after each put, not with a full-table `SUM`. `set_max_bytes` clamps to `[c_tile_store_min_bytes, c_tile_store_cap_bytes]` and wakes the IO thread to evict down to the new cap. The ImGui **Disk cache size** field uses `tile_store_gb_to_bytes` (0.05-64 GB). `clear()` drops queued puts, cancels queued gets, and `DELETE`s the `tiles` table on the IO thread (no `VACUUM`); WASM deletes the `flightsim-tiles` Cache Storage. ImGui **Clear cache** calls this after dropping GPU/RAM tiles.

| Method              | Role                                                                 |
| ------------------- | -------------------------------------------------------------------- |
| `get(url,cb)`       | Async lookup; returns opaque id                                      |
| `put(url, body)`    | Fire-and-forget insert/replace                                       |
| `cancel(id)`        | Drop an in-flight `get` (`error == "cancelled"`)                     |
| `poll()`            | Drain `get` callbacks                                                |
| `clear()`           | Wipe all stored bodies; cancel queued gets                           |
| `set_max_bytes(n)`  | Native LRU cap (clamped); wakes IO to evict if over                  |
| `max_bytes()`       | Current cap (default `c_tile_store_max_bytes`)                       |
| `stats()`           | Entry count / byte total (native: SQLite; WASM: puts this session)   |

## Platforms

| Platform | Backend                                      | Location / quota                                                                                          |
| -------- | -------------------------------------------- | --------------------------------------------------------------------------------------------------------- |
| Native   | SQLite (single IO thread; gets before puts)  | `%LOCALAPPDATA%\flightsim\tiles.sqlite` (temp fallback). LRU evict at `set_max_bytes` (default `c_tile_store_max_bytes` / 2 GiB; ImGui **Disk cache size**). |
| WASM     | Cache Storage (`flightsim-tiles`)            | Origin quota; survives browser close (best-effort). Path argument ignored.                                |

Tests pass `":memory:"` so they do not touch the user DB.

## Related

| Doc                              | Notes        |
| -------------------------------- | ------------ |
| [tile_cache.md](tile_cache.md)   | RAM + fetch  |
| [http_client.md](http_client.md) | GET          |

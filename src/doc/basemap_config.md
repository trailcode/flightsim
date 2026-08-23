# `tiles` basemap config

Developer reference for the JSON catalog of selectable imagery providers. Elevation is not part of this list (fixed Esri URL in the cache helper).

| File                                               | Role                |
| -------------------------------------------------- | ------------------- |
| [`basemap_config.h`](../basemap_config.h)    | `Basemap_def`, API  |
| [`basemap_config.cpp`](../basemap_config.cpp)| Load / URL expand   |
| [`data/basemaps.json`](../../data/basemaps.json)   | Runtime catalog     |

Maintainers: update this file when the catalog schema or load fallback change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## `Basemap_def`

| Field             | Meaning                                   |
| ----------------- | ----------------------------------------- |
| `id`              | Stable key (e.g. `osm`)                   |
| `name`            | ImGui display name                        |
| `url_template`    | XYZ URL with `{z}` / `{x}` / `{y}`        |
| `attribution`     | UI attribution text                       |
| `attribution_url` | Optional link                             |
| `max_z`           | Provider native max zoom (caps selection) |

## API

- `load_basemap_config(path, out, error)` -- on failure leaves `out` untouched so callers can keep a built-in fallback.
- `expand_tile_url(template, z, x, y)` -- token substitution.

Parser is a small hand-rolled JSON reader for this schema only (root object with a `basemaps` array). Entries missing `id` or `url_template` are skipped.

## Runtime

- Native: file staged next to the executable.
- WASM: `--preload-file` into the virtual FS.
- `main` calls `load_basemaps_or_default_`; `Globe_renderer` / `Tile_cache` hold the catalog and current index. Switching basemap drops cached Imagery tiles.

## Related

| Doc                              | Notes     |
| -------------------------------- | --------- |
| [main.md](main.md)               | Catalog   |
| [tile_cache.md](tile_cache.md)   | URLs      |
| [http_client.md](http_client.md) | GET       |

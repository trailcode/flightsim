# `tiles` LERC elevation decode

Developer reference for decoding Esri LERC elevation tiles into a height grid. The globe renderer requests the Elevation cache layer, decodes Ready bytes here, and passes the grid into `build_mesh_terrain`. API: [`lerc_decoder.h`](../lerc_decoder.h), [`lerc_decoder.cpp`](../lerc_decoder.cpp).

Maintainers: update this file when LERC decode or elevation integration status change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## API

- `Elevation_tile` -- `heights_m`, `no_data` mask / value as defined in the header
- `decode_lerc_elevation(bytes, out, error)` -- Esri Lerc C API (`lerc_getBlobInfo`). Terrain3D tiles are F32 (`dataType` 6) and decode with `lerc_decode` into floats; other types use `lerc_decodeToDouble`.

FetchContent pulls Esri/lerc; CMake links it into the app.

## Status vs cache

`Tile_cache` stores Elevation bytes from Esri WorldElevation3D (`elevation_url`). Decode runs on `Job_cpu` into `Tile_data::decoded_elev` (shared_ptr, so mesh jobs can keep the grid if the cache entry is evicted). `find_render_source` only returns Elevation after that decode succeeds.

File naming note: convention prefers `decoder_lerc` over `lerc_decoder` for new renames ([file-naming.md](../../agents/conventions/file-naming.md)); this tree still uses `lerc_decoder.*`.

## Related

| Doc                                    | Notes                                                                |
| -------------------------------------- | -------------------------------------------------------------------- |
| [mesh_terrain.md](mesh_terrain.md)     | Sample heights                                                       |
| [tile_cache.md](tile_cache.md)         | Decode job                                                           |
| [globe_renderer.md](globe_renderer.md) | Owner                                                                |
| [tile_obb.md](tile_obb.md)             | Unmeshed OBB ENU-Z from elevation height range (Terrain3D fallback)  |

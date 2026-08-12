# `tiles` LERC elevation decode

Developer reference for decoding Esri LERC elevation tiles into a height grid. **Wired and linked, but not driving meshes yet** -- the globe still builds sea-level geometry (`build_mesh_terrain(..., nullptr, ...)`). API: [`lerc_decoder.h`](../lerc_decoder.h), [`lerc_decoder.cpp`](../lerc_decoder.cpp).

Maintainers: update this file when LERC decode or elevation integration status change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## API

- `Elevation_tile` -- `heights_m`, `no_data` mask / value as defined in the header
- `decode_lerc_elevation(bytes, out, error)` -- Esri Lerc C API (`lerc_getBlobInfo`, `lerc_decodeToDouble` / float fallback)

FetchContent pulls Esri/lerc; CMake links it into the app.

## Status vs cache

`Tile_cache` has an `Elevation` layer and a hard-coded Esri WorldElevation3D URL helper, but the renderer does not yet request elevation or pass decoded heights into `build_mesh_terrain`. Enabling terrain means: request/decode on the update path, then non-null `Elevation_tile` at mesh rebuild (and revisit OBB/narrowphase assumptions that currently assume sea level).

File naming note: convention prefers `decoder_lerc` over `lerc_decoder` for new renames ([file-naming.md](../../agents/conventions/file-naming.md)); this tree still uses `lerc_decoder.*`.

## Related

- [mesh_terrain.md](mesh_terrain.md)
- [tile_cache.md](tile_cache.md)
- [tile_obb.md](tile_obb.md) -- sea-level narrowphase today

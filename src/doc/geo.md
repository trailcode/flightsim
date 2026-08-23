# `geo` (constants / ecef / web_mercator)

Developer reference for sphere Earth math and Web Mercator tile identifiers. Everything higher up (camera, OBBs, meshes, URLs) builds on these types.

| File                                     | Role                                                             |
| ---------------------------------------- | ---------------------------------------------------------------- |
| [`constants.h`](../constants.h)          | Radii, pi helpers, Mercator extent / 256px, Terrain3D height range |
| [`ecef.h`](../ecef.h)                    | Geodetic <-> ECEF, ENU basis                                     |
| [`web_mercator.h`](../web_mercator.h)    | `Tile_id`, bounds, parent/UV helpers                             |

Maintainers: update this file when coordinate conventions or tile id math change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Model

- **Sphere**, not WGS84 ellipsoid. Radius = WGS84 mean (`c_earth_radius` ~ 6371008.8 m).
- Height is meters above that sphere surface. Tile OBBs fit the current mesh (sea-level until one is published).

## Geodetic / ECEF (`ecef.h`)

- `Geodetic` -- `lat_rad`, `lon_rad`, `height_m`
- `geodetic_to_ecef` / `ecef_to_geodetic`
- `geodetic_normal`, `enu_basis` (columns = East, North, Up in ECEF)
- `wrap_lon_rad`, `clamp_lat_rad`

## Tiles (`web_mercator.h`)

- `Tile_id` -- `z`, `y`, `x` (TMS/ArcGIS row from north); `Tile_id_hash`
- `Lon_lat_bounds` -- west/south/east/north radians
- `lon_lat_to_tile`, `tile_lon_lat_bounds`, `clamp_tile_id` (z 0-22)
- `parent_tile`, `tile_uv_rect_in_ancestor` -- ancestor fallback UVs for the cache
- `tile_uv_to_lon_lat`, `web_mercator_resolution` (meters/pixel at equator for 256px tiles)

Imagery and elevation URLs use XYZ with this Y convention. Meshes sample lon/lat through Mercator so textures line up with the sphere surface.

## Related

| Doc                                | Notes                                          |
| ---------------------------------- | ---------------------------------------------- |
| [globe_camera.md](globe_camera.md) | Eye ECEF                                       |
| [tile_obb.md](tile_obb.md)         | Tile boxes                                     |
| [tile_cache.md](tile_cache.md)     | UV remapping via `tile_uv_rect_in_ancestor`    |
| [mesh_terrain.md](mesh_terrain.md) | ECEF verts                                     |

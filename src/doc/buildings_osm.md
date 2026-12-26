# `globe::Osm_buildings`

Experimental curated OpenStreetMap Simple 3D Buildings on the ECEF globe. API: [`buildings_osm.h`](../buildings_osm.h), [`buildings_osm.cpp`](../buildings_osm.cpp). Hosted by [`Globe_renderer`](globe_renderer.md); UI pane **osm buildings** in [`main.cpp`](../main.cpp).

## Data

| Path | Role |
| ---- | ---- |
| [`data/osm_buildings/meshes.bin`](../../data/osm_buildings/meshes.bin) | Little-endian `GLBM` v1 pack (landmarks + ENU meshes) |
| [`data/osm_buildings/catalog.json`](../../data/osm_buildings/catalog.json) | Human-readable landmark list (regen metadata) |
| [`data/osm_buildings/README.md`](../../data/osm_buildings/README.md) | Attribution + regenerate steps |
| [`scripts/fetch_osm_buildings.py`](../../scripts/fetch_osm_buildings.py) | OSM map.json fetch + extrude + bake |

Attribution: (c) [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, ODbL.

Native copies `data/osm_buildings/` next to the exe; WASM preloads it at `/osm_buildings`.

## Runtime

1. `Globe_renderer::init` finds `meshes.bin`, `Osm_buildings::load` converts ENU verts to ECEF-local via `enu_basis`, then `gpu_init` uploads once.
2. **Show OSM buildings** (off by default) draws after terrain tiles, before atmosphere, with the same sun-offset Lambert model (vertex colours from OSM `building:colour` / defaults).
3. **Fly to landmark** calls `fly_to_pose` (Orbit-style eye on the geodetic normal at `view_alt_m`) and enables drawing.

Landmarks farther than ~250 km from the eye are skipped.

## Related

| Doc | Notes |
| --- | ----- |
| [globe_renderer.md](globe_renderer.md) | Draw order / sun |
| [geo.md](geo.md) | ENU / ECEF |
| [main.md](main.md) | **osm buildings** pane |

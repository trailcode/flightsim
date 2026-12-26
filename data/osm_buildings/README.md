# OSM 3D buildings (experimental)

Curated OpenStreetMap Simple 3D Buildings footprints (`building` / `building:part`) extruded for the globe viewer.

## Attribution

Map data (c) [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, [ODbL](https://opendatacommons.org/licenses/odbl/).

## Files

| File           | Role                                      |
| -------------- | ----------------------------------------- |
| `catalog.json` | Landmark list for the ImGui fly-to UI     |
| `meshes.bin`   | Packed ENU meshes (little-endian `GLBM`1) |
| `README.md`    | This file                                 |

## Regenerate

```bash
pip install shapely
python3 scripts/fetch_osm_buildings.py
```

Optional: reuse a previous OSM map.json cache directory:

```bash
python3 scripts/fetch_osm_buildings.py --from-cache /tmp/osm_fetch
```

## Landmarks

| Id | Name | OSM | Why |
| -- | ---- | --- | --- |
| `burj_khalifa` | Burj Khalifa | way/446646206 | Y-plan skyscraper with dozens of height-tagged setback parts. |
| `empire_state` | Empire State Building | way/34633854 | Art Deco tower with stepped parts up to the antenna. |
| `chrysler` | Chrysler Building | way/42500770 | Terraced crown with many building:part rings. |
| `one_wtc` | One World Trade Center | way/713565776 | Tapered glass tower with antenna and podium parts. |
| `willis_tower` | Willis Tower | way/380868216 | Bundled-tube setbacks with clear height tags. |
| `flatiron` | Flatiron Building | way/264768896 | Iconic triangular footprint reads clearly when extruded. |
| `sagrada_familia` | Sagrada Familia | relation/9194723 | Hundreds of part/spire polygons with distinct heights. |
| `eiffel_tower` | Eiffel Tower | way/5013364 | Lattice tower with staged platforms as building parts. |
| `louvre_pyramid` | Louvre Pyramid | way/375076234 | roof:shape=pyramidal glass landmark. |
| `gherkin` | 30 St Mary Axe | way/4959489 | Diagrid 'Gherkin' with stacked diameter parts. |
| `elizabeth_tower` | Elizabeth Tower | way/123557148 | Clock tower with height-tagged Gothic stages. |
| `reichstag` | Reichstag | relation/2201742 | Parliament massing plus glass dome parts. |
| `colosseum` | Colosseum | relation/1834818 | Elliptical amphitheatre multipolygon (sand-coloured). |
| `st_basils` | Saint Basil's Cathedral | relation/3030568 | Colourful onion-dome chapel parts on Red Square. |
| `taj_mahal` | Taj Mahal | way/375257537 | White marble mausoleum with dome and minaret parts. |
| `petronas` | Petronas Towers | way/279944536 | Twin towers with skybridge and tapering parts. |
| `shanghai_tower` | Shanghai Tower | way/165792123 | Twisting supertall with stacked height bands. |
| `tokyo_skytree` | Tokyo Skytree | way/288269147 | Lattice broadcast tower with observation decks. |
| `cn_tower` | CN Tower | way/32742038 | Concrete needle with pod and antenna parts. |
| `sydney_opera` | Sydney Opera House | relation/9596872 | Shell roofs and podium as distinct building parts. |


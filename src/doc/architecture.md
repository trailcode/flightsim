# Architecture (`arch`)

Developer overview of the ECEF globe viewer: how modules fit together, what runs each frame, and how imagery streams onto the sphere.

Maintainers: update this file when module boundaries or the frame/streaming pipeline change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Per-module notes live beside this file under `src/doc/`, named after the matching `src/` stem.

Elevation meshes sample Esri Terrain3D LERC heights (capped at z16, ancestor fallback) when **Apply elevation** is on; otherwise tile meshes are the WGS84 sphere. Native Windows is the primary target; Emscripten/WASM is supported via the same C++ sources.

## Big picture

```mermaid
flowchart TB
  subgraph host [Host / platform]
    GLFW[GLFW window]
    WGPU[WebGPU device + surface]
    ImGui[Dear ImGui]
  end

  main[main.cpp] --> GLFW
  main --> WGPU
  main --> ImGui
  main --> Cam[camera::Globe_camera]
  main --> Globe[globe::Globe_renderer]
  main --> Hist[hist::Viewport_hist]

  Globe --> Sel[globe::select_tiles]
  Globe --> Cache[tiles::Tile_cache]
  Globe --> Mesh[tiles::build_mesh_terrain]
  Globe --> GPU[GPU tiles + WGSL pipeline]

  Sel --> OBB[globe::Tile_obb / cull / SSE]
  Cache --> HTTP[tiles::Http_client]
  Cache --> Store[tiles::Tile_store]
  Cache --> BM[data/basemaps.json]
  HTTP --> Native[WinHTTP + thread pool]
  HTTP --> Wasm[Web Workers + fetch]
  Store --> Sqlite[SQLite native]
  Store --> Caches[Cache Storage WASM]
```

| Layer              | Role                                                          | Doc                                    |
| ------------------ | ------------------------------------------------------------- | -------------------------------------- |
| `main.cpp`         | Window, WebGPU init, input, ImGui, render pass                | [main.md](main.md)                     |
| `globe_camera.*`   | ECEF eye/target/up; arcball, tilt/spin, zoom, FPV look/fly    | [globe_camera.md](globe_camera.md)     |
| `geo` headers      | Sphere constants, geodetic<->ECEF, Web Mercator tiles         | [geo.md](geo.md)                       |
| `globe_renderer.*` | LOD selection, OBBs, streaming draw                           | [globe_renderer.md](globe_renderer.md) |
| tile / HTTP stack  | HTTP, cache, basemap, decode, mesh                            | see Module map below                   |
| `data/`            | Runtime basemap catalog (`basemaps.json`), NASA star cubemap (`starmap/`), OSM buildings (`osm_buildings/`) | [basemap_config.md](basemap_config.md), [globe_renderer.md](globe_renderer.md), [buildings_osm.md](buildings_osm.md) |

The older triangle `Renderer` in [`renderer.h`](../renderer.h) is unused by the globe path; the live renderer is `globe::Globe_renderer`.

## Module map

Doc filenames match `src/` stems (same idea as EzyCad `src/doc/`). Flat layout: all C++ under `src/` (plus `src/doc/`).

| Source                                          | Doc                                      |
| ----------------------------------------------- | ---------------------------------------- |
| [`main.cpp`](../main.cpp)                       | [main.md](main.md)                       |
| [`globe_camera.*`](../globe_camera.h)           | [globe_camera.md](globe_camera.md)       |
| [`camera_path.*`](../camera_path.h)             | [camera_path.md](camera_path.md)         |
| [`constants.h`](../constants.h) / [`ecef.h`](../ecef.h) / [`web_mercator.h`](../web_mercator.h) | [geo.md](geo.md) |
| [`globe_renderer.*`](../globe_renderer.h)       | [globe_renderer.md](globe_renderer.md), [clouds.md](clouds.md) |
| [`tile_selector.*`](../tile_selector.h)         | [tile_selector.md](tile_selector.md)     |
| [`tile_obb.*`](../tile_obb.h)                   | [tile_obb.md](tile_obb.md)               |
| [`basemap_config.*`](../basemap_config.h)       | [basemap_config.md](basemap_config.md)   |
| [`config_download.h`](../config_download.h)     | [config_download.md](config_download.md) |
| [`http_client.*`](../http_client.h)             | [http_client.md](http_client.md)         |
| [`tile_store.*`](../tile_store.h)               | [tile_store.md](tile_store.md)           |
| [`tile_cache.*`](../tile_cache.h)               | [tile_cache.md](tile_cache.md)           |
| [`tile_manifest.*`](../tile_manifest.h)         | [tile_manifest.md](tile_manifest.md)     |
| [`prefs_cache.*`](../prefs_cache.h)             | [prefs_cache.md](prefs_cache.md)         |
| [`prefs_ui.*`](../prefs_ui.h)                   | [prefs_ui.md](prefs_ui.md)               |
| [`prefs_session.*`](../prefs_session.h)         | [prefs_session.md](prefs_session.md)     |
| [`decoder_imagery.*`](../decoder_imagery.h)     | [decoder_imagery.md](decoder_imagery.md) |
| [`mesh_terrain.*`](../mesh_terrain.h)           | [mesh_terrain.md](mesh_terrain.md)       |
| [`lerc_decoder.*`](../lerc_decoder.h)           | [lerc_decoder.md](lerc_decoder.md)       |
| [`job_cpu.*`](../job_cpu.h)                     | [job_cpu.md](job_cpu.md)                 |
| [`hist_viewport.*`](../hist_viewport.h)         | [hist_viewport.md](hist_viewport.md)     |
| [`buildings_osm.*`](../buildings_osm.h)         | [buildings_osm.md](buildings_osm.md)     |

Namespaces (not folders): `camera`, `geo`, `globe`, `tiles`, `hist`, `ui`.

## Frame loop

Owned by [`main.cpp`](../main.cpp) (native `while` / Emscripten main-loop stub):

1. **Poll events** -- GLFW; ImGui NewFrame.
2. **Camera input** -- **Orbit**: LMB pan/arcball, RMB tilt/spin (Shift: rotate about camera to pick), scroll/MMB zoom; WASD pan (and optional arrows as LMB-direction pan); Z/X roll about Earth-center -> eye (pan rate: 1/FPS, altitude, **Keyboard speed**; Z/X: 1/FPS and speed only); mesh pick at gesture start (mouse skipped when ImGui wants the mouse). **FPV** (**Camera mode** in **flightsim**): click-to-capture mouse look (`look_fpv`), **Ctrl** + mouse X rolls about camera-to-Earth (`roll_about_radial`), WASD fly (`translate_fpv`, Shift = 4x), Z/X roll. Native GLFW gamepad (Xbox): L-stick analog pan or fly (deflection = speed), **LT** multiplies stick speed 1-4x, R-stick look (FPV) or tilt/spin (Orbit; **LB** or Shift = camera-to-pick), **RT** analog zoom in (Orbit), **LB** remaps FPV look-X to radial roll.
3. **ImGui** -- **View** menu toggles **flightsim**, **camera**, **Stats**, **cache**, **histogram**, **UI**, **curve R**, **curve G**, **curve B**, **clouds**, **osm buildings**. **flightsim**: **Camera mode**, basemap, LoD / Elevation LoD, sun, skybox, atmosphere, debug. **clouds**: shell on/off, base/top, coverage, density, steps, wind, scale. **osm buildings**: experimental OSM 3D landmark toggle and **Fly to** presets ([buildings_osm.md](buildings_osm.md)). **camera**: pose, near/far, keyboard pan/roll, path record/replay and **Load tiles**. **Stats**: FPS, zoom, tile/GPU counts. **cache**: property table, **Total** / **Hide RAM** (default on), disk cache / size, workers, GPU uploads (persisted, [prefs_cache.md](prefs_cache.md)). **histogram**: RGB plot of the 3D viewport (no ImGui pixels); **Log**, **Pretty**, **Viewport**, **Smooth**, **Fit**. **UI**: window alpha, fill, rounding, frame pad ([prefs_ui.md](prefs_ui.md)). **curve R** / **curve G** / **curve B**: one piecewise-linear display-stretch pane per channel ([hist_viewport.md](hist_viewport.md)).
4. **`Globe_renderer::update(cam)`** -- advance HTTP/cache, select visible tiles, apply CPU-job completions, upload GPU meshes/textures, tighten near/far.
5. **Begin WebGPU render pass** (clear color + depth) -> **`Globe_renderer::draw`** (terrain, optional OSM buildings, atmosphere). If **histogram** is open or the RGB LUT is not identity: globe (+ **Clouds**) draw to an offscreen color target, optional histogram compute, blit through the LUT to the surface, optional **Viewport** overlay, then ImGui. If that path is off and **Clouds** is on: end pass, second pass (`draw_clouds`, sample depth, no depth attach), third pass for ImGui. Else ImGui in the first pass. Then submit (and present on native).

GPU and ImGui work stay on the thread that calls `Http_client::poll()` (the render thread). Download workers fetch bytes; `Job_cpu` workers decode JPEG/LERC, build meshes (including wireframe indices), and stitch neighbor normals. Neither touches WebGPU.

## Tile streaming pipeline

| Stage         | Docs                                                                                                              | What happens                                                          |
| ------------- | ----------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------- |
| Select        | [tile_selector.md](tile_selector.md) + [tile_obb.md](tile_obb.md)                                                 | Horizon -> frustum (height-range OBB) -> imagery SSE on horizontal footprint |
| Fetch / cache | [tile_cache.md](tile_cache.md) + [tile_store.md](tile_store.md) + [http_client.md](http_client.md) | RAM, then disk (SQLite / Cache Storage; skipped when **Disk cache** is off), then HTTP; Esri no-data JPEG -> Failed |
| Decode / mesh | [job_cpu.md](job_cpu.md) + [decoder_imagery.md](decoder_imagery.md) + [mesh_terrain.md](mesh_terrain.md) + [lerc_decoder.md](lerc_decoder.md) | JPEG/LERC decode, ECEF mesh, line indices, and neighbor normal stitch on CPU workers; render thread uploads under `max_gpu_uploads_per_frame` |
| GPU           | [globe_renderer.md](globe_renderer.md)                                                                            | Upload, sRGB-aware textures, draw (selected, ancestor or descendant fallback), near/far from OBBs |

## Coordinate systems

| Space            | Use                                                                     |
| ---------------- | ----------------------------------------------------------------------- |
| Geodetic         | Lat/lon/height on a **sphere** (WGS84 mean radius in `constants.h`) |
| ECEF             | Camera eye/target/up; mesh origins; OBB centers                         |
| Web Mercator XYZ | Tile ids and imagery URLs (`{z}/{x}/{y}`; TMS/ArcGIS Y from north)      |
| Clip / NDC       | Frustum tests and SSE via `view * proj`                                 |

See [geo.md](geo.md). Meshes sample Terrain3D heights when the elevation tile is Ready ([lerc_decoder.md](lerc_decoder.md)); otherwise they stay at height 0 until it arrives.

## Platform split

| Concern        | Native                              | Emscripten / WASM                                      |
| -------------- | ----------------------------------- | ------------------------------------------------------ |
| WebGPU         | wgpu-native or Dawn (CMake)         | emdawnwebgpu                                           |
| Window / input | GLFW (NuGet on MSVC)                | contrib.glfw3 / Emscripten GLFW                        |
| Tile HTTP      | WinHTTP + threads                   | Workers + `fetch` (page Referer; no custom User-Agent) |
| Tile disk      | SQLite `%LOCALAPPDATA%\flightsim`   | Cache Storage (`flightsim-tiles`)                      |
| Session        | `session_prefs.txt` + `imgui.ini`   | camera `localStorage`; ImGui ini off                   |
| Basemaps file  | Copied next to the exe              | `--preload-file`                                       |
| Tests          | `flightsim_tests` (Google Test)     | Not built                                              |
| Present        | `wgpuSurfacePresent`                | Browser compositor                                     |

Secure context is required for WebGPU in the browser (`localhost` / HTTPS). See root [README.md](../../README.md).

Native smoke tests live in [`tests/smoke_test.cpp`](../../tests/smoke_test.cpp) (geo, selector/OBB, basemap parse, download concurrency constant). No dedicated `src/doc` page -- extend the module page when you add coverage for that module.

## Related

| Doc                                                                              | Notes                                      |
| -------------------------------------------------------------------------------- | ------------------------------------------ |
| [README.md](../../README.md)                                                     | User build/run and controls                |
| [docs/code_style.md](../../docs/code_style.md)                                   | C++ style                                  |
| [agents/conventions/tile-download.md](../../agents/conventions/tile-download.md) | Tile download concurrency                  |
| [plans/](plans/)                                                                 | Technical plans                            |

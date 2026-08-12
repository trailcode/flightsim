# Architecture (`arch`)

Developer overview of the ECEF globe viewer: how modules fit together, what runs each frame, and how imagery streams onto the sphere.

Maintainers: update this file when module boundaries or the frame/streaming pipeline change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Per-module notes live beside this file under `src/doc/`, named after the matching `src/` stem.

Elevation is off for now (sea-level meshes). Native Windows is the primary target; Emscripten/WASM is supported via the same C++ sources.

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

  Globe --> Sel[globe::select_tiles]
  Globe --> Cache[tiles::Tile_cache]
  Globe --> Mesh[tiles::build_mesh_terrain]
  Globe --> GPU[GPU tiles + WGSL pipeline]

  Sel --> OBB[globe::Tile_obb / cull / SSE]
  Cache --> HTTP[tiles::Http_client]
  Cache --> BM[data/basemaps.json]
  HTTP --> Native[WinHTTP + thread pool]
  HTTP --> Wasm[Web Workers + fetch]
```

| Layer              | Role                                                    | Doc                                    |
| ------------------ | ------------------------------------------------------- | -------------------------------------- |
| `main.cpp`         | Window, WebGPU init, input, ImGui, render pass          | [main.md](main.md)                     |
| `globe_camera.*`   | ECEF eye/target/up; arcball, tilt/spin, cursor zoom     | [globe_camera.md](globe_camera.md)     |
| `geo` headers      | Sphere constants, geodetic<->ECEF, Web Mercator tiles   | [geo.md](geo.md)                       |
| `globe_renderer.*` | LOD selection, OBBs, streaming draw                     | [globe_renderer.md](globe_renderer.md) |
| tile / HTTP stack  | HTTP, cache, basemap, decode, mesh                      | see Module map below                   |
| `data/`            | Runtime basemap catalog (`basemaps.json`)               | [basemap_config.md](basemap_config.md) |

The older triangle `Renderer` in [`renderer.h`](../renderer.h) is unused by the globe path; the live renderer is `globe::Globe_renderer`.

## Module map

Doc filenames match `src/` stems (same idea as EzyCad `src/doc/`). Flat layout: all C++ under `src/` (plus `src/doc/`).

| Source                                          | Doc                                      |
| ----------------------------------------------- | ---------------------------------------- |
| [`main.cpp`](../main.cpp)                       | [main.md](main.md)                       |
| [`globe_camera.*`](../globe_camera.h)           | [globe_camera.md](globe_camera.md)       |
| [`constants.h`](../constants.h) / [`ecef.h`](../ecef.h) / [`web_mercator.h`](../web_mercator.h) | [geo.md](geo.md) |
| [`globe_renderer.*`](../globe_renderer.h)       | [globe_renderer.md](globe_renderer.md)   |
| [`tile_selector.*`](../tile_selector.h)         | [tile_selector.md](tile_selector.md)     |
| [`tile_obb.*`](../tile_obb.h)                   | [tile_obb.md](tile_obb.md)               |
| [`basemap_config.*`](../basemap_config.h)       | [basemap_config.md](basemap_config.md)   |
| [`config_download.h`](../config_download.h)     | [config_download.md](config_download.md) |
| [`http_client.*`](../http_client.h)             | [http_client.md](http_client.md)         |
| [`tile_cache.*`](../tile_cache.h)               | [tile_cache.md](tile_cache.md)           |
| [`decoder_imagery.*`](../decoder_imagery.h)     | [decoder_imagery.md](decoder_imagery.md) |
| [`mesh_terrain.*`](../mesh_terrain.h)           | [mesh_terrain.md](mesh_terrain.md)       |
| [`lerc_decoder.*`](../lerc_decoder.h)           | [lerc_decoder.md](lerc_decoder.md)       |

Namespaces (not folders): `camera`, `geo`, `globe`, `tiles`.

## Frame loop

Owned by [`main.cpp`](../main.cpp) (native `while` / Emscripten main-loop stub):

1. **Poll events** -- GLFW; ImGui NewFrame.
2. **Camera input** -- LMB arcball, RMB tilt/spin about pick, scroll/MMB zoom about surface under cursor (skipped when ImGui wants the mouse).
3. **ImGui panel** -- basemap, LoD multiplier, worker threads, debug toggles, stats.
4. **`Globe_renderer::update(cam)`** -- advance HTTP/cache, select visible tiles, ensure GPU meshes/textures, tighten near/far.
5. **Begin WebGPU render pass** (clear color + depth) -> **`Globe_renderer::draw`** -> ImGui draw data -> submit (and present on native).

GPU and ImGui work stay on the thread that calls `Http_client::poll()` (the render thread). Download workers only deliver bytes; they never touch WebGPU.

## Tile streaming pipeline

| Stage         | Docs                                                                              | What happens                                               |
| ------------- | --------------------------------------------------------------------------------- | ---------------------------------------------------------- |
| Select        | [tile_selector.md](tile_selector.md) + [tile_obb.md](tile_obb.md)                 | Horizon -> frustum -> imagery SSE refine                   |
| Fetch / cache | [tile_cache.md](tile_cache.md) + [http_client.md](http_client.md)                 | Ready tile or ancestor fallback; Esri no-data JPEG -> Failed; cancel unneeded downloads |
| Decode / mesh | [decoder_imagery.md](decoder_imagery.md) + [mesh_terrain.md](mesh_terrain.md)     | Decode imagery; build sea-level mesh                       |
| GPU           | [globe_renderer.md](globe_renderer.md)                                            | Upload, sRGB-aware textures, draw, near/far from OBBs      |

## Coordinate systems

| Space            | Use                                                                     |
| ---------------- | ----------------------------------------------------------------------- |
| Geodetic         | Lat/lon/height on a **sphere** (WGS84 mean radius in `constants.h`) |
| ECEF             | Camera eye/target/up; mesh origins; OBB centers                         |
| Web Mercator XYZ | Tile ids and imagery URLs (`{z}/{x}/{y}`; TMS/ArcGIS Y from north)      |
| Clip / NDC       | Frustum tests and SSE via `view * proj`                                 |

See [geo.md](geo.md). Meshes stay at height 0 until elevation is enabled ([lerc_decoder.md](lerc_decoder.md)).

## Platform split

| Concern        | Native                              | Emscripten / WASM                                      |
| -------------- | ----------------------------------- | ------------------------------------------------------ |
| WebGPU         | wgpu-native or Dawn (CMake)         | emdawnwebgpu                                           |
| Window / input | GLFW (NuGet on MSVC)                | contrib.glfw3 / Emscripten GLFW                        |
| Tile HTTP      | WinHTTP + threads                   | Workers + `fetch` (page Referer; no custom User-Agent) |
| Basemaps file  | Copied next to the exe              | `--preload-file`                                       |
| Tests          | `flightsim_tests` (Google Test)     | Not built                                              |
| Present        | `wgpuSurfacePresent`                | Browser compositor                                     |

Secure context is required for WebGPU in the browser (`localhost` / HTTPS). See root [README.md](../../README.md).

Native smoke tests live in [`tests/smoke_test.cpp`](../../tests/smoke_test.cpp) (geo, selector/OBB, basemap parse, download concurrency constant). No dedicated `src/doc` page -- extend the module page when you add coverage for that module.

## Related

- User build/run and controls: [README.md](../../README.md)
- C++ style: [docs/code_style.md](../../docs/code_style.md)
- Tile download concurrency: [agents/conventions/tile-download.md](../../agents/conventions/tile-download.md)

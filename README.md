# flightsim

ECEF globe viewer (Google Earth-like foundation for a flight simulator): **CMake**, **Dear ImGui**, **WebGPU**, **GLM**.

Streams ArcGIS **World Imagery** onto a spherical Earth (WGS84 mean radius). Tile LOD uses a quadtree (horizon then frustum cull) and imagery SSE so tile texels aim to match screen pixels; the ImGui **LoD multiplier** sharpens or softens that target. Missing fine tiles fall back to coarser ancestors already in the cache (UV remapped) until the desired level loads. The ImGui panel reports selection, **tile cache** (entries / ready / loading / failed / MB), and GPU tile counts. Tile downloads run concurrently (native thread pool / WASM Web Workers; limit in `src/tiles/config_download.h`). Camera uses surface-pick arcball, tilt/spin, and cursor-anchored zoom. **Elevation is off** for now (sea-level meshes). Native Windows is the primary target.

NuGet supplies GLFW on MSVC; ImGui/GLM/stb are vendored under `third_party/`. WebGPU and Esri LERC come from FetchContent.

## Controls

| Input    | Action                             |
| -------- | ---------------------------------- |
| LMB drag | Arcball about Earth center         |
| RMB drag | Tilt / spin about picked point     |
| Scroll   | Zoom about point under cursor      |
| MMB drag | Zoom by distance from press point  |

RMB details: vertical drag tilts about screen right-to-left through the pick; horizontal drag spins about the Earth-center->pick axis.

Zoom keeps the picked globe point fixed under the original cursor/press position when the ray hits the Earth.

## Data sources

The ImGui **Basemap** combo switches the Imagery layer between two sources (Elevation is unaffected):

| Layer               | URL pattern                                                                                         |
| ------------------- | --------------------------------------------------------------------------------------------------- |
| Imagery (Esri, default) | `https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}`  |
| Imagery (OpenStreetMap) | `https://tile.openstreetmap.org/{z}/{x}/{y}.png`                                                 |
| Elevation           | `https://elevation3d.arcgis.com/arcgis/rest/services/WorldElevation3D/Terrain3D/ImageServer/tile/{z}/{y}/{x}` |

Switching basemap drops cached/GPU imagery tiles from the previous provider so nothing stale is shown.

Attribution: Esri, Maxar, Earthstar Geographics, and the GIS User Community (Esri imagery); (c) [OpenStreetMap](https://www.openstreetmap.org/) contributors (OSM imagery); Vantor, Airbus DS, USGS, NGA, NASA, CGIAR, GEBCO, and others (elevation). See Esri service terms and the [OSM tile usage policy](https://operations.osmfoundation.org/policies/tiles/) for production use.

## Tech stack

| Piece | Location |
|-------|----------|
| Dear ImGui (+ GLFW/WebGPU backends) | `third_party/imgui/` (vendored copy) |
| GLM | `third_party/glm/` |
| stb_image | `third_party/stb/` |
| GLFW (native) | NuGet via CMake (MSVC) |
| WebGPU | FetchContent → WebGPU-distribution (`WGPU` default, optional `DAWN`) |
| LERC | FetchContent → Esri/lerc |
| HTTP | WinHTTP (native) / Web Workers + `fetch` (WASM) |
| Google Test (native) | FetchContent → `flightsim_tests` |

### ImGui Emscripten HiDPI patch

`third_party/imgui/imgui_impl_glfw.cpp` includes the physical-pixel canvas sizing from
[imgui#7519](https://github.com/ocornut/imgui/issues/7519#issuecomment-2629628233).
Details: `third_party/imgui/PATCHES.md`.

## Native build (Windows / MSVC)

Requires CMake, **Visual Studio 2026** (generator `Visual Studio 18 2026`, toolset v145; install under `...\Microsoft Visual Studio\18\...`), a C++20 compiler, and `nuget` on PATH for GLFW (`choco install nuget.commandline`). Open the `.sln` in VS 2026 — not VS 2022 — or build with `cmake --build`; VS 2022 MSBuild fails on v145 with MSB8020. Network access is required at runtime for imagery/elevation tiles.

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
.\build\Release\flightsim.exe

# Tests
ctest --test-dir build -C Release --output-on-failure
# or
.\build\Release\flightsim_tests.exe
```

Optional Dawn backend (better validation messages; slower first configure/build):

```powershell
cmake -S . -B build-dawn -G "Visual Studio 18 2026" -A x64 -DWEBGPU_BACKEND=DAWN
cmake --build build-dawn --config Release
```

## Emscripten build

Uses [emsdk](https://emscripten.org/docs/getting_started/downloads.html). This repo assumes it lives at `C:\src\emsdk`.

**Requires Emscripten ≥ 4.0.10** (emdawnwebgpu; tested with 6.0.6). If you are on an older SDK:

```powershell
cd C:\src\emsdk
git pull
# emsdk.py needs Python ≥ 3.10
python .\emsdk.py install latest
.\emsdk activate latest
```

```powershell
# Activate the toolchain (same shell for the rest)
. C:\src\emsdk\emsdk_env.ps1

# Configure + build (Ninja recommended)
emcmake cmake -S . -B build-em -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-em

# Serve the build output (needs a local HTTP server; file:// will not work for Wasm)
python -m http.server 8000 --directory build-em
```

Open **http://localhost:8000/flightsim.html** — that is the generated page (`emcc` fills in the shell). Use a browser with WebGPU enabled (recent Chrome/Edge). The Wasm link uses **ASYNCIFY** so emdawn `WaitAny` can resolve `requestAdapter` / `requestDevice` (Release link can take a minute or two on `wasm-opt`). Tile fetches use browser Web Workers + `fetch` against ArcGIS CDN (CORS).

### Remote / LAN access (WebGPU secure context)

WebGPU is only exposed in a [secure context](https://developer.mozilla.org/en-US/docs/Web/Security/Secure_Contexts). That includes `https://...` and **`http://localhost` / `http://127.0.0.1` on the same machine**.

Serving with `python -m http.server` and opening **`http://<your-LAN-IP>:8000/...` from another computer is not a secure context**, so `navigator.gpu` is missing and init fails (often as `_wgpuAdapterGetInfo` / reading `.info` of `undefined` in the console). The HTML shell shows an on-page explanation when that happens.

For testing from another machine, either:

1. **Serve over HTTPS** (self-signed is fine for LAN; accept the certificate warning), or
2. **Chrome/Edge only (dev):** on the *client* machine open `chrome://flags/#unsafely-treat-insecure-origin-as-secure`, add the exact origin (e.g. `http://192.168.1.10:8000`), enable the flag, and relaunch the browser.

Debug (source maps):

```powershell
emcmake cmake -S . -B build-em -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-em
```

Google Test is native-only (not built for Emscripten).

## Layout

```
agents/           AI/contributor conventions (style, docs, GitHub drafts)
cmake/modules/    FindGLFW3 (native)
docs/             C++ and Markdown style guides
scripts/          format-src.*; check-nonascii-src.*
src/              ECEF geo, Cesium-style camera, tile HTTP/cache, globe renderer
tests/            Google Test (geo + smoke)
third_party/      imgui, glm, stb
web/shell.html    Emscripten HTML shell template (used via --shell-file)
```

Agent entry point: [agents.md](agents.md).
"# flightsim" 

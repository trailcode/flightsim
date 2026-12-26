# flightsim

ECEF globe viewer (Google Earth-like foundation for a flight simulator): **CMake**, **Dear ImGui**, **WebGPU**, **GLM**. Native Windows is the primary target.

NuGet supplies GLFW on MSVC; ImGui/GLM/stb are vendored under `third_party/`. WebGPU, Esri LERC, and SQLite (native tile disk) come from FetchContent.

## Imagery and elevation

Streams ArcGIS **World Imagery** onto a spherical Earth (WGS84 mean radius) with **Esri Terrain3D** elevation (LERC height tiles).

- Tile LOD uses a quadtree (horizon then frustum cull) and imagery SSE so tile texels aim to match screen pixels. The ImGui **LoD multiplier** sharpens or softens that target.
- **Apply elevation** (on by default) drapes Terrain3D heights on tile meshes. When off, meshes stay on the WGS84 sphere and elevation tiles are not fetched.
- **Elevation LoD multiplier** (default 0.5) sets elevation zoom and mesh tessellation relative to the selected imagery tiles: 0.5 is one zoom coarser and half the quads per edge; 1.0 matches tile z with 16 quads/edge (capped at the Terrain3D max of 16).
- Missing fine tiles fall back to coarser ancestors already in the cache (UV remapped) until the desired level loads. Esri sometimes answers high zooms with a gray **Map data not yet available** JPEG (HTTP 200); those are treated as missing so the previous zoom stays on screen.

## Lighting and sky

- **Sun offset** (0-360 deg) is the directional light's azimuth relative to the camera longitude (0 = sun behind the camera). Terrain shading uses smooth vertex normals averaged across neighboring tiles.
- **Skybox** (on by default) fades a NASA Deep Star Maps 2020 cubemap (`data/starmap/`) in from 80 km to the Karman line at 100 km (credit NASA/GSFC SVS, Gaia DR2 ESA/Gaia/DPAC).
- **Atmosphere** (on by default) raymarches that 100 km shell: a scattering sky when the camera is inside, and a blue limb halo from orbit.
- **Clouds** (off by default) raymarches a 1-8 km spherical shell with beer-lambert lighting and 2D coverage noise. GPU-heavy; knobs are on the **clouds** pane (**View**).

## Cache

The ImGui **cache** pane uses a property table for RAM working set (entries / ready / loading / failed / MB), **Rasters** and **Elevation** hit-miss counts this frame, and disk-cache size. Settings persist in `%LOCALAPPDATA%\flightsim\cache_prefs.txt` on native and browser `localStorage` on WASM.

- **Total** (on by default) accumulates RAM and disk hit/miss from the moment it is checked.
- **Clear hits** zeros the frame and Total counters without changing **Total**.
- **Hide RAM** (on by default) hides the RAM working-set and RAM hit/miss rows.
- **Disk cache** (on by default) reads and writes persistent tile bodies (native SQLite under `%LOCALAPPDATA%\flightsim`; WASM Cache Storage). When off, tiles come from RAM or the network only and existing disk files are kept.
- Native **Disk cache size** (GB double, default 2, range 0.05–64) is the SQLite LRU cap. WASM uses the browser origin quota.
- Tile downloads run concurrently (native thread pool / WASM Web Workers). **Worker threads** (default 8, range 1–32) sets the pool size.
- **GPU uploads / frame** (default 16, range 1–64) caps how many new or upgraded tile meshes/textures are created on the GPU each frame.
- **Clear tiles** drops GPU meshes/textures and the RAM tile cache; bodies still on disk reload from there (or the network if **Disk cache** is off).
- **Clear cache** does the same and also deletes the persistent store (native SQLite file contents / WASM Cache Storage), so tiles refetch from the network.

On native exit the app writes the GLFW window position, size, and maximized flag plus the camera eye/target/up to `%LOCALAPPDATA%\flightsim\session_prefs.txt` and restores them on the next start (off-screen positions snap back onto a monitor). ImGui panel layout is `%LOCALAPPDATA%\flightsim\imgui.ini`. WASM restores the camera from `localStorage` on reload (`beforeunload`).

## Panels

- **flightsim**: **Camera mode** (Orbit / FPV), basemap, LoD, lighting, sky, atmosphere, and debug. **Draw axes** shows camera-to-Earth (orange) and Earth north-south (blue). **Wireframe tiles** draws each mesh as a grid.
- **clouds**: enable the shell, base/top, coverage, density, steps, wind, and scale. **View** shows or hides it.
- **osm buildings** (experimental): toggle curated OpenStreetMap Simple 3D Buildings on the globe and **Fly to** each landmark (Burj Khalifa, Empire State, Sagrada Familia, and others). Bundled under `data/osm_buildings/` (regen via `scripts/fetch_osm_buildings.py`). Map data (c) OpenStreetMap contributors (ODbL).
- **camera**: pose, near/far, keyboard / gamepad, and a camera **path**. **Record** samples eye/target/up on an adjustable interval (default 0.2 s). **Save** / **Load** a path file (`%LOCALAPPDATA%\flightsim\camera_path.txt` on native; download / file picker on WASM). **Replay** interpolates between samples and logs every requested tile URL to `camera_path_tiles.txt` (same folder). **Load tiles** downloads any missing bodies into the disk cache.
- **Stats**: FPS, zoom, and tile/GPU counts.
- **histogram**: RGB plot of the 3D viewport (ImGui pixels excluded). **Log** uses a log scale. **Pretty** draws filled curves in the pane. **Viewport** draws that plot on the 3D view (bottom band). **Smooth** is a Gaussian radius. **Fit** sets each channel's black/white points from the occupied histogram range (min/max; repeat Fit does not compound). **View** shows or hides the pane.
- **UI**: window **Alpha**, **Window fill**, **Rounding**, and **Frame pad**. Histogram Pretty / Alpha / Smooth persist with these. **View** shows or hides it.
- **curve R**, **curve G**, **curve B**: one pane per channel for display stretch. Each starts as a linear line; add, drag, or right-click-delete breakpoints; **Reset** restores that channel. The LUT stretches both the globe and the histogram.
- **View** shows or hides **flightsim**, **camera**, **Stats**, **cache**, **histogram**, **UI**, **curve R**, **curve G**, **curve B**, **clouds**, and **osm buildings**.

Camera navigation is **Orbit** (surface-pick arcball, tilt/spin, cursor-anchored zoom) or **FPV** (mouse look + WASD). Choose **Camera mode** in the **flightsim** pane (see [Controls](#controls)). Native builds also read a USB Xbox / GLFW-mapped gamepad.

## Controls

**Orbit** (default **Camera mode**):

| Input         | Action                                      |
| ------------- | ------------------------------------------- |
| LMB drag      | Arcball about Earth center                  |
| RMB drag      | Tilt / spin about picked terrain point      |
| Shift+RMB     | Same drag; rotate about camera to pick      |
| Scroll        | Zoom about point under cursor               |
| MMB drag      | Zoom by distance from press point           |
| Arrow keys    | Pan opposite LMB drag (Up = drag down)      |
| W / A / S / D | Same pan as arrows (W = Up)                 |
| Z / X         | Roll about Earth-center to camera           |

Pan, tilt, and zoom pick the elevated mesh under the cursor when tiles are loaded (sea-level sphere otherwise). Zoom keeps the picked surface point fixed under the original cursor/press position when the ray hits the Earth.

- LMB/RMB/MMB pick once at press; scroll picks at each wheel step.
- RMB vertical drag tilts about screen right-to-left through the pick; horizontal drag spins about the Earth-center-to-pick axis. Hold **Shift** while dragging to rotate about the camera-to-pick axis instead. The gamepad R-stick does the same tilt/spin (screen-center pick); hold **LB** or **Shift** for camera-to-pick. While RMB tilt or MMB zoom dragging, a yellow Phong-shaded sphere (7px screen radius, depth-tested) marks that pivot.
- With **Arrow keys pan** on, Up/Down/Left/Right orbit about Earth center (Up = grab down, Right = grab left). Uncheck it to use arrow keys for ImGui navigation instead. **WASD** pan the same way in Orbit whether or not that checkbox is on.
- **Z** and **X** roll about the Earth-center-to-camera axis (Z clockwise, X counterclockwise when looking at Earth).
- Keyboard pan uses smoothed FPS (frame-rate independent), scales with camera altitude (reference 1000 km), and is multiplied by **Keyboard speed** in the **camera** pane (default 0.65, range 0.25-4). Z/X roll uses the same FPS and slider (90 deg/s at 1.0) and does not scale with altitude. Hold **Shift** for half speed.

**FPV**:

| Input        | Action                                              |
| ------------ | --------------------------------------------------- |
| LMB click    | Capture the mouse (look); click empty view, not UI  |
| Mouse        | Look (yaw / pitch about the eye)                    |
| Ctrl + mouse | Roll about camera-to-Earth; mouse Y still pitches   |
| Esc          | Release mouse capture                               |
| W / S        | Fly forward / back along look                       |
| A / D        | Strafe left / right                                 |
| Shift        | 4x WASD speed                                       |
| Z / X        | Same roll as Orbit                                  |

WASD speed scales with altitude and **Keyboard speed**. While **Replay** is playing, mouse, keyboard, and gamepad view controls are ignored. Path **Record** / **Save** / **Load** are described under [Panels](#panels).

**Xbox / standard gamepad** (native only; GLFW mapped pads such as USB Xbox):

| Input     | Orbit                            | FPV                                      |
| --------- | -------------------------------- | ---------------------------------------- |
| L-stick   | Analog pan (travel = speed)      | Analog fly (travel = speed)              |
| D-pad     | Same pan as arrows               | Unused                                   |
| R-stick   | Tilt/spin (center pick)          | Look (travel = rate)                     |
| LB        | Hold + R-stick: camera-to-pick   | Hold: R-stick X rolls about camera-Earth |
| LT        | Multiplies L-stick 1-4x          | Multiplies L-stick 1-4x                  |
| RT        | Analog zoom in (press = speed)   | Unused                                   |

The **camera** pane shows `Pad: ...` when GLFW sees a mapped gamepad (`LB` / `RT` appear while those are held). Unmapped devices are listed but do not steer. Keyboard and mouse still work at the same time.

## Data sources

The ImGui **Basemap** combo lists the Imagery sources defined in [`data/basemaps.json`](data/basemaps.json) (Elevation is unaffected and always Esri):

| Basemap                       | URL pattern                                                                                                    |
| ------------------------------ | --------------------------------------------------------------------------------------------------------------- |
| Esri World Imagery (default)   | `https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}`                 |
| OpenStreetMap                   | `https://tile.openstreetmap.org/{z}/{x}/{y}.png`                                                                |
| Esri World Street Map           | `https://server.arcgisonline.com/ArcGIS/rest/services/World_Street_Map/MapServer/tile/{z}/{y}/{x}`              |
| Esri World Topo Map             | `https://server.arcgisonline.com/ArcGIS/rest/services/World_Topo_Map/MapServer/tile/{z}/{y}/{x}`                |
| OpenTopoMap                     | `https://tile.opentopomap.org/{z}/{x}/{y}.png`                                                                  |
| CARTO Positron                  | `https://basemaps.cartocdn.com/light_all/{z}/{x}/{y}.png`                                                       |
| CARTO Dark Matter               | `https://basemaps.cartocdn.com/dark_all/{z}/{x}/{y}.png`                                                        |
| Sentinel-2 Cloudless (EOX)      | `https://tiles.maps.eox.at/wmts/1.0.0/s2cloudless-2020_3857/default/g/{z}/{y}/{x}.jpg`                          |
| Elevation                       | `https://elevation3d.arcgis.com/arcgis/rest/services/WorldElevation3D/Terrain3D/ImageServer/tile/{z}/{y}/{x}`   |

Each entry also carries a per-provider `max_z` (native max zoom) and attribution text/link, shown under the ImGui panel. Switching basemap drops cached/GPU imagery tiles from the previous provider so nothing stale is shown. Native loads `data/basemaps.json` from disk (copied next to the executable); WASM gets it via `--preload-file`. If the file can't be found/parsed, the app falls back to a built-in 2-entry catalog (Esri + OSM).

**Note on OSM in the WASM build**: browsers forbid scripts from setting a custom `User-Agent` header (unlike the native WinHTTP path, which sends `flightsim/1.0`), so OpenStreetMap's tile servers may occasionally 403-block WASM tile requests under their [tile usage policy](https://operations.osmfoundation.org/policies/tiles/) / [blocking rules](https://wiki.openstreetmap.org/wiki/Blocked). The Web Worker fetches set an explicit `referrer` (the page URL) to avoid the worst of this, but it isn't fully fixable from a browser — prefer another basemap for WASM/browser deployments if you hit this.

Attribution: Esri, Maxar, Earthstar Geographics, and the GIS User Community (Esri imagery); (c) [OpenStreetMap](https://www.openstreetmap.org/) contributors (OSM, OpenTopoMap); (c) [CARTO](https://carto.com/attributions/); Sentinel-2 cloudless by [EOX IT Services GmbH](https://s2maps.eu/); Vantor, Airbus DS, USGS, NGA, NASA, CGIAR, GEBCO, and others (elevation). See each provider's usage policy for production use.

## Tech stack

| Piece                     | Location                                                                   |
| ------------------------- | -------------------------------------------------------------------------- |
| Dear ImGui (+ GLFW/WebGPU backends) | `third_party/imgui/` (vendored copy)                             |
| GLM                       | `third_party/glm/`                                                         |
| stb_image                 | `third_party/stb/`                                                         |
| GLFW (native)             | NuGet via CMake (MSVC)                                                     |
| WebGPU                    | FetchContent → WebGPU-distribution (`WGPU` default, optional `DAWN`)       |
| LERC                      | FetchContent → Esri/lerc                                                   |
| SQLite (native tile disk) | FetchContent → sqlite amalgamation                                         |
| HTTP                      | WinHTTP (native) / Web Workers + `fetch` (WASM)                            |
| Google Test (native)      | FetchContent → `flightsim_tests`                                           |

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
data/             Runtime config (basemaps.json), NASA star cubemap (starmap/), OSM buildings (osm_buildings/), staged/preloaded alongside the app
docs/             C++ and Markdown style guides
scripts/          format-src.*; check-nonascii-src.*; fetch_osm_buildings.py
src/              Flat C++ sources (globe, tiles, camera, geo) + src/doc/ module notes
src/doc/          Developer module notes (named after src stems; overview `architecture.md` / `arch`)
src/doc/plans/    Open technical plans (next-pass design; see that folder's README)
tests/            Google Test (geo + smoke)
third_party/      imgui, glm, stb
web/shell.html    Emscripten HTML shell template (used via --shell-file)
```

Architecture (modules, frame loop, tile streaming): [src/doc/architecture.md](src/doc/architecture.md) (`arch`).

Agent entry point: [agents.md](agents.md).

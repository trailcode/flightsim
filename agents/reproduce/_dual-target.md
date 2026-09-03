# Dual target (native + WASM)

**Every phase** must keep both targets working for that phase’s behavior. Do not defer Emscripten to a final “WASM phase.”

| Target  | Configure / build                                                                 | Run                                      | Tests                          |
| ------- | --------------------------------------------------------------------------------- | ---------------------------------------- | ------------------------------ |
| Native  | `cmake -S . -B build -G "Visual Studio 18 2026" -A x64` then `--config Release`   | `.\build\Release\flightsim.exe`          | `ctest` / `flightsim_tests`    |
| WASM    | `emcmake cmake -S . -B build-em -G Ninja -DCMAKE_BUILD_TYPE=Release` + build      | Serve `build-em`; open `flightsim.html` on **localhost** | Not built (gtest native-only) |

emsdk: root [README.md](../../README.md) (Emscripten ≥ 4.0.10). Secure context required for WebGPU.

## Platform split (lock early)

| Concern     | Native                         | WASM                                      |
| ----------- | ------------------------------ | ----------------------------------------- |
| WebGPU      | wgpu-native or Dawn            | emdawnwebgpu                              |
| Window      | GLFW (NuGet on MSVC)           | Emscripten / contrib GLFW                 |
| Tile HTTP   | WinHTTP + `std::thread` pool   | **Workers + `fetch`** (not pthreads)      |
| Tile disk   | SQLite under APPDATA           | Cache Storage                             |
| Session     | `session_prefs.txt` + imgui.ini | camera `localStorage`; ImGui ini off    |
| Present     | `wgpuSurfacePresent`           | Browser compositor                        |

See [architecture.md](../../src/doc/architecture.md) platform split and [tile-download.md](../conventions/tile-download.md).

## Per-phase rule

1. Implement behind `#ifdef` / CMake conditionals as needed so **one** `src/` tree serves both.
2. Verify **native** (build + tests when applicable + manual).
3. Verify **WASM** (build + manual for whatever that phase added — window, tiles, elev, etc.).
4. Do not start the next phase if either target regresses.

OSM may 403 in-browser (no custom User-Agent); prefer Esri/other basemaps for WASM checks.

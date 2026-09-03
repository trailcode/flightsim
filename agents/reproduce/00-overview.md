# 00 — Overview (behavior match)

Read once before phase 01. Do not implement code in the overview chat.

## Product (target behavior)

ECEF globe viewer (flight-sim foundation): stream map tiles onto a spherical Earth, optional Terrain3D elevation, Orbit/FPV camera, ImGui panels. **Native Windows and Emscripten/WASM** from the first scaffold phase onward.

User-facing truth: root [README.md](../../README.md).

Pipeline (preferred shape): select tiles -> fetch/cache -> decode/mesh on CPU workers -> GPU upload on render thread -> draw. See [architecture.md](../../src/doc/architecture.md).

## Dual target (non-negotiable)

Every phase Verify includes **native and WASM** for that phase’s behavior. Shared rules: [_dual-target.md](_dual-target.md).

Do not “finish native then port to WASM” at the end — keep one `src/` tree and platform backends from phase 01.

## Stack (lock these; do not reinvent)

| Piece              | Source                                                              |
| ------------------ | ------------------------------------------------------------------- |
| C++20, CMake       | Root `CMakeLists.txt` patterns                                      |
| Dear ImGui + GLFW/WebGPU backends | Vendored `third_party/imgui/`                          |
| GLM                | `third_party/glm/`                                                  |
| stb_image          | `third_party/stb/`                                                  |
| GLFW (MSVC)        | NuGet via CMake                                                     |
| WebGPU             | FetchContent WebGPU-distribution (`WGPU` / `DAWN` native; emdawnwebgpu on WASM) |
| LERC               | FetchContent Esri/lerc (needed by phase 08)                         |
| SQLite (native)    | FetchContent amalgamation (disk tile cache)                         |
| Tile HTTP          | Native WinHTTP + thread pool; WASM Workers + `fetch` (not pthreads) |
| Tests              | Google Test **native only** `flightsim_tests` / `ctest`             |

Basemap catalog: `data/basemaps.json`. Star cubemap: `data/starmap/` (phase 09). Respect provider usage policies.

## Definition of done (whole playbook)

- Native Release builds with VS 2026; `ctest` Release passes for suites covered by phases.
- WASM Release builds with emsdk; localhost `flightsim.html` matches the same README behavior (minus native-only items like Xbox gamepad / gtest).
- Streaming fills holes with ancestor/descendant fallback; Esri "no data" JPEG treated as missing.
- Both targets stay green after every phase.

## Anti-drift rules

- Prefer flat `src/` and namespaces `camera`, `geo`, `globe`, `tiles`, `hist`, `ui` when practical.
- GPU and ImGui only on the thread that polls HTTP / completes CPU jobs (render thread).
- One phase scope only; no premature clouds/histogram in early phases — but **do** keep WASM building.
- Behavior > identical filenames. If diverging from `src/doc/`, still meet the **Verify** section.

## Oracle vs greenfield

| Situation                         | Use                                                              |
| --------------------------------- | ---------------------------------------------------------------- |
| Rebuilding beside this repo       | Read listed `src/doc/` pages; copy fixtures/tests when helpful   |
| Empty tree / no oracle            | Follow README + these phases; write equivalent tests per gate    |

Reference test file in this repo: [tests/smoke_test.cpp](../../tests/smoke_test.cpp). Phase gates name suites (`Geo`, `Globe`, `Tiles`, …) when present; greenfield agents should add equivalent coverage.

## Next

Start [01-scaffold.md](01-scaffold.md) in a new chat.

# Tutorials (guided rebuild)

Human lessons for rebuilding **flightsim** behavior phase by phase. Same ladder as the agent playbook; different voice.

| Track         | Path                                         | For                         |
| ------------- | -------------------------------------------- | --------------------------- |
| Tutorials     | This folder                                  | You, learning by building   |
| Agent rebuild | [agents/reproduce/](../../agents/reproduce/) | You + AI implementing a gate|

**Behavior match:** match [README.md](../../README.md) features and feel on **native and WASM every lesson**. File names need not match the oracle repo.

## How to follow

1. Read [00-intro.md](00-intro.md) and [agents/reproduce/_dual-target.md](../../agents/reproduce/_dual-target.md).
2. Do one lesson at a time; finish **Check yourself** (native **and** WASM) before the next.
3. Prefer writing tests before or with the feature (native gtest).
4. Optional: tag `tutorial/NN-done` after each lesson.
5. Optional agent assist: paste the Prompt from the linked `agents/reproduce/` phase.

## Lesson index

| Lesson | File                                                       | Builds                                      |
| ------ | ---------------------------------------------------------- | ------------------------------------------- |
| 00     | [00-intro.md](00-intro.md)                                 | Mental model, dual-target prereqs           |
| 01     | [01-scaffold.md](01-scaffold.md)                           | Window, WebGPU, ImGui (native + WASM)       |
| 02     | [02-geo.md](02-geo.md)                                     | Sphere ECEF + Web Mercator                  |
| 03     | [03-camera-orbit.md](03-camera-orbit.md)                   | Orbit camera                                |
| 04     | [04-static-globe.md](04-static-globe.md)                   | First textured Earth                        |
| 05     | [05-fetch-cache.md](05-fetch-cache.md)                     | HTTP + cache (both backends)                |
| 06     | [06-tile-select-lod.md](06-tile-select-lod.md)             | Selection, SSE LOD, fallbacks               |
| 07     | [07-decode-mesh-gpu.md](07-decode-mesh-gpu.md)             | Decode, mesh, upload budget                 |
| 08     | [08-elevation.md](08-elevation.md)                         | Terrain3D LERC heights                      |
| 09     | [09-sky-atmosphere-lighting.md](09-sky-atmosphere-lighting.md) | Sun, skybox, atmosphere                 |
| 10a    | [10a-fpv-gamepad.md](10a-fpv-gamepad.md)                   | FPV (+ gamepad native-only)                 |
| 10b    | [10b-prefs-session.md](10b-prefs-session.md)               | Cache/UI/session prefs                      |
| 10c    | [10c-histogram-curves.md](10c-histogram-curves.md)         | Viewport hist + RGB curves                  |
| 10d    | [10d-camera-path.md](10d-camera-path.md)                   | Record / replay / load tiles                |
| 10e    | [10e-clouds.md](10e-clouds.md)                             | Cloud shell                                 |

Author note: sections marked *Stub* are placeholders — see [_lesson-template.md](_lesson-template.md).

## Prereqs

- Windows + **Visual Studio 2026** ([windows-build.md](../../agents/conventions/windows-build.md))
- CMake, NuGet on `PATH`
- **emsdk** (≥ 4.0.10) from lesson 01 onward ([README](../../README.md) Emscripten)
- Comfortable with C++20

## Related

- Dual-target rules: [agents/reproduce/_dual-target.md](../../agents/reproduce/_dual-target.md)
- Product / build: [README.md](../../README.md)
- Architecture: [src/doc/architecture.md](../../src/doc/architecture.md)
- Doc style: [doc_style.md](../doc_style.md)

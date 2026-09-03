# Reproduce (behavior match)

Construction playbook for a developer + AI agent to rebuild **flightsim** behavior from a scaffold (or empty tree), phase by phase.

This is **not** day-to-day edit guidance. For that, use root [AGENTS.md](../../AGENTS.md) and [agents/README.md](../README.md).

Human lessons (same phase ladder, teaching voice): [docs/tutorials/](../../docs/tutorials/).

## Goal

**Behavior match:** the rebuilt app should match user-visible behavior in root [README.md](../../README.md) (controls, panels, streaming globe, elevation, sky/atmosphere/clouds, cache, prefs) on **both native Windows and Emscripten/WASM** at every phase.

| Match                            | Required?                                   |
| -------------------------------- | ------------------------------------------- |
| README features / controls       | Yes                                         |
| Native **and** WASM each phase   | Yes — see [_dual-target.md](_dual-target.md)|
| Streaming / LOD / elevation feel | Yes (manual + automated gates)              |
| File names, APIs, WGSL text      | No — prefer existing layout when convenient |
| Bit-identical tree               | No                                          |

Use [src/doc/architecture.md](../../src/doc/architecture.md) as the preferred design reference to reduce drift; diverge only when it still passes the phase gate.

## Roles

| Role  | Does                                                                        |
| ----- | --------------------------------------------------------------------------- |
| Human | Opens one phase chat, pastes the Prompt, runs native + WASM Verify, commits |
| Agent | Implements only that phase scope on **both** targets; stops at the gate     |

**One phase per agent chat.** Carry forward only the Freeze / Handoff notes.

## How to run

1. Read [00-overview.md](00-overview.md) and [_dual-target.md](_dual-target.md) once.
2. Open a new agent session.
3. Paste the **Prompt** block from the next unfinished phase file.
4. Human runs **Verify** (native build/tests + WASM build/manual).
5. Only then start the next phase.

If a gate fails on either target, stay on that phase.

## Phase index

| Phase | File                                                           | Outcome                                         |
| ----- | -------------------------------------------------------------- | ----------------------------------------------- |
| 00    | [00-overview.md](00-overview.md)                               | Rules, stack, dual-target done definition       |
| —     | [_dual-target.md](_dual-target.md)                             | Native + WASM verify template (every phase)     |
| 01    | [01-scaffold.md](01-scaffold.md)                               | Window, WebGPU clear, ImGui (native + WASM)     |
| 02    | [02-geo.md](02-geo.md)                                         | Sphere ECEF + Web Mercator                      |
| 03    | [03-camera-orbit.md](03-camera-orbit.md)                       | Orbit camera                                    |
| 04    | [04-static-globe.md](04-static-globe.md)                       | Textured sphere / first tile draw               |
| 05    | [05-fetch-cache.md](05-fetch-cache.md)                         | HTTP + RAM/disk (WinHTTP/SQLite + Workers/Cache Storage) |
| 06    | [06-tile-select-lod.md](06-tile-select-lod.md)                 | Horizon/frustum/SSE + fallbacks                 |
| 07    | [07-decode-mesh-gpu.md](07-decode-mesh-gpu.md)                 | Decode, mesh, upload budget                     |
| 08    | [08-elevation.md](08-elevation.md)                             | Terrain3D LERC heights                          |
| 09    | [09-sky-atmosphere-lighting.md](09-sky-atmosphere-lighting.md) | Sun, skybox, atmosphere                         |
| 10    | [10-features.md](10-features.md)                               | FPV, prefs, hist, path, clouds (gamepad native) |

## Always-on conventions (every phase)

Load when writing C++:

- [_dual-target.md](_dual-target.md)
- [ascii-source.md](../conventions/ascii-source.md)
- [file-naming.md](../conventions/file-naming.md)
- [docs/code_style.md](../../docs/code_style.md)
- Native build: [windows-build.md](../conventions/windows-build.md) (VS 2026 / v145)
- Tile HTTP: [tile-download.md](../conventions/tile-download.md) when touching downloads

Do not commit or push from the agent ([AGENTS.md](../../AGENTS.md)).

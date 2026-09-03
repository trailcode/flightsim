# 00 — Intro

## Goal

Know what you are building, how these tutorials relate to the agent playbook, and what “done” means for a behavior-match rebuild.

## Why

flightsim is an ECEF globe viewer: stream map tiles onto a sphere, optionally drape elevation, navigate with Orbit/FPV, and layer sky/atmosphere/clouds. Rebuilding it in order teaches the streaming pipeline without drowning in the full tree at once.

## You will learn

- Behavior match vs bit-identical clone
- **Native + WASM every phase** (not a final port)
- Phase gates (automated + manual on both targets)
- Where oracle docs live (`README`, `src/doc/`, `agents/reproduce/`)

## Concepts

- **ECEF** — Earth-centered coordinates for camera and meshes
- **Web Mercator tiles** — `{z}/{x}/{y}` imagery (and elevation) URLs
- **Render thread** — only place that touches WebGPU / ImGui; workers fetch and decode
- **Ancestor fallback** — show coarser tiles until fine ones are ready
- **Platform split** — WinHTTP/SQLite vs Workers/Cache Storage; same `src/`

Read: [architecture.md](../../src/doc/architecture.md) (skim), [_dual-target.md](../../agents/reproduce/_dual-target.md), [README.md](../../README.md) overview.

## Steps

1. Skim root README (imagery, lighting, panels, native + Emscripten build).
2. Skim [agents/reproduce/00-overview.md](../../agents/reproduce/00-overview.md) and [_dual-target.md](../../agents/reproduce/_dual-target.md).
3. Confirm VS 2026 / CMake / NuGet **and** emsdk.
4. Decide: greenfield empty folder vs learn beside this oracle repo.

## Check yourself

- [ ] You can explain behavior match in one sentence
- [ ] You know native generator is `Visual Studio 18 2026` and WASM uses emcmake
- [ ] You know GPU work stays on the poll/render thread
- [ ] You will verify **both** targets each lesson

## Common mistakes

- Starting at tiles/LOD before a window + geo + camera exist
- Finishing native then “adding WASM later”
- Treating `src/doc/` as a tutorial (it is current-code reference)
- Letting an agent jump multiple phases in one chat

## Stretch

Sketch the frame loop on paper (poll -> camera -> update tiles -> draw -> ImGui).

## Agent shortcut

[agents/reproduce/00-overview.md](../../agents/reproduce/00-overview.md) (read-only)

## Next

[01-scaffold.md](01-scaffold.md)

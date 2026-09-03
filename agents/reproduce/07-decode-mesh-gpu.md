# 07 — Decode, mesh, GPU upload

**Outcome:** Decode + ECEF meshes on CPU jobs; render-thread uploads under a budget — smooth streaming on native and WASM.

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 07 only.

Read first:
- agents/reproduce/07-decode-mesh-gpu.md
- agents/reproduce/_dual-target.md
- agents/conventions/tile-download.md (Job_cpu note)
- src/doc/job_cpu.md, decoder_imagery.md, mesh_terrain.md, globe_renderer.md

Goal:
- CPU job pool: decode JPEG/PNG; build sea-level ECEF mesh (wireframe indices optional)
- Native: worker threads; WASM: run jobs during poll (or equivalent non-blocking approach — match oracle)
- Done callbacks on render thread only; that thread creates GPU objects
- Cap GPU uploads per frame
- Cancel unneeded downloads when tiles leave the working set
- Neighbor smooth normals here or with elevation (prefer soon)

Out of scope: Terrain3D LERC, skybox.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                                   | Out       |
| ------------------------------------ | --------- |
| Job_cpu, decoder, mesh build, upload | LERC, sky |
| Upload budget + cancel downloads     | Histogram |

## Preferred reading

- [job_cpu.md](../../src/doc/job_cpu.md), [decoder_imagery.md](../../src/doc/decoder_imagery.md), [mesh_terrain.md](../../src/doc/mesh_terrain.md)
- [_dual-target.md](_dual-target.md)
- Tests: `Tiles.Mesh*`, `Tiles.JobCpu*`, `Tiles.TileContact*`

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim_tests.exe --gtest_filter=Tiles.Mesh*:Tiles.JobCpu*:Tiles.TileContact*
.\build\Release\flightsim.exe
```

- [ ] Fast pan/zoom usable; imagery sharpens without freezing UI

## Verify (WASM)

```powershell
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] Streaming remains responsive in browser; no worker/pthread tile download regression

## Freeze

- No WebGPU from download/decode worker threads

## Handoff

Phase 08: elevation on both targets.

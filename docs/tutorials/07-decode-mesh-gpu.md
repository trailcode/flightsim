# 07 — Decode, mesh, GPU upload

## Goal

Decode imagery and build ECEF meshes on CPU workers; upload to the GPU on the render thread under a per-frame budget so streaming stays smooth.

## Why

Decode + mesh are expensive. Doing them on the render thread freezes the UI; uncapped uploads hitch. This lesson is the production streaming shape.

## You will build

- CPU job pool (decode JPEG/PNG; build sea-level mesh; optional wireframe indices)
- Done callbacks only on render thread
- Cap GPU uploads per frame (cache pane control)
- Cancel unneeded downloads when tiles leave the working set
- Neighbor smooth normals now or with elevation (prefer soon)

## Concepts

*Stub.*

- Job_cpu vs HTTP pool (separate concerns)
- Upload budget as frame-time insurance
- Cancel queued vs discard in-flight results

Depth: [job_cpu.md](../../src/doc/job_cpu.md), [decoder_imagery.md](../../src/doc/decoder_imagery.md), [mesh_terrain.md](../../src/doc/mesh_terrain.md).

## Steps

*Stub.*

1. Add Job_cpu; prove completions on poll with a unit test.
2. Move decode off the render thread.
3. Build meshes on workers; upload on render thread.
4. Enforce max uploads per frame; tune default (~16).
5. Cancel downloads for untouched tiles.

## Check yourself

**Native:** `--gtest_filter=Tiles.Mesh*:Tiles.JobCpu*:Tiles.TileContact*` + exe.

**WASM:** rebuild + localhost checklist below.

- [ ] Fast pan/zoom stays usable
- [ ] Imagery sharpens without freezing ImGui
- [ ] Wireframe (if present) shows mesh grid
- [ ] Clear tiles (if UI) drops GPU/RAM and reloads

## Common mistakes

*Stub.*

- Creating `wgpu` objects on worker threads
- Unlimited uploads after a big zoom-in
- Never cancelling obsolete HTTP work

## Stretch

Stats pane: pending jobs, uploads this frame.

## Agent shortcut

[agents/reproduce/07-decode-mesh-gpu.md](../../agents/reproduce/07-decode-mesh-gpu.md)

## Next

[08-elevation.md](08-elevation.md)

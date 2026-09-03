# 10d — Camera path

## Goal

Record, save, load, and replay camera paths; log requested tile URLs; optionally Load tiles into the disk cache.

## Why

Paths are how you reproduce views and warm caches for demos or debugging streaming.

## You will build

- Record samples (eye/target/up) on an interval (default ~0.2 s)
- Save/load path file (native APPDATA path; WASM download/picker later)
- Replay with interpolation
- Log tile URLs to `camera_path_tiles.txt`
- Load tiles: fetch missing bodies into disk cache
- Manifest / path unit tests as applicable

## Concepts

*Stub.*

- Sampling vs keyframes
- Pose interpolation (watch up-vector flips)
- Using replay as a tile-request oracle

Depth: [camera_path.md](../../src/doc/camera_path.md), [tile_manifest.md](../../src/doc/tile_manifest.md).

## Steps

*Stub.*

1. In-memory sample list + record toggle.
2. Save/load text format; round-trip test.
3. Replay clock + interpolation.
4. During replay, log requested URLs.
5. Load tiles button walks the log/manifest.

## Check yourself

**Native:** path/manifest gtests + exe checklist.

**WASM:** record/replay; save/load via download/picker per README.

- [ ] Record -> stop -> replay follows the path
- [ ] Save/load survives restart/reload
- [ ] Replay produces a tile URL log
- [ ] Load tiles pulls missing bodies (persistent cache grows)

## Common mistakes

*Stub.*

- Recording every frame at 60 Hz (huge files)
- Replay that ignores dt / pauses when the window is stuck
- Load tiles blocking the UI with no progress feedback

## Stretch

Show path as a polyline debug overlay.

## Agent shortcut

Part of [agents/reproduce/10-features.md](../../agents/reproduce/10-features.md) (section E)

## Next

[10e-clouds.md](10e-clouds.md)

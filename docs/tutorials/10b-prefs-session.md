# 10b — Prefs and session

## Goal

Persist cache settings, UI chrome prefs, and session window/camera restore on native (APPDATA paths).

## Why

Users expect workers, disk cache size, and window pose to survive restarts. Keep formats simple and clamped.

## You will build

- Cache prefs (disk on/off, size GB, workers, uploads/frame, UI flags like Hide RAM / Total)
- UI prefs (alpha, fill, rounding, frame pad; hist-related fields if already present)
- Session prefs: window pos/size/maximized + camera eye/target/up
- Paths under `%LOCALAPPDATA%\flightsim\` (and imgui.ini)
- Round-trip + clamp unit tests

## Concepts

*Stub — fill when authoring the full lesson.*

- What belongs in cache vs session vs imgui.ini
- Off-screen window snap-back
- Clamping ranges (match README defaults)

Depth: [prefs_cache.md](../../src/doc/prefs_cache.md), [prefs_ui.md](../../src/doc/prefs_ui.md), [prefs_session.md](../../src/doc/prefs_session.md).

## Steps

*Stub.*

1. Define text formats; write failing round-trip tests.
2. Load on startup / save on change or exit.
3. Wire cache pane + UI pane controls.
4. Restore session camera/window; verify clamp.

## Check yourself

**Native:** prefs gtests + restart restores window/camera/cache knobs.

**WASM:** camera/prefs survive reload via localStorage (and Cache Storage for tiles from lesson 05).

- [ ] Change workers/uploads; restart; values stick (native)
- [ ] Restart/reload restores camera
- [ ] Corrupt/out-of-range values clamp safely

## Common mistakes

*Stub.*

- Writing prefs every frame (disk thrash)
- Restoring off-screen positions with no fixup
- Forgetting imgui.ini vs custom session file roles

## Stretch

“Reset prefs” button.

## Agent shortcut

Part of [agents/reproduce/10-features.md](../../agents/reproduce/10-features.md) (section C)

## Next

[10c-histogram-curves.md](10c-histogram-curves.md)

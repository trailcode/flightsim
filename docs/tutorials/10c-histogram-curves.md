# 10c — Histogram and curves

## Goal

Add viewport RGB histogram (ImGui pixels excluded) and per-channel piecewise curves that bake a display LUT.

## Why

Histogram and curves are the color-grading / analysis path. They also force a clean offscreen globe target before blit.

## You will build

- Histogram pane: Log, Pretty, Viewport overlay, Smooth, Fit
- curve R / G / B panes: breakpoints, drag, reset
- LUT applied to globe (and hist display)
- Unit tests for bake, smooth, fit, identity remap

## Concepts

*Stub.*

- Why ImGui must be excluded from the hist source
- Piecewise-linear curves -> 256-entry LUT
- Fit = black/white from occupied range (non-compounding)

Depth: [hist_viewport.md](../../src/doc/hist_viewport.md).

## Steps

*Stub.*

1. Offscreen color target for globe when hist/LUT active.
2. Compute histogram; draw pane.
3. Curve editors; bake LUT; blit through LUT.
4. Fit / Smooth / Pretty / Log behaviors.
5. Add `Hist.*` tests.

## Check yourself

**Native:** `--gtest_filter=Hist.*` + exe.

**WASM:** same hist/curves checklist in the browser.

- [ ] Histogram reacts to the 3D view, not ImGui chrome
- [ ] Curves stretch display; Reset restores channel
- [ ] Fit sets ends from data; second Fit does not compound wrongly
- [ ] Viewport overlay band optional and toggleable

## Common mistakes

*Stub.*

- Sampling the swapchain after ImGui has drawn
- Fit compounding on already-remapped bins
- Skipping identity fast-path (perf)

## Stretch

Persist Pretty/Alpha/Smooth with UI prefs (if not already).

## Agent shortcut

Part of [agents/reproduce/10-features.md](../../agents/reproduce/10-features.md) (section D)

## Next

[10d-camera-path.md](10d-camera-path.md)

# 10e — Clouds

## Goal

Add an optional cloud shell (default off) with README knobs: base/top, coverage, density, steps, wind, scale.

## Why

Clouds are a separate raymarch pass and easy to destabilize frame time. Ship them after lighting/atmosphere, default off.

## You will build

- Cloud shell enable flag (off by default)
- Raymarch 1-8 km shell with beer-lambert-style lighting + 2D coverage noise
- clouds ImGui pane + View menu visibility
- Pass order that samples depth correctly (see architecture frame loop)

## Concepts

*Stub.*

- Why clouds are a second pass (depth sample, no depth attach)
- Coverage noise vs density/steps tradeoffs
- Wind as UV scroll

Depth: [clouds.md](../../src/doc/clouds.md), [plans/clouds.md](../../src/doc/plans/clouds.md) if present.

## Steps

*Stub.*

1. Add clouds pane + uniforms; default disabled.
2. Implement raymarch pass; wire after globe depth.
3. Expose knobs; verify disable path is cheap.
4. Manual perf check at high steps.

## Check yourself

**Native and WASM:**

- [ ] Clouds off by default; enabling shows a shell
- [ ] Knobs change look (coverage/density/wind)
- [ ] Disabling restores prior performance ballpark
- [ ] No hard crash when toggling with atmosphere/skybox

## Common mistakes

*Stub.*

- Default-on clouds (surprises users / CI demos)
- Ignoring depth and painting through terrain
- Unbounded step counts

## Stretch

Temporal reprojection or cheaper noise LOD (optional).

## Agent shortcut

Part of [agents/reproduce/10-features.md](../../agents/reproduce/10-features.md) (section F)

## Next

Done — tutorial ladder complete (native + WASM verified each lesson).

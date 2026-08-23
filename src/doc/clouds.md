# Clouds (planetary shell)

Current behavior of the ECEF volumetric cloud deck. Shader and GPU objects live in [`globe_renderer.cpp`](../globe_renderer.cpp) (`c_cloud_shader_wgsl`, `create_cloud_pipeline_`, `draw_clouds`). Host pass split and ImGui **clouds** pane: [`main.cpp`](../main.cpp). Next-pass list: [plans/clouds.md](plans/clouds.md). Overview: [architecture.md](architecture.md).

Maintainers: update this file when the shell radii, lighting, noise, or compositing change.

## What it is

A raymarched **spherical shell** between `Rp + base` and `Rp + top` (defaults 1 km / 8 km). Not a local AABB. Density is 2D wrapping coverage noise on lon/lat (pole pinch) with a vertical fade; lighting is beer-lambert in-scatter, nested sun march, and dual Henyey-Greenstein. Off by default (GPU cost).

Draw path:

1. Pass 1: sky, tiles, Karman atmosphere, debug (`Globe_renderer::draw`). Depth is `Depth32Float` and sampleable.
2. Pass 2: load color, no depth attach; `textureLoad` depth; march `min(shell slab, terrain)`. Premultiplied `One / OneMinusSrcAlpha` with `rgb = inscatter`, `a = 1 - T`.
3. Pass 3: ImGui (load color + load depth). If **Clouds** is off, ImGui stays in pass 1.

In-scatter uses `(T - T_next) * light * phase`, not `density * step_meters` (that blows out to opaque white from orbit). The sun march returns the darkness floor when the planet occults the sun.

Noise: 256^2 R8 value+Worley generated at `init` (no shipped texture). Wind offsets lon UV with `glfwGetTime()`.

## ImGui **clouds** pane

**View** -> **clouds**. Knobs: `set_clouds_enabled` and the `set_cloud_*` setters.

| Control        | Role                                              |
| -------------- | ------------------------------------------------- |
| Clouds         | Enable the second-pass march (default off)        |
| Base / Top     | Shell heights above the WGS84 sphere (km)         |
| Coverage       | Density threshold; lower = more overcast          |
| Density        | Multiplier after the threshold                    |
| View steps     | View-ray samples (4-24, default 16)               |
| Light steps    | Nested sun samples (1-6, default 4)               |
| Wind           | Coverage UV drift                                 |
| Scale          | Equator wraps of the coverage map (default 16)    |

## Credits

This pass reimplements a well-known real-time cloud lighting model. It does **not** copy [Clouds-URP](https://github.com/Parrot222/Clouds-URP) (no license) or any Unity assets.

| Person / work | Role |
| ------------- | ---- |
| [Henyey and Greenstein](https://ui.adsabs.harvard.edu/abs/1941ApJ....93...70H) (1941) | Dual-lobe phase used for forward/back scatter |
| [Andrew Schneider](https://www.guerrilla-games.com/read/the-real-time-volumetric-cloudscapes-of-horizon-zero-dawn) (Guerrilla, SIGGRAPH 2015; Nubis) | Production volumetric cloudscapes (Horizon Zero Dawn); the usual industry reference for density, weather, and lighting |
| [Sebastien Hillaire](https://sebh.github.io/) (Frostbite / SIGGRAPH) | Physically based sky, atmosphere, and clouds; multiple-scattering and aerial perspective beyond this first pass |
| [Sebastian Lague](https://www.youtube.com/watch?v=4QOcCGI6xOU) | Coding Adventure: Clouds -- AABB raymarch, beer-lambert, nested light march, HG phase (the tutorial this shader follows, adapted to a spherical shell) |

Related viewing: [Clouds-URP demo](https://www.youtube.com/watch?v=bhW_OYuQ33k) (URP AABB blit; not the source we ship).

## Related

| Doc                                          | Notes                                      |
| -------------------------------------------- | ------------------------------------------ |
| [globe_renderer.md](globe_renderer.md)       | Draw order, depth format, public API       |
| [plans/clouds.md](plans/clouds.md)           | Gaps and next pass                         |
| [plans/atmosphere.md](plans/atmosphere.md)   | Karman shell the clouds composite over     |
| [main.md](main.md)                           | **clouds** pane and pass split             |

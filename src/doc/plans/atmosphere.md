# Plan: Karman-shell atmosphere

First-pass sky and limb for the ECEF globe. **Shipped and usable; look and physics still need a later pass.** Current draw/UI notes: [globe_renderer.md](../globe_renderer.md). This file is the plan (why, what landed, what to do next).

## Goal

Treat the FAI / ISO Karman line (100 km) as an **outer atmosphere sphere** of radius `R + 100 km` (`geo::c_earth_radius` + `globe::c_karman_line_m`).

- Camera **inside** the shell: scattering sky (not the space cubemap as the whole sky).
- Camera **outside**: NASA star cubemap plus a **blue limb** on rays that graze the shell and miss the planet.

Model after Sean O'Neil, GPU Gems 2 ch. 16 ([Accurate Atmospheric Scattering](https://developer.nvidia.com/gpugems/gpugems2/part-ii-shading-lighting-and-shadows/chapter-16-accurate-atmospheric-scattering)): inner radius planet, outer radius atmosphere; **SkyFromAtmosphere** vs **SkyFromSpace**. Do **not** take on Bruneton/Hillaire precomputed multiple scattering until this look is solid.

## Why not a mesh halo

A unit-sphere mesh scaled to `Ra` (the lock-tile ghost Earth path) is too coarse for a 100 km shell. From high orbit the shell is a fraction of a degree; 64x32 facets would make a polygonal ring. Same as other globes: **raymarch the shell on a fullscreen triangle**, not tessellate it.

## What landed

Draw order in `Globe_renderer::draw`:

1. Star cubemap (`draw_sky_`) -- depth always, no write. Weight `sky_space_factor` fades **80-100 km** (`c_sky_star_fade_start_m` .. `c_karman_line_m`) so stars do not punch through daytime sky.
2. Optional lock-tile ghost Earth, then terrain tiles (depth write).
3. Atmosphere (`draw_atmosphere_`) -- blend, depth `LessEqual`, no depth write. Fullscreen clip `z = 1` so empty sky passes and tiles occlude.

Shader (`c_atm_shader_wgsl` in `globe_renderer.cpp`):

| Step            | Behavior                                                                     |
| --------------- | ---------------------------------------------------------------------------- |
| View ray        | Same `inv_vp` reconstruct as the sky pass (RTE camera at origin)             |
| Shell           | Ray-sphere at `planet_rte = -eye`, radius `Ra`                               |
| Planet miss     | Rays that hit `Rp` return alpha 0 (tiles own the disk; no aerial haze)       |
| Density         | `exp(-h / H)`, `H = 8.5 km` (`c_atm_scale_height_m`)                         |
| March           | 8 view samples; 4-sample optical depth toward the sun                        |
| Night           | Sample skipped if the sun ray hits the planet first                          |
| Inside vs out   | Uniform `params.z`; glow scale `k` is 1 inside, 3.5 outside                  |
| Color           | Tuned blue dome + 2x Rayleigh `beta` + phase; not a full in-scatter integral |

ImGui (**flightsim**): **Atmosphere** (default on), Inside/Outside Karman readout, Stars % (80-100 km). Knobs: `set_atm_enabled`, `camera_inside_atmosphere`.

Sun direction is the existing **Sun offset** (camera longitude), not a real ephemeris.

### Files

| Piece                   | Where                                             |
| ----------------------- | ------------------------------------------------- |
| Constants / API         | `src/globe_renderer.h`                            |
| WGSL + pipeline + draw  | `src/globe_renderer.cpp` (`create_atm_pipeline_`) |
| UI                      | `src/main.cpp`                                    |
| Current-behavior note   | [globe_renderer.md](../globe_renderer.md)         |

### Leftover / unused

`Sky_theme` setters and `c_atm_scatter_alt_m` (20 km) are unused by the draw path after the old procedural sky blend was removed. Either wire them in on a later pass or delete them then.

## Known gaps

These are why this is a plan, not a finished renderer:

- **Look:** zenith/horizon brightness and limb width are hand-tuned (`glow`, `k`, clamped Rayleigh). Day sky can read flat; the limb can be too fat or too faint depending on range.
- **Compositing:** cubemap is a previous opaque pass (`rgb * map_w`), then atmosphere lerps with `SrcAlpha`. Physically this should be `L = stars * T_view + inscatter` in **one** pass (per-channel transmittance).
- **No aerial perspective** on terrain (planet-hitting rays discarded). Real globes tint the disk toward the horizon.
- **Single scatter only**, 8x4 samples, no Mie (sun glow / white-ish limb), no ozone.
- **Night inside the shell** is near-black (stars gated off until 80 km). Ground night should show stars through a thin `T_view`.
- **Sphere vs mesh:** sea-level `Rp` vs Terrain3D heights; depth test hides most mismatch, not all at the silhouette.
- **Float RTE:** planet center as `float3(-eye)` is fine at Earth scale; revisit if the camera model changes.
- **No tests** for inside/outside, ray-sphere, or `sky_space_factor`.

## Next work (later)

Order is a suggestion; pick by visual pain.

1. **One-pass sky:** cubemap sample + optical depth in the atmosphere shader (`inscatter + map * T`). Restore stars at night from inside without a 80 km hard gate.
2. **Retune** limb from a few camera ranges (low alt, ~20 km, ~80 km, LEO, high orbit) before adding more physics.
3. **O'Neil optical-depth LUT** (or a 1D density table) instead of nested 4-sample sun marches; keep the fullscreen ray, not a mesh.
4. **Aerial perspective** on the globe: either march to the planet hit and blend, or a post pass that reads depth. Do not wash out World Imagery.
5. **Mie** (small `g`) for the sun disk / inner limb; optional ozone for the blue-to-teal limb.
6. **Multiple scattering** only if (1)-(5) still look empty at zenith (Hillaire 2020 / Bruneton 2008 is a large dependency).
7. Clean up unused sky-theme API or reuse it for day/dusk/night presets once compositing is honest.

## References

- O'Neil, GPU Gems 2 ch. 16 (inside vs outside shaders, scale height, Rayleigh phase).
- Nishita et al., display of the Earth from outer space (the usual citation behind O'Neil).
- Bruneton & Neyret 2008 / Hillaire 2020 -- precomputed atmosphere; **out of scope** until the Karman shell look is accepted.

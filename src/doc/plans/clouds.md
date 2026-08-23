# Plan: Planetary volumetric clouds

First-pass cloud *deck* for the ECEF globe. **Shipped and usable; look is patchy stratus, not a weather system.** Current draw/UI notes: [globe_renderer.md](../globe_renderer.md). This file is the plan (why, what landed, what to do next).

## Goal

A spherical shell of volumetric clouds between two radii (`Rp + base`, `Rp + top`, defaults 1 km / 8 km) that works from cockpit altitude and from orbit. Lighting follows the Clouds-URP / Sebastian Lague model (beer-lambert view transmittance, nested sun march, dual Henyey-Greenstein). Geometry is **not** Unity's local AABB.

Do **not** copy [Clouds-URP](https://github.com/Parrot222/Clouds-URP) files (no license). Noise is generated at `Globe_renderer::init`.

## Why a second pass

Atmosphere draws at clip `z = 1` and uses the depth test, so it never appears on the terrain disk. Clouds **must** draw on terrain pixels (the layer sits in front of the ground). WebGPU cannot sample `depth24plus`, and cannot sample a texture that is the current depth attachment.

So:

1. Depth buffer is `Depth32Float` with `RenderAttachment | TextureBinding`.
2. Pass 1: sky, tiles, atmosphere, debug (`Globe_renderer::draw`).
3. Pass 2: load color, no depth attach, sample depth, march the shell (`draw_clouds`).
4. Pass 3: ImGui (load color + load depth).

Premultiplied blend `One / OneMinusSrcAlpha` with `rgb = lightEnergy * tint`, `a = 1 - T` (no scene-color blit).

## What landed

Shader (`c_cloud_shader_wgsl` in `globe_renderer.cpp`):

- View ray: same `inv_vp` reconstruct as sky/atmosphere (RTE camera at origin).
- Container: first shell slab (below / inside / above the layer).
- Density: height fade in `[base, top]` times 2D wrapping value+Worley noise on lon/lat (pole pinch).
- March: 16 view x 4 light by default (capped 24 / 6); IGN jitter instead of a blue-noise texture.
- Lighting: beer-lambert in-scatter `(T - T_next) * light * phase` (not `density * step_m`, which blows out to opaque white from orbit).
- Occlusion: `textureLoad` depth; clear depth (`>= 0.999`) means no terrain hit. Sun march returns the darkness floor if the planet occludes the sun.

ImGui (**flightsim**): **Clouds** (default off), base/top km, coverage threshold, density, view/light steps, wind, scale. Knobs: `set_clouds_enabled` and the `set_cloud_*` setters.

Sun direction is the existing **Sun offset**.

### Files

| Piece                  | Where                                               |
| ---------------------- | --------------------------------------------------- |
| Constants / API        | `src/globe_renderer.h`                              |
| WGSL + pipeline + draw | `src/globe_renderer.cpp` (`create_cloud_pipeline_`) |
| Two-pass host          | `src/main.cpp`                                      |
| Current-behavior note  | [globe_renderer.md](../globe_renderer.md)           |

## Known gaps

- **Look:** 2D coverage only; no 3D detail erosion, so the deck reads as stratus / fog banks, not cumulus.
- **Poles:** lon/lat UV pinches.
- **Compositing:** clouds sit on top of the Karman shell, not inside `T_view * inscatter`.
- **Far-side limb:** from space, only the first shell slab is marched (near deck, not the far side of a grazing chord).
- **Cost:** nested marches are GPU-bound; default off. Half-res + upsample is not in this pass.
- **No tests** for slab intervals or density fade.

## Next work (later)

1. Half-resolution cloud target and bilateral upsample.
2. 3D detail noise (erosion) and a cheap weather/coverage map that is not a single wrapping 2D texture.
3. Fold clouds into the atmosphere integral (or at least apply `T_cloud` to the limb).
4. Temporal reprojection / blue-noise dither if 16 steps still band.

## References

- Lague, Coding Adventure: Clouds.
- Hillaire, Physically Based Sky, Atmosphere and Clouds (beyond this first pass).

# `hist::Viewport_hist`

Developer reference for the GPU RGB histogram of the 3D viewport (no ImGui pixels) and the display-stretch LUT. API: [`hist_viewport.h`](../hist_viewport.h), [`hist_viewport.cpp`](../hist_viewport.cpp).

Maintainers: update this file when the offscreen scene target, compute bins, plot texture, LUT, or blit path change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md). Host wiring: [main.md](main.md).

## Role

When the ImGui **histogram** pane is open, or the RGB stretch is not identity, `main` draws globe (+ clouds) into a sampleable offscreen color texture matching the swapchain size and format.

A compute pass bins every pixel into 256 R/G/B counts (displayed 8-bit; linear samples are encoded back to sRGB when the surface is sRGB, then the RGB stretch LUT is applied). A second pass Gaussian-smooths those bins (**Smooth** radius, 0 is a copy). A small RGBA8 plot texture (256x128) draws overlapping R/G/B bars, or **Pretty** filled curves with a transparent background. The histogram matches the stretched globe, not the pre-LUT scene.

`main` blits the scene to the surface (applying the 256-entry RGB LUT). When **Pretty** is on, a blended overlay stretches the plot across the bottom of the view. ImGui samples the plot with `ImGui::Image` / `ImageWithBg`. There is no framebuffer readback. **Fit** copies the 768 bin counts (not pixels) to build stretch curves.

When the histogram pane is closed **and** the LUT is identity, `main` keeps the previous path (globe / clouds / ImGui on the swapchain; no extra blit).

## `Rgb_curves`

Independent piecewise-linear R/G/B breakpoints in 0-1. Identity is two points `(0,0)` and `(1,1)` per channel. Endpoints stay (y movable, x locked). Interior points can be added, moved, or deleted (`add_point` / `move_point` / `delete_point`). `reset_channel` restores one channel; `reset_linear` restores all three. `replace_channel` loads a sorted point list. `bake` writes a 256x1 RGBA LUT (A=255). The **curve R**, **curve G**, and **curve B** panes each edit one channel; **Fit** on **histogram** calls `fit_curves_from_bins` (smoothed CDF, percentile clip) then `upload_lut`.

The blit shader converts the scene to display 8-bit (same as the histogram), looks up the LUT per channel, then converts back to linear when the surface is sRGB.

## API

| Method                                              | Role                                                              |
| --------------------------------------------------- | ----------------------------------------------------------------- |
| `init(device, surface_format, depth_format, error)` | Pipelines, bin buffer, plot texture, identity LUT                 |
| `ensure_scene(w, h)`                                | Recreate offscreen color if the framebuffer size changed          |
| `scene_view()`                                      | Color attachment for globe / clouds                               |
| `plot_view()`                                       | `ImTextureID` for the pane                                        |
| `encode(encoder, opts)`                             | Clear bins, histogram, smooth, reduce max, draw plot              |
| `blit(pass)`                                        | Fullscreen copy of the scene with LUT onto the surface            |
| `overlay(pass)`                                     | Pretty plot blended onto the bottom of the surface                |
| `upload_lut(lut)`                                   | Write the 256x1 RGBA LUT texture                                  |
| `request_bins_copy` / `poll_readback` / `take_bins` | Optional 768-count copy for **Fit**                               |
| `shutdown()`                                        | Release GPU objects                                               |

**Log** (histogram pane checkbox) scales bar height with `log(1+count)` in the plot shader only. **Pretty** draws filled translucent curves and blends them with the scene. **Smooth** is a Gaussian radius in bins. **Fit** writes stretch curves from the current RGB histograms.

## Related

| Doc                                    | Notes                                    |
| -------------------------------------- | ---------------------------------------- |
| [main.md](main.md)                     | View menu, panes, pass split             |
| [globe_renderer.md](globe_renderer.md) | Globe / clouds still take a pass encoder |
| [architecture.md](architecture.md)     | Frame loop                               |
| [prefs_ui.md](prefs_ui.md)             | UI / Pretty / Smooth persist             |

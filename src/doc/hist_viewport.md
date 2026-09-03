# `hist::Viewport_hist`

Developer reference for the GPU RGB histogram of the 3D viewport (no ImGui pixels) and the display-stretch LUT. API: [`hist_viewport.h`](../hist_viewport.h), [`hist_viewport.cpp`](../hist_viewport.cpp).

Maintainers: update this file when the offscreen scene target, compute bins, plot texture, LUT, or blit path change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md). Host wiring: [main.md](main.md).

## Role

When the ImGui **histogram** pane is open, or the RGB stretch is not identity, `main` draws globe (+ clouds) into a sampleable offscreen color texture matching the swapchain size and format.

A compute pass bins every pixel into 256 R/G/B counts of the unstretched scene (displayed 8-bit; linear samples are encoded back to sRGB when the surface is sRGB). A remap pass scatters those counts through the RGB stretch LUT so the plot matches the stretched globe. A second pass Gaussian-smooths the remapped bins (**Smooth** radius, 0 is a copy). A small RGBA8 plot texture (256x128) draws overlapping R/G/B bars, or **Pretty** filled curves with a transparent background.

`main` blits the scene to the surface (applying the 256-entry RGB LUT). When **Viewport** is on, a blended overlay stretches the plot across the bottom of the view (filled/transparent plot style, same as **Pretty**). ImGui samples the plot with `ImGui::Image` / `ImageWithBg`. There is no framebuffer readback. **Fit** copies the unstretched 768 bin counts (not the remapped plot) to build stretch curves. Pressing **Fit** again uses the same source histogram, not the last breakpoints.

When the histogram pane is closed **and** the LUT is identity, `main` keeps the previous path (globe / clouds / ImGui on the swapchain; no extra blit).

## `Rgb_curves`

Independent piecewise-linear R/G/B breakpoints in 0-1. Identity is two points `(0,0)` and `(1,1)` per channel. Endpoints stay (y movable, x locked). Interior points can be added, moved, or deleted (`add_point` / `move_point` / `delete_point`). `reset_channel` restores one channel; `reset_linear` restores all three. `replace_channel` loads a sorted point list. `bake` writes a 256x1 RGBA LUT (A=255). The **curve R**, **curve G**, and **curve B** panes each edit one channel; **Fit** on **histogram** calls `fit_curves_from_bins` (occupied min/max bins as black/white points) then `upload_lut`.

The blit shader converts the scene to display 8-bit (same as the histogram), looks up the LUT per channel, then converts back to linear when the surface is sRGB.

## API

| Method                                              | Role                                                              |
| --------------------------------------------------- | ----------------------------------------------------------------- |
| `init(device, surface_format, depth_format, error)` | Pipelines, bin buffer, plot texture, identity LUT                 |
| `ensure_scene(w, h)`                                | Recreate offscreen color if the framebuffer size changed          |
| `scene_view()`                                      | Color attachment for globe / clouds                               |
| `plot_view()`                                       | `ImTextureID` for the pane                                        |
| `encode(encoder, opts)`                             | Clear bins, histogram source, LUT-remap for plot, smooth, draw    |
| `blit(pass)`                                        | Fullscreen copy of the scene with LUT onto the surface            |
| `overlay(pass)`                                     | Blend plot on the view bottom when **Viewport** is on             |
| `upload_lut(lut)`                                   | Write the 256x1 RGBA LUT texture                                  |
| `request_bins_copy` / `poll_readback` / `take_bins` | Copy unstretched 768 counts for **Fit**                           |
| `shutdown()`                                        | Release GPU objects                                               |

**Log** (histogram pane checkbox) scales bar height with `log(1+count)` in the plot shader only. **Pretty** draws filled translucent curves in the pane. **Viewport** blends the plot onto the 3D view (uses the filled plot so the HUD is not an opaque band). **Smooth** is a Gaussian radius in bins. **Fit** sets each channel to a min/max levels stretch: black at the first occupied bin, white at the last (optional Smooth on the source bins). Empty channels stay identity.

## Related

| Doc                                    | Notes                                    |
| -------------------------------------- | ---------------------------------------- |
| [main.md](main.md)                     | View menu, panes, pass split             |
| [globe_renderer.md](globe_renderer.md) | Globe / clouds still take a pass encoder |
| [architecture.md](architecture.md)     | Frame loop                               |
| [prefs_ui.md](prefs_ui.md)             | UI / Pretty / Viewport / Smooth persist  |

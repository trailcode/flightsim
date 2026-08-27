# `hist::Viewport_hist`

Developer reference for the GPU RGB histogram of the 3D viewport (no ImGui pixels). API: [`hist_viewport.h`](../hist_viewport.h), [`hist_viewport.cpp`](../hist_viewport.cpp).

Maintainers: update this file when the offscreen scene target, compute bins, plot texture, or blit path change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md). Host wiring: [main.md](main.md).

## Role

When the ImGui **histogram** pane is open, `main` draws globe (+ clouds) into a sampleable offscreen color texture matching the swapchain size and format. A compute pass bins every pixel into 256 R/G/B counts (displayed 8-bit; linear samples are encoded back to sRGB when the surface is sRGB). A second dispatch stores the max count. A small RGBA8 plot texture (256x128) draws overlapping R/G/B bars (yellow / cyan / magenta / white where they overlap). `main` blits the scene to the surface, then ImGui samples the plot with `ImGui::Image`. There is no framebuffer readback.

When the pane is closed, `main` keeps the previous path (globe / clouds / ImGui on the swapchain; no extra blit).

## API

| Method                                              | Role                                                      |
| --------------------------------------------------- | --------------------------------------------------------- |
| `init(device, surface_format, depth_format, error)` | Pipelines, bin buffer, plot texture                       |
| `ensure_scene(w, h)`                                | Recreate offscreen color if the framebuffer size changed  |
| `scene_view()`                                      | Color attachment for globe / clouds                       |
| `plot_view()`                                       | `ImTextureID` for the pane                                |
| `encode(encoder, log_scale)`                        | Clear bins, histogram, reduce max, draw plot              |
| `blit(pass)`                                        | Fullscreen copy of the scene onto the surface             |
| `shutdown()`                                        | Release GPU objects                                       |

**Log** (pane checkbox) scales bar height with `log(1+count)` in the plot shader only.

## Related

| Doc                                        | Notes                                          |
| ------------------------------------------ | ---------------------------------------------- |
| [main.md](main.md)                         | View menu, pane, pass split                    |
| [globe_renderer.md](globe_renderer.md)     | Globe / clouds still take a pass encoder       |
| [architecture.md](architecture.md)         | Frame loop                                     |

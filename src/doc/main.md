# `main.cpp`

Developer reference for the host app: GLFW window, WebGPU device/surface, Dear ImGui, camera input, and the render pass that draws the globe. Entry point: [`main.cpp`](../main.cpp).

Maintainers: update this file when startup, the frame loop, or ImGui/host wiring change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md) (`arch`).

## Owns

- `camera::Globe_camera`
- `globe::Globe_renderer`
- `hist::Viewport_hist`
- Global WebGPU handles (`WGPUInstance` / device / surface / queue) and surface size
- Session restore: GLFW client rect + ECEF camera pose ([prefs_session.md](prefs_session.md))

## Startup

1. Init GLFW (`GLFW_NO_API`). Load **session** prefs ([prefs_session.md](prefs_session.md)). Native: create a hidden window at the saved client size/pos (or `1280 *` monitor scale), restore maximized, then `glfwShowWindow` after WebGPU init.
2. `init_wgpu_` -- adapter/device/surface; configure swapchain format.
3. ImGui context + GLFW/WebGPU backends (docking on; multi-viewport off -- not supported by `imgui_impl_wgpu`). Native `io.IniFilename` is `%LOCALAPPDATA%\flightsim\imgui.ini`.
4. `Globe_renderer::init` with the negotiated surface format.
5. `hist::Viewport_hist::init` with the surface and depth formats.
6. Construct `Globe_camera`; apply saved ECEF pose when `has_pose`.
7. Load basemap catalog via `load_basemaps_or_default_` (`tiles::load_basemap_config`, else built-in Esri + OSM).
8. Load **cache** pane prefs ([prefs_cache.md](prefs_cache.md)); missing file keeps first-run defaults (**Total** and **Hide RAM** on).
9. Load **UI** pane prefs ([prefs_ui.md](prefs_ui.md)); missing file keeps the scaled ImGui dark theme.

## Frame loop

Native: `while (!glfwWindowShouldClose)`. Emscripten: `EMSCRIPTEN_MAINLOOP_*` stub.

Per frame:

1. Poll GLFW; acquire surface texture; ImGui NewFrame.
2. If a camera path is not replaying: drive camera from the **Camera mode** in **flightsim**. **Orbit** (default): LMB pan/arcball, RMB tilt/spin, scroll/MMB zoom when ImGui does not want the mouse. Pan, tilt, and zoom pick elevated tile meshes at gesture start (sea-level sphere fallback). A yellow 7px Phong sphere marks the grab while RMB tilt or MMB zoom dragging. **Arrow keys pan** (on by default) maps Up/Down/Left/Right to `orbit_about_origin` (Earth-center; no screen pick). Arrows are ignored while typing or a popup is open. **WASD** use the same pan in **Orbit** (not gated by the checkbox). **Z** / **X** call `roll_about_radial` (Earth-center -> eye). Keyboard pan uses smoothed `1/FPS`, `camera.range()` (1.0 at 1000 km, clamped), and **Keyboard speed** (default 0.65; **Shift** halves it). Z/X roll uses the same FPS and speed, not altitude (90 deg/s at speed 1.0). **FPV**: click the view (not over ImGui) to capture the mouse (`look_fpv`); **Esc** releases. **Ctrl** + mouse X calls `roll_about_radial`. **WASD** call `translate_fpv` (Shift = 4x **Keyboard speed**). Native Xbox/standard gamepad (GLFW): L-stick analog pan/fly, **LT** multiplies stick 1-4x, R-stick look (FPV) or tilt/spin (Orbit; **LB**/Shift = camera-to-pick), **RT** analog zoom in (Orbit), D-pad pans in Orbit.
3. ImGui **flightsim** (basemap, **Camera mode**, LoD / elevation / sun / sky / atmosphere / debug; **View** toggles visibility). **clouds** (shell on/off, base/top, coverage, density, steps, wind, scale). **osm buildings** (experimental OSM 3D landmark toggle and **Fly to** list; [buildings_osm.md](buildings_osm.md)). **camera** (eye lat/lon, alt/tilt, near/far, **Arrow keys pan**, **Keyboard speed**, path **Record** / **Replay** / **Save** / **Load** / **Load tiles**). **Stats** (FPS, zoom, tiles drawn/cull, GPU mesh res). **histogram** (RGB plot of the 3D viewport; **Log**, **Pretty**, **Viewport**, **Smooth**, **Fit**). **UI** (window alpha, fill, rounding, frame pad). **curve R** / **curve G** / **curve B** (one display-stretch pane per channel; **Reset** restores that channel). **cache** (RAM working set, Rasters/Elevation hit-miss, **Total**, **Hide RAM**, **Clear hits**, **Disk cache**, **Disk cache size**, workers, **GPU uploads / frame**, **Clear tiles**, **Clear cache**; knobs persist). Attribution stays on **flightsim**.
4. Camera path tick (sample while recording, or interpolate pose while replaying) then `renderer.update(camera)`.
5. Begin color+depth pass -> `renderer.draw`. If **histogram** is open or the RGB LUT is not identity: globe (+ **Clouds**) to an offscreen color target, optional `Viewport_hist::encode`, blit with LUT to the surface, optional `overlay` when **Viewport** is on, then ImGui. If that path is off and **Clouds** is on: end pass, `draw_clouds` (load color, sample depth), then ImGui in a load pass; else ImGui in the first pass. Submit; `wgpuSurfacePresent` on native only.

## Design notes

- GPU and ImGui run only on the render thread (same thread that calls `Http_client::poll` inside `update`). Decode, mesh, and normal stitch run on `Job_cpu`; GPU uploads stay here.
- Font / DPI scaling differs native vs WASM so CSS-pixel DisplaySize + FramebufferScale are not double-counted on Emscripten.
- WASM OSM basemap may 403 (browsers cannot set a custom User-Agent); the panel shows a warning when that basemap is selected.

## Related

| Doc                                        | Notes                                         |
| ------------------------------------------ | --------------------------------------------- |
| [globe_camera.md](globe_camera.md)         | Input semantics                               |
| [camera_path.md](camera_path.md)           | Record / replay                               |
| [tile_manifest.md](tile_manifest.md)       | Replay tile URL log / **Load tiles**          |
| [globe_renderer.md](globe_renderer.md)     | `update` / `draw`                             |
| [hist_viewport.md](hist_viewport.md)       | Viewport RGB histogram and display-stretch LUT |
| [clouds.md](clouds.md)                     | Cloud shell, **clouds** pane, credits         |
| [buildings_osm.md](buildings_osm.md)       | Experimental OSM 3D landmarks pane            |
| [plans/clouds.md](plans/clouds.md)         | Cloud shell next pass                         |
| [prefs_ui.md](prefs_ui.md)                 | UI pane persist                                |
| [prefs_cache.md](prefs_cache.md)           | Cache pane persist                            |
| [prefs_session.md](prefs_session.md)       | Window geometry + camera pose                 |
| [basemap_config.md](basemap_config.md)     | Catalog load                                  |

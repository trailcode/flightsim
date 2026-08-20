# `main.cpp`

Developer reference for the host app: GLFW window, WebGPU device/surface, Dear ImGui, camera input, and the render pass that draws the globe. Entry point: [`main.cpp`](../main.cpp).

Maintainers: update this file when startup, the frame loop, or ImGui/host wiring change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md) (`arch`).

## Owns

- `camera::Globe_camera`
- `globe::Globe_renderer`
- Global WebGPU handles (`WGPUInstance` / device / surface / queue) and surface size

## Startup

1. Init GLFW (`GLFW_NO_API`), create window (scaled by monitor content scale on native).
2. `init_wgpu_` -- adapter/device/surface; configure swapchain format.
3. ImGui context + GLFW/WebGPU backends (docking on; multi-viewport off -- not supported by `imgui_impl_wgpu`).
4. `Globe_renderer::init` with the negotiated surface format.
5. Load basemap catalog via `load_basemaps_or_default_` (`tiles::load_basemap_config`, else built-in Esri + OSM).

## Frame loop

Native: `while (!glfwWindowShouldClose)`. Emscripten: `EMSCRIPTEN_MAINLOOP_*` stub.

Per frame:

1. Poll GLFW; acquire surface texture; ImGui NewFrame.
2. If ImGui does not want the mouse: drive camera (LMB pan/arcball, RMB tilt/spin, scroll/MMB zoom). Pan, tilt, and zoom pick elevated tile meshes at gesture start (sea-level sphere fallback). A yellow 7px Phong sphere marks the grab while RMB tilt or MMB zoom dragging. **Arrow keys pan** (on by default) maps Up/Down/Left/Right to the opposite arcball of LMB drag in that direction (viewport-center pick); ImGui keyboard nav is off while that option is on unless a widget is active or text input is focused. **Z** / **X** call `roll_about_radial` (Earth-center -> eye). Keyboard pan/roll step uses smoothed `1/FPS`, scales with `camera.range()` (1.0 at 1000 km, clamped), and **Keyboard speed**.
3. ImGui **flightsim** panel (camera/LOD stats, basemap combo, LoD / **Apply elevation** / Elevation LoD / Sun offset / **Skybox** / **Atmosphere**, debug toggles including wireframe, **Arrow keys pan**, **Keyboard speed**). ImGui **cache** pane (property table: RAM working set, Rasters/Elevation frame hit-miss, optional **Total** totals, **Hide RAM**, **Disk cache**, worker threads, **GPU uploads / frame**, Clear tiles). Status line notes World Imagery + Terrain3D elevation.
4. `renderer.update(camera)`.
5. Begin color+depth pass -> `renderer.draw` -> ImGui draw data -> submit; `wgpuSurfacePresent` on native only.

## Design notes

- GPU and ImGui run only on the render thread (same thread that calls `Http_client::poll` inside `update`).
- Font / DPI scaling differs native vs WASM so CSS-pixel DisplaySize + FramebufferScale are not double-counted on Emscripten.
- WASM OSM basemap may 403 (browsers cannot set a custom User-Agent); the panel shows a warning when that basemap is selected.

## Related

- [globe_camera.md](globe_camera.md) -- input semantics
- [globe_renderer.md](globe_renderer.md) -- update/draw
- [basemap_config.md](basemap_config.md) -- catalog load

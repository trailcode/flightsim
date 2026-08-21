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
2. If ImGui does not want the mouse and a camera path is not replaying: drive camera (LMB pan/arcball, RMB tilt/spin, scroll/MMB zoom). Pan, tilt, and zoom pick elevated tile meshes at gesture start (sea-level sphere fallback). A yellow 7px Phong sphere marks the grab while RMB tilt or MMB zoom dragging. **Arrow keys pan** (on by default) maps Up/Down/Left/Right to `orbit_about_origin` (Earth-center; no screen pick). Arrows are ignored while typing or a popup is open. **Z** / **X** call `roll_about_radial` (Earth-center -> eye). Keyboard pan/roll step uses smoothed `1/FPS`, scales with `camera.range()` (1.0 at 1000 km, clamped), and **Keyboard speed** (default 0.65; **Shift** halves it).
3. ImGui **flightsim** (basemap, LoD / elevation / sun / sky / atmosphere / debug; **View** toggles visibility). **camera** (eye lat/lon, alt/tilt, near/far, **Arrow keys pan**, **Keyboard speed**, path **Record** / **Replay** / **Save** / **Load**). **Stats** (FPS, zoom, tiles drawn/cull, GPU mesh res). **cache** (RAM working set, Rasters/Elevation hit-miss, **Total**, **Hide RAM**, **Disk cache**, **Disk cache size**, workers, **GPU uploads / frame**, Clear tiles). Attribution stays on **flightsim**.
4. Camera path tick (sample while recording, or interpolate pose while replaying) then `renderer.update(camera)`.
5. Begin color+depth pass -> `renderer.draw` -> ImGui draw data -> submit; `wgpuSurfacePresent` on native only.

## Design notes

- GPU and ImGui run only on the render thread (same thread that calls `Http_client::poll` inside `update`). Decode, mesh, and normal stitch run on `Job_cpu`; GPU uploads stay here.
- Font / DPI scaling differs native vs WASM so CSS-pixel DisplaySize + FramebufferScale are not double-counted on Emscripten.
- WASM OSM basemap may 403 (browsers cannot set a custom User-Agent); the panel shows a warning when that basemap is selected.

## Related

- [globe_camera.md](globe_camera.md) -- input semantics
- [camera_path.md](camera_path.md) -- record / replay
- [globe_renderer.md](globe_renderer.md) -- update/draw
- [basemap_config.md](basemap_config.md) -- catalog load

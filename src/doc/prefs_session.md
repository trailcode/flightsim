# `ui::Session_prefs`

Developer reference for host window geometry and the ECEF camera pose persist file. API: [`prefs_session.h`](../prefs_session.h), [`prefs_session.cpp`](../prefs_session.cpp).

Maintainers: update this file when keys, defaults, or storage paths change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md). Host wiring: [main.md](main.md). Camera pose: [globe_camera.md](globe_camera.md).

## Stores

| Key                          | Meaning                                      | Default      |
| ---------------------------- | -------------------------------------------- | ------------ |
| `window_x` / `window_y`      | GLFW client position (native restore rect)   | unused       |
| `window_w` / `window_h`      | GLFW client size (min 320x240)               | 1280x800     |
| `maximized`                  | GLFW maximized (native)                      | off          |
| `eye` / `target` / `up`      | ECEF camera pose (meters)                    | constructor  |

Native file: `%LOCALAPPDATA%\flightsim\session_prefs.txt` (temp fallback). WASM: `localStorage` key `flightsim-session-prefs`. Header `flightsim-session-prefs 1`. Missing file keeps first-run window size (`1280 *` monitor scale) and the default globe pose. `main` writes on native shutdown (and WASM `beforeunload`). Window keys apply only on native GLFW; pose applies on both.

ImGui panel layout is a sibling file `imgui.ini` in the same folder (`session_prefs_imgui_path`). WASM still disables `io.IniFilename`.

`has_window` is true when both `window_w` and `window_h` parsed. `has_pose` is true when `eye`, `target`, and `up` all parsed. `main` skips apply when the matching flag is false.

## Related

| Doc                              | Notes                    |
| -------------------------------- | ------------------------ |
| [main.md](main.md)               | Load before create; save |
| [globe_camera.md](globe_camera.md) | `set_pose`             |
| [prefs_ui.md](prefs_ui.md)       | UI pane persist          |
| [prefs_cache.md](prefs_cache.md) | Cache pane persist       |

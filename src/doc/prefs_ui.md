# `ui::Ui_prefs`

Developer reference for the ImGui **UI** pane persist file. API: [`prefs_ui.h`](../prefs_ui.h), [`prefs_ui.cpp`](../prefs_ui.cpp).

Maintainers: update this file when keys, defaults, or storage paths change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md). Host wiring: [main.md](main.md). Histogram knobs also live here: [hist_viewport.md](hist_viewport.md).

## Stores

| Key            | UI / histogram pane | Default |
| -------------- | ------------------- | ------- |
| `ui_alpha`     | **Alpha**           | 1.0     |
| `window_fill`  | **Window fill**     | 0.94    |
| `rounding`     | **Rounding**        | 0       |
| `frame_pad`    | **Frame pad**       | 4       |
| `hist_pretty`  | **Pretty**          | off     |
| `hist_overlay` | **Viewport**        | off     |
| `hist_alpha`   | histogram **Alpha** | 0.55    |
| `hist_smooth`  | **Smooth**          | 0       |

Native file: `%LOCALAPPDATA%\flightsim\ui_prefs.txt` (temp fallback). WASM: `localStorage` key `flightsim-ui-prefs`. Header `flightsim-ui-prefs 1`. Missing file uses first-run style (window fill / rounding / frame pad taken from the scaled ImGui dark theme). Files without `hist_overlay` copy **Pretty** onto **Viewport**. `main` writes on slider/checkbox commit and on native shutdown.

## Related

| Doc                                  | Notes                   |
| ------------------------------------ | ----------------------- |
| [main.md](main.md)                   | **UI** pane             |
| [hist_viewport.md](hist_viewport.md) | Pretty / Viewport / Fit |
| [prefs_cache.md](prefs_cache.md)     | Cache pane persist      |

# `camera::Camera_path`

Developer reference for recording and replaying ECEF camera poses. API: [`camera_path.h`](../camera_path.h), [`camera_path.cpp`](../camera_path.cpp). Host UI lives in [`main.cpp`](../main.cpp) (**camera** pane).

Maintainers: update this file when the sample format, interpolation, or save/load contract change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## Behavior

| Action     | Behavior                                                                                          |
| ---------- | ------------------------------------------------------------------------------------------------- |
| Record     | Clears the take, samples immediately, then every `interval_s` (default 0.2, range 0.05-2)         |
| Replay     | Advances a playhead by frame `dt`; `sample_at` interpolates; camera input is ignored until Stop. Tile URLs requested during play are logged ([tile_manifest.md](tile_manifest.md)). |
| Interpolate | Slerp unit direction of eye and target, lerp radius; slerp `up`; `Globe_camera::set_pose` snaps |
| Save/Load  | Native `%LOCALAPPDATA%\flightsim\camera_path.txt`. WASM Save downloads; Load uses a file picker   |
| Load tiles | Reads `camera_path_tiles.txt` and `start_disk_ensure` so those URLs exist in the disk store     |

File v1: header `flightsim-camera-path 1`, optional `interval <seconds>`, then one sample per line: `t eye_xyz target_xyz up_xyz`.

## Related

| Doc                                      | Notes                    |
| ---------------------------------------- | ------------------------ |
| [globe_camera.md](globe_camera.md)       | `set_pose`               |
| [tile_manifest.md](tile_manifest.md)     | Replay tile URL log      |
| [main.md](main.md)                       | ImGui buttons            |

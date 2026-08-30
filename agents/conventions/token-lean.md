# Keeping agent context lean

Goal: give assistants **only what they need** for the task at hand. Full style guides stay in `docs/`; load them when editing those files.

## Default load (most tasks)

1. Root [agents.md](../../agents.md) — pointers only.
2. [ascii-source.md](ascii-source.md) — when touching `src/` or `tests/` C/C++ (not required for `src/doc/*.md`).
3. [docs/code_style.md](../../docs/code_style.md) — when writing C++ (do not duplicate in chat).

**Do not** auto-load: `drafts/archive/`, full draft bodies, or large vendored trees under `third_party/`.

## Load on demand

| Task                           | Read                                                                                                              |
| ------------------------------ | ----------------------------------------------------------------------------------------------------------------- |
| User-visible UI / README       | [user-docs-sync.md](user-docs-sync.md) + target doc files only                                                    |
| Editing Markdown tables        | [markdown-tables.md](markdown-tables.md)                                                                          |
| Specific issue/PR              | One file under `drafts/issues/active/` or `drafts/prs/active/`                                                    |
| User-facing Markdown style     | [docs/doc_style.md](../../docs/doc_style.md)                                                                      |
| Architecture overview (`arch`) | [src/doc/architecture.md](../../src/doc/architecture.md) — then only the matching module page                     |
| Open technical plan            | Matching file under [src/doc/plans/](../../src/doc/plans/) — then the module page for current behavior            |
| Windows native CMake / MSBuild | [windows-build.md](windows-build.md) (VS 2026) + root [README.md](../../README.md)                               |
| Build / run instructions       | Root [README.md](../../README.md)                                                                                 |

## Draft hygiene (saves tokens long-term)

- **Archive** merged drafts; keep `active/` small (open work only).
- Use **frontmatter** + short bodies in archive files (see [github-drafts.md](github-drafts.md)).
- Prefer **GitHub issue/PR links** over pasting long draft bodies into rules.
- Drop scratch files (`*-pr-body.txt`, duplicate templates).

## Developer docs in `src/doc/`

Module notes live under `src/doc/` (IDE folder `src\doc`; see root `CMakeLists.txt`). Filenames match `src/` stems (`globe_camera.md` <-> `globe_camera.*`). They are **not** user guides — do not duplicate root `README.md` controls/build text.

| Module doc                                                     | When editing                                                       |
| -------------------------------------------------------------- | ------------------------------------------------------------------ |
| [src/doc/architecture.md](../../src/doc/architecture.md)       | Cross-cutting pipeline / module map (`arch`)                       |
| [src/doc/main.md](../../src/doc/main.md)                       | `src/main.cpp`                                                     |
| [src/doc/globe_camera.md](../../src/doc/globe_camera.md)       | `src/globe_camera.*`                                               |
| [src/doc/camera_path.md](../../src/doc/camera_path.md)         | `src/camera_path.*`                                                |
| [src/doc/geo.md](../../src/doc/geo.md)                         | `src/constants.h`, `ecef.h`, `web_mercator.h`                      |
| [src/doc/globe_renderer.md](../../src/doc/globe_renderer.md)   | `src/globe_renderer.*`                                             |
| [src/doc/clouds.md](../../src/doc/clouds.md)                   | Cloud shell / `draw_clouds` / **clouds** pane                      |
| [src/doc/tile_selector.md](../../src/doc/tile_selector.md)     | `src/tile_selector.*`                                              |
| [src/doc/tile_obb.md](../../src/doc/tile_obb.md)               | `src/tile_obb.*`                                                   |
| [src/doc/basemap_config.md](../../src/doc/basemap_config.md)   | `src/basemap_config.*`, `data/basemaps.json`                       |
| [src/doc/config_download.md](../../src/doc/config_download.md) | `src/config_download.h`                                            |
| [src/doc/http_client.md](../../src/doc/http_client.md)         | `src/http_client.*`                                                |
| [src/doc/tile_store.md](../../src/doc/tile_store.md)           | `src/tile_store.*`                                                 |
| [src/doc/tile_cache.md](../../src/doc/tile_cache.md)           | `src/tile_cache.*`                                                 |
| [src/doc/tile_manifest.md](../../src/doc/tile_manifest.md)     | `src/tile_manifest.*`                                              |
| [src/doc/decoder_imagery.md](../../src/doc/decoder_imagery.md) | `src/decoder_imagery.*`                                            |
| [src/doc/mesh_terrain.md](../../src/doc/mesh_terrain.md)       | `src/mesh_terrain.*`                                               |
| [src/doc/lerc_decoder.md](../../src/doc/lerc_decoder.md)       | `src/lerc_decoder.*`                                               |
| [src/doc/hist_viewport.md](../../src/doc/hist_viewport.md)     | `src/hist_viewport.*`                                              |
| [src/doc/prefs_session.md](../../src/doc/prefs_session.md)     | `src/prefs_session.*`                                              |

**On module changes:** read the matching `src/doc/<stem>.md` first. Update it in the same branch when you change public API, invariants, or developer usage patterns. Skip updates for internal-only refactors with no doc impact. Update [architecture.md](../../src/doc/architecture.md) when module boundaries or the frame/streaming pipeline change.

## Technical plans in `src/doc/plans/`

Open design and next-pass notes live under [src/doc/plans/](../../src/doc/plans/) (index: [README.md](../../src/doc/plans/README.md)). They are **not** the current-behavior module pages and **not** GitHub drafts (`agents/drafts/`).

Read the matching plan when continuing that topic. Update it in the same change when the approach or remaining work shifts. Keep `src/doc/<stem>.md` as what the code does now.

## Cursor / IDE rules

Keep personal rules minimal: point at `agents.md` and `agents/conventions/ascii-source.md`. Avoid copying whole style guides into global rules.

## What stays out of the repo

IDE configs (`.cursor/rules/`, etc.) — use repo `agents/` as the portable source of truth.

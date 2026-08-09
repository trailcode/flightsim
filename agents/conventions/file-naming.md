# Source file naming (broad then detail)

Use this when adding or renaming files under `src/` and `tests/`.

## Rule

Stem names are **snake_case** with **broad scope first**, then **more specific** parts, separated by `_`:

`{kind}_{detail}` or `{kind}_{detail}_{more}`

Examples:

| Prefer              | Avoid (detail first) |
| ------------------- | -------------------- |
| `decoder_imagery.*` | `imagery_decoder.*`  |
| `mesh_terrain.*`    | `terrain_mesh.*`     |
| `decoder_lerc.*`    | `lerc_decoder.*`     |

Same order for matching types / functions when they mirror the file (e.g. `Mesh_terrain`, `build_mesh_terrain`).

## Why

Grouping by kind (`decoder_*`, `mesh_*`, `tile_*`) sorts and filters together in the IDE and makes the role obvious before the domain.

## Do not

- Do not rename `third_party/` or upstream names.
- Prefer not to churn unrelated existing names in the same change; fix when you touch that area.

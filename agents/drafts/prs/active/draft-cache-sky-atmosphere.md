---
status: active
---

# PR - Trailcode/improve

## Title

Add disk cache, sun lighting, NASA skybox, and Karman-shell atmosphere

## Summary

- Persistent tile disk cache (native SQLite / WASM Cache Storage) with ImGui **Disk cache**, cache pane stats, and a lookup-vs-writeback ordering fix so store `get` is not stalled by `put`.
- **Sun offset** directional light (camera longitude + offset) and stitched terrain normals.
- NASA Deep Star Maps 2020 cubemap skybox (fade 80-100 km).
- First-pass Karman-shell atmosphere: raymarched `R+100 km` shell, scattering sky inside, limb halo from space (O'Neil-style; mesh halo skipped as too coarse).
- `src/doc/plans/` for open technical plans; atmosphere next-pass list in `src/doc/plans/atmosphere.md`.

## Files Changed

- `src/tile_store.*`, `src/tile_cache.*`, `src/globe_renderer.*`, `src/main.cpp`
- `tests/smoke_test.cpp`
- `data/starmap/*.jpg`, `CMakeLists.txt`
- `README.md`, `src/doc/*`, `src/doc/plans/*`, `agents/*`, `docs/doc_style.md`

## Related

- Issue: (fill after filing)
- Branch: `Trailcode/improve`

## Test Plan

- [ ] Build native Release and `flightsim_tests`.
- [ ] Disk cache on/off; cache pane hit-miss; zoom out and back to a cached area.
- [ ] Sun offset moves the lit hemisphere.
- [ ] Below ~80 km: atmosphere sky, stars off or fading; at/above 100 km: cubemap + blue limb.
- [ ] Docs match ImGui (**Skybox**, **Atmosphere**, **Disk cache**, **Sun offset**).

## Notes

Atmosphere is a first pass; follow-ups are in `src/doc/plans/atmosphere.md` (one-pass `T*stars+inscatter`, retune, LUT, aerial perspective). Unused `Sky_theme` API remains.

## Post-merge (checklist for the author)

- [ ] Close linked GitHub issue if fully addressed.
- [ ] Move drafts to `archive/`.

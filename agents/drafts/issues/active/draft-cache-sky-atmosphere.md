---
status: active
---

# Disk cache, sun lighting, NASA skybox, and Karman-shell atmosphere

**Suggested labels:** `enhancement`, `documentation`

---

## Title (GitHub)

Disk cache, sun lighting, NASA skybox, and Karman-shell atmosphere

## Body (GitHub)

### Summary

Improve the ECEF globe viewer with persistent tile disk cache (and a cache ImGui pane), camera-relative sun lighting, a NASA star cubemap, and a first-pass Karman-shell atmosphere (scattering sky inside 100 km, limb halo from space). Follow-up atmosphere work is tracked in `src/doc/plans/atmosphere.md`.

### Problem

- Tile bodies were RAM-then-HTTP only; revisiting an area re-downloaded.
- Terrain lighting was not a user-controlled sun; normals were not stitched across tiles.
- Zoomed-out / high-altitude views had no space sky.
- There was no atmosphere shell at the Karman line (inside vs outside sky).

### Implemented scope

**Code changes:**

- `src/tile_store.*`: native SQLite / WASM Cache Storage persistent tile bodies; disk-cache toggle.
- `src/tile_cache.*` / `src/main.cpp`: cache pane, worker-pool and GPU-upload knobs, disk-cache on/off without stalling lookups.
- `src/globe_renderer.*`: sun offset about Earth's axis; stitched Lambert normals; NASA cubemap skybox; raymarched Karman shell (`draw_atmosphere_`).
- `tests/smoke_test.cpp`: coverage for store/cache-related helpers as added on this branch.

**Documentation:**

- Root `README.md` (Sun offset, Skybox, Atmosphere, disk cache / cache pane).
- `src/doc/globe_renderer.md`, `main.md`, `architecture.md`, `tile_cache.md`, `tile_store.md`.
- `src/doc/plans/` for open technical plans; `src/doc/plans/atmosphere.md` for the next atmosphere pass.
- Agent pointers: `AGENTS.md`, `agents.md`, `agents/README.md`, `agents/conventions/token-lean.md`.

### Acceptance criteria

- [ ] Disk cache on: successful tile bodies persist and reload without HTTP when present.
- [ ] Disk cache off: RAM then HTTP; existing store files kept.
- [ ] Sun offset 0-360 lights terrain from stitched vertex normals.
- [ ] Skybox: NASA cubemap fades in 80-100 km; missing faces stay black.
- [ ] Atmosphere: inside Karman = scattering sky; outside = limb on rays that miss the planet.
- [ ] Native Release build succeeds; `flightsim_tests` pass.
- [ ] User-facing docs match ImGui labels.

### Files touched

See paired PR draft.

### Related

- Plan: `src/doc/plans/atmosphere.md`
- Branch: `Trailcode/improve`

### Test plan (for implementation drafts)

- [ ] Native Release `flightsim` + `flightsim_tests`.
- [ ] Manual: cache pane / Disk cache; Sun offset; Skybox + Atmosphere through 100 km.
- [ ] Docs review vs [user-docs-sync.md](../../../conventions/user-docs-sync.md).

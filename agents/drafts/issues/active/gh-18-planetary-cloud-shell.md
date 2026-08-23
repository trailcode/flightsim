---
github_issue: 18
github_pr: 19
status: active
paired_draft: ../../prs/active/gh-19-planetary-cloud-shell.md
---

# Planetary volumetric cloud shell

**Suggested labels:** `enhancement`

## Title (GitHub)

Planetary volumetric cloud shell (second-pass raymarch)

## Body (GitHub)

Filed: https://github.com/trailcode/flightsim/issues/18

### Summary

Add a first-pass spherical cloud deck on the ECEF globe: a raymarched shell between `Rp + base` and `Rp + top` (defaults 1 km / 8 km) with beer-lambert in-scatter, a nested sun march, dual Henyey-Greenstein, and 2D wrapping coverage noise. Off by default. Follow-up work stays in `src/doc/plans/clouds.md`.

### Problem

- The Karman atmosphere draws at clip `z = 1` and never covers terrain pixels; a cloud layer has to sit in front of the ground.
- WebGPU cannot sample `depth24plus`, and cannot sample a texture that is the current depth attachment, so clouds need a later pass with sampleable depth.
- A Unity AABB blit (Clouds-URP) does not map to a planetary ECEF view; we cannot copy that repo (no license).

### Implemented scope

**Code changes:**

- `src/globe_renderer.*`: `Depth32Float` depth (`RenderAttachment | TextureBinding`); cloud pipeline / WGSL; CPU-generated wrapping R8 value+Worley at `init`; `draw_clouds`.
- `src/main.cpp`: pass 1 globe+atmosphere, pass 2 clouds (load color, sample depth), pass 3 ImGui; **clouds** pane under **View**.
- In-scatter uses `(T - T_next) * light * phase` (not `density * step_meters`, which blows out from orbit). Planet occults the sun in the light march.

**Documentation:**

- `README.md` (Clouds, **clouds** pane).
- `src/doc/clouds.md` (current behavior + credits), `src/doc/plans/clouds.md`, `globe_renderer.md`, `main.md`, `architecture.md`.
- `src/doc` **Related** sections as Doc / Notes tables.

**Also on the branch:** `Format src` (clang-format across many `src/` files; no intended behavior change).

### Acceptance criteria

- [ ] **Clouds** checkbox enables a spherical shell (not a local AABB); default off.
- [ ] Terrain occludes the march via sampleable depth; ImGui still draws after clouds.
- [ ] Lighting stays usable from orbit (no opaque white continents).
- [ ] **clouds** pane knobs match `set_clouds_enabled` / `set_cloud_*`.
- [ ] User-facing docs match behavior; credits do not claim a Clouds-URP copy.
- [ ] Native build succeeds.

### Files touched

- `src/globe_renderer.h`, `src/globe_renderer.cpp`, `src/main.cpp`
- `README.md`, `src/doc/clouds.md`, `src/doc/plans/clouds.md`, related module docs
- clang-format pass on other `src/` / `tests/` files
- `agents/drafts/issues/active/gh-18-planetary-cloud-shell.md` (this draft)

### Related

- PR: https://github.com/trailcode/flightsim/pull/19
- Branch: `Trailcode/clouds`
- Next pass: `src/doc/plans/clouds.md`
- Atmosphere: `src/doc/plans/atmosphere.md`

### Test plan

- [ ] Native Debug/Release build and `flightsim_tests`.
- [ ] Enable **Clouds**; confirm deck over terrain and from orbit; disable and confirm default-off.
- [ ] Move **Sun offset**; lighting and planet occultation look consistent.
- [ ] Docs review ([user-docs-sync.md](../../conventions/user-docs-sync.md)).

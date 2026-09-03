# 02 — Geo

**Outcome:** Sphere Earth constants, geodetic/ECEF, Web Mercator tile ids — unit-tested on native; both targets still run.

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 02 only. Assume phase 01 works on native and WASM.

Read first:
- agents/reproduce/02-geo.md
- agents/reproduce/_dual-target.md
- src/doc/geo.md (oracle) or README coordinate notes
- agents/conventions/ascii-source.md, file-naming.md, docs/code_style.md

Goal:
- Sphere Earth (WGS84 mean radius), height above sphere
- Geodetic <-> ECEF round-trip; ENU basis helpers as needed later
- Web Mercator Tile_id (z,y,x; Y from north); lon/lat bounds; parent; UV rect in ancestor
- Unit tests (native) covering equator/known lat-lon round-trips, tile zero / known tile, parent, UV-in-ancestor
- Keep WASM build running (same headers/sources)

Out of scope: camera, rendering tiles, HTTP.

Stop when native AND WASM Verify pass. Do not git commit/push.
```

## Scope

| In                                    | Out                |
| ------------------------------------- | ------------------ |
| `constants` / `ecef` / `web_mercator` | OBB, selector, GPU |
| Geo.* style tests (native)            | Network            |

## Preferred reading

- [geo.md](../../src/doc/geo.md)
- [_dual-target.md](_dual-target.md)
- Oracle tests: `TEST(Geo, …)` in [smoke_test.cpp](../../tests/smoke_test.cpp)

## Verify (native)

```powershell
cmake --build build --config Release
.\build\Release\flightsim_tests.exe --gtest_filter=Geo.*
.\scripts\check-nonascii-src.ps1
```

All `Geo.*` (or equivalent) tests pass.

## Verify (WASM)

```powershell
cmake --build build-em
```

- [ ] WASM link still succeeds (geo is shared code; smoke-run optional)

## Freeze

- Sphere model (not ellipsoid)
- Tile Y convention (north-origin) for all later URL/mesh code

## Handoff

Phase 03: Orbit camera in ECEF on both targets; still no tile streaming.

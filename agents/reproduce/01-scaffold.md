# 01 — Scaffold

**Outcome:** Native and WASM apps open, clear WebGPU, show ImGui; native CMake + test binary exist.

## Prompt

```text
You are rebuilding flightsim (behavior match). This chat is PHASE 01 only.

Read first:
- agents/reproduce/00-overview.md
- agents/reproduce/_dual-target.md
- agents/reproduce/01-scaffold.md
- agents/conventions/windows-build.md
- Root README.md build section (native + Emscripten)

Goal:
- One CMake tree, C++20, serving BOTH targets
- Native: VS generator "Visual Studio 18 2026" x64; GLFW + WebGPU-distribution; present via wgpuSurfacePresent
- WASM: emcmake + Ninja; emdawnwebgpu; HTML shell; serve on localhost
- Dear ImGui (vendored third_party/imgui with GLFW + WebGPU backends) on both
- Clear color each frame
- Google Test target on native only; at least a trivial passing test
- ASCII-only comments/strings in src/ and tests/; snake_case stems (kind_detail)

Out of scope: Earth math, camera, tiles, elevation.

Stop when native AND WASM Verify pass. Do not start phase 02. Do not git commit/push.
```

## Scope

| In                                               | Out                |
| ------------------------------------------------ | ------------------ |
| `CMakeLists.txt`, dual-target main loop          | geo, tiles, camera |
| Vendoring / FetchContent ImGui path + WebGPU     | LERC, SQLite later |
| Native test executable stub                      | Feature tests      |

## Preferred reading

- [_dual-target.md](_dual-target.md)
- [windows-build.md](../conventions/windows-build.md)
- Root [README.md](../../README.md) (Tech stack / Build / Emscripten)
- Optional oracle: existing root `CMakeLists.txt`

## Verify (native)

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
.\build\Release\flightsim.exe
ctest --test-dir build -C Release --output-on-failure
.\scripts\check-nonascii-src.ps1
```

- [ ] Window opens; solid clear color; ImGui visible; closes cleanly

## Verify (WASM)

```powershell
. C:\src\emsdk\emsdk_env.ps1
emcmake cmake -S . -B build-em -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-em
python -m http.server 8000 --directory build-em
```

Open http://localhost:8000/flightsim.html

- [ ] Page loads WebGPU; clear color + ImGui visible in browser

## Freeze

- Generator / toolset native: VS 2026 / v145
- Dual-target CMake from here on
- Render-thread ownership of GPU (keep forever)

## Handoff

Phase 02 adds sphere ECEF + Web Mercator; both targets must still build and run.

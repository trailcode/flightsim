# 01 — Scaffold

## Goal

Open a native window, clear WebGPU each frame, show ImGui, and have a CMake + Google Test stub that builds with VS 2026.

## Why

Everything later hangs on a stable host: window, device, surface, main loop, and a place to run tests. Get the toolchain right once.

## You will build

- CMake C++20 project (generator `Visual Studio 18 2026`, x64)
- GLFW window + WebGPU device/surface
- Dear ImGui (vendored backends)
- Clear color + present
- `flightsim_tests` with at least one passing test

## Concepts

*Stub — fill when authoring the full lesson.*

- FetchContent vs vendored `third_party/`
- Why wgpu-native vs Dawn matters for diagnostics
- ImGui frame bracketing around your render pass

Depth: [README.md](../../README.md) Tech stack / Build; oracle `CMakeLists.txt`.

## Steps

*Stub — replace with human-sized steps after a successful phase 01.*

1. Create CMake project and configure with VS 2026.
2. Add window + WebGPU init; clear and present.
3. Hook ImGui NewFrame / Render.
4. Add Google Test target and a trivial test.
5. Run ASCII check on `src/` / `tests/` if you added comments/strings.

## Check yourself

**Native**

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
.\build\Release\flightsim.exe
ctest --test-dir build -C Release --output-on-failure
.\scripts\check-nonascii-src.ps1
```

- [ ] Window opens with a solid clear color
- [ ] ImGui visible (demo or empty UI)
- [ ] App closes cleanly
- [ ] Tests run

**WASM**

```powershell
. C:\src\emsdk\emsdk_env.ps1
emcmake cmake -S . -B build-em -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-em
python -m http.server 8000 --directory build-em
```

- [ ] http://localhost:8000/flightsim.html shows clear color + ImGui

## Common mistakes

*Stub.*

- Building a VS 2026 tree with VS 2022 MSBuild (MSB8020 / v145)
- Touching WebGPU from a background thread later (habit starts here)
- Skipping the WASM build until “the end”

## Stretch

Optional Dawn backend configure (`-DWEBGPU_BACKEND=DAWN`) — not required for later lessons.

## Agent shortcut

[agents/reproduce/01-scaffold.md](../../agents/reproduce/01-scaffold.md)

## Next

[02-geo.md](02-geo.md)

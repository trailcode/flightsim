#pragma once

// Tunables for concurrent tile HTTP. Shared by native and WASM backends.
// The ImGui "Worker threads" slider uses these bounds; Http_client starts at the default.
namespace tiles
{
constexpr unsigned c_default_concurrent_tile_downloads = 8;
constexpr unsigned c_min_concurrent_tile_downloads     = 1;
constexpr unsigned c_max_concurrent_tile_downloads     = 32;
} // namespace tiles

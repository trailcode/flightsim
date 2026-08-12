#pragma once

// Tunables for concurrent tile HTTP. Shared by native and WASM backends.
namespace tiles
{
// Max simultaneous tile downloads (native thread-pool size / WASM Worker count).
constexpr unsigned c_max_concurrent_tile_downloads = 8;
} // namespace tiles

#pragma once

#include "config_download.h"
#include "tile_store.h"

#include <cstdint>
#include <string>

namespace tiles
{
// ImGui cache pane knobs. Defaults match first-run UI (Total and Hide RAM on).
struct Cache_prefs
{
  bool          totals      = true;
  bool          hide_ram    = true;
  bool          disk        = true;
  std::uint64_t disk_bytes  = c_tile_store_max_bytes;
  unsigned      workers     = c_default_concurrent_tile_downloads;
  int           gpu_uploads = 16;
};

void        clamp_cache_prefs(Cache_prefs& p);
bool        cache_prefs_to_text(const Cache_prefs& p, std::string& out);
bool        cache_prefs_from_text(const std::string& text, Cache_prefs& p, std::string& error);
std::string cache_prefs_default_path();
bool        cache_prefs_save(const Cache_prefs& p, std::string& error);
bool        cache_prefs_load(Cache_prefs& p, std::string& error);
} // namespace tiles

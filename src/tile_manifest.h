#pragma once

#include <string>
#include <vector>

namespace tiles
{
// Unique tile body URLs requested during a camera-path replay. Disk cache keys.
struct Tile_manifest
{
  std::vector<std::string> urls;

  bool        to_text(std::string& out) const;
  bool        from_text(const std::string& text, std::string& error);
  std::string default_file_path() const;
  bool        save_file(const std::string& path, std::string& error) const;
  bool        load_file(const std::string& path, std::string& error);
};

struct Disk_ensure_stats
{
  bool active  = false;
  int  total   = 0;
  int  done    = 0;
  int  failed  = 0;
  int  pending = 0;
};
} // namespace tiles

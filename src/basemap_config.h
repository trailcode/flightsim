#pragma once

#include <string>
#include <vector>

namespace tiles
{
// One selectable imagery source, loaded from data/basemaps.json (see load_basemap_config).
struct Basemap_def
{
  std::string id;               // Stable key, e.g. "osm".
  std::string name;              // UI display name.
  std::string url_template;      // XYZ tile URL with {z}/{x}/{y} placeholders.
  std::string attribution;       // Text shown in the UI attribution line.
  std::string attribution_url;   // Link for the attribution text; may be empty.
  int         max_z = 19;        // Provider's native max zoom (used to cap tile selection).
};

// Parses a basemap catalog from JSON at `path`. On failure, returns false with `error` set and
// leaves `out` untouched so callers can fall back to a built-in default catalog.
bool load_basemap_config(const std::string& path, std::vector<Basemap_def>& out, std::string& error);

// Substitutes {z}, {x}, {y} tokens in a URL template with the tile's coordinates.
std::string expand_tile_url(const std::string& url_template, int z, int x, int y);
} // namespace tiles

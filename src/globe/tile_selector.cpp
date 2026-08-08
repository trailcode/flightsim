#include "globe/tile_selector.h"

#include "geo/constants.h"
#include "geo/ecef.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace globe
{
namespace
{
int level_for_range_(double range_m, int min_z, int max_z)
{
  // Rough screen-error: finer LOD as we get closer.
  // At ~20e6 m -> z~2; at ~1e3 m -> z~15.
  const double r = std::max(100.0, range_m);
  const double z = std::log2(geo::c_web_mercator_extent_m / r) + 2.0;
  int          level = static_cast<int>(std::floor(z));
  level              = std::clamp(level, min_z, max_z);
  return level;
}
} // namespace

std::vector<geo::Tile_id> select_tiles(const camera::Globe_camera& cam, int min_z, int max_z, Tile_selector_stats* stats)
{
  if (min_z < 0)
    min_z = 0;
  if (max_z < min_z)
    max_z = min_z;
  if (max_z > 16)
    max_z = 16;

  const int level = level_for_range_(cam.range(), min_z, max_z);

  // Cover a window of tiles around look-at; expand when zoomed out.
  int half = 2;
  if (cam.range() > 5.0e6)
    half = 3;
  if (cam.range() > 1.5e7)
    half = 4;

  const geo::Tile_id center = geo::lon_lat_to_tile(cam.look_at_lon(), cam.look_at_lat(), level);
  const int          n      = geo::tile_count_at_level(level);

  std::vector<geo::Tile_id> out;
  out.reserve(static_cast<std::size_t>((half * 2 + 1) * (half * 2 + 1)));

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> seen;
  for (int dy = -half; dy <= half; ++dy)
  {
    for (int dx = -half; dx <= half; ++dx)
    {
      geo::Tile_id id = center;
      id.x            = center.x + dx;
      id.y            = center.y + dy;
      // Wrap X; clamp Y.
      if (id.x < 0)
        id.x += n;
      if (id.x >= n)
        id.x -= n;
      if (id.y < 0 || id.y >= n)
        continue;
      if (seen.insert(id).second)
        out.push_back(id);
    }
  }

  if (stats)
  {
    stats->selected_level = level;
    stats->tile_count     = static_cast<int>(out.size());
  }
  return out;
}
} // namespace globe

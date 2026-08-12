#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tiles
{
struct Elevation_tile
{
  int                  width  = 0;
  int                  height = 0;
  std::vector<float>   heights_m; // row-major, north to south to match imagery v
  float                no_data = -9999.0f;
};

bool decode_lerc_elevation(const std::uint8_t* data, std::size_t size, Elevation_tile& out, std::string& error);
} // namespace tiles

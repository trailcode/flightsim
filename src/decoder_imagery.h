#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tiles
{
struct Image_rgba
{
  int                       width  = 0;
  int                       height = 0;
  std::vector<std::uint8_t> rgba; // width*height*4
};

bool decode_image_rgba(const std::uint8_t* data, std::size_t size, Image_rgba& out, std::string& error);

// True for Esri's HTTP-200 "Map data not yet available" JPEG (and the same gray field
// if they re-encode it). Callers should treat this as a missing tile and use an ancestor.
bool is_no_data_imagery(const std::uint8_t* data, std::size_t size);
} // namespace tiles

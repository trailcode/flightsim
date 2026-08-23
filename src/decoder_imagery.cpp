#include "decoder_imagery.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb/stb_image.h"

#include <cstddef>
#include <cstdint>

namespace tiles
{
namespace
{
// Current Esri World Imagery missing-tile JPEG (HTTP 200, gray "Map data not yet available").
constexpr std::size_t   c_esri_no_data_jpeg_size = 2521;
constexpr std::uint64_t c_esri_no_data_fnv1a64   = 0x484ab5da02f7864fULL;
constexpr std::size_t   c_no_data_pixel_scan_max = 8192;

std::uint64_t fnv1a64_(const std::uint8_t* data, std::size_t size);
bool          rgba_is_no_data_gray_(const Image_rgba& img);
} // namespace

bool decode_image_rgba(const std::uint8_t* data, std::size_t size, Image_rgba& out, std::string& error)
{
  out = {};
  if (!data || size == 0)
  {
    error = "empty image payload";
    return false;
  }

  int      w = 0, h = 0, comp = 0;
  stbi_uc* pixels = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &comp, 4);
  if (!pixels)
  {
    error = stbi_failure_reason() ? stbi_failure_reason() : "stbi_load_from_memory failed";
    return false;
  }

  out.width  = w;
  out.height = h;
  out.rgba.assign(pixels, pixels + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
  stbi_image_free(pixels);
  return true;
}

bool is_no_data_imagery(const std::uint8_t* data, std::size_t size)
{
  if (!data || size == 0)
    return false;

  if (size == c_esri_no_data_jpeg_size && fnv1a64_(data, size) == c_esri_no_data_fnv1a64)
    return true;

  if (size <= c_no_data_pixel_scan_max)
  {
    Image_rgba  img;
    std::string err;
    if (!decode_image_rgba(data, size, img, err))
      return false;
    else
      return rgba_is_no_data_gray_(img);
  }

  return false;
}

namespace
{
std::uint64_t fnv1a64_(const std::uint8_t* data, std::size_t size)
{
  std::uint64_t h = 14695981039346656037ULL;
  for (std::size_t i = 0; i < size; ++i)
  {
    h ^= data[i];
    h *= 1099511628211ULL;
  }
  return h;
}

bool rgba_is_no_data_gray_(const Image_rgba& img)
{
  if (img.width < 16 || img.height < 16)
    return false;

  const std::size_t n = static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height);
  if (img.rgba.size() < n * 4u)
    return false;

  std::size_t near_gray = 0;
  for (std::size_t i = 0; i < n; ++i)
  {
    const int r = img.rgba[i * 4u + 0];
    const int g = img.rgba[i * 4u + 1];
    const int b = img.rgba[i * 4u + 2];
    if (r >= 196 && r <= 212 && g >= 196 && g <= 212 && b >= 196 && b <= 212)
      ++near_gray;
  }

  // Esri's placeholder is ~94% rgb(204,204,204). Real imagery does not sit in that band.
  return near_gray * 10 >= n * 9;
}
} // namespace
} // namespace tiles

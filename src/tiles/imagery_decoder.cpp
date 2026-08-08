#include "tiles/imagery_decoder.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb/stb_image.h"

namespace tiles
{
bool decode_image_rgba(const std::uint8_t* data, std::size_t size, Image_rgba& out, std::string& error)
{
  out = {};
  if (!data || size == 0)
  {
    error = "empty image payload";
    return false;
  }

  int w = 0, h = 0, comp = 0;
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
} // namespace tiles

#include "lerc_decoder.h"

#include "Lerc_c_api.h"

#include <cstring>
#include <vector>

namespace tiles
{
namespace
{
void copy_band0_(const double* doubles, int n_depth, int n_cols, int n_rows, const unsigned char* mask,
                 Elevation_tile& out)
{
  out.width  = n_cols;
  out.height = n_rows;
  out.heights_m.resize(static_cast<std::size_t>(n_cols) * static_cast<std::size_t>(n_rows));

  for (int y = 0; y < n_rows; ++y)
  {
    for (int x = 0; x < n_cols; ++x)
    {
      const std::size_t pix =
          static_cast<std::size_t>(y) * static_cast<std::size_t>(n_cols) + static_cast<std::size_t>(x);
      bool valid = true;
      if (mask)
        valid = mask[pix] != 0;
      float h = out.no_data;
      if (valid)
        h = static_cast<float>(doubles[pix * static_cast<std::size_t>(n_depth)]);
      out.heights_m[pix] = h;
    }
  }
}

void copy_band0_float_(const float* floats, int n_depth, int n_cols, int n_rows, const unsigned char* mask,
                       Elevation_tile& out)
{
  out.width  = n_cols;
  out.height = n_rows;
  out.heights_m.resize(static_cast<std::size_t>(n_cols) * static_cast<std::size_t>(n_rows));

  for (int y = 0; y < n_rows; ++y)
  {
    for (int x = 0; x < n_cols; ++x)
    {
      const std::size_t pix =
          static_cast<std::size_t>(y) * static_cast<std::size_t>(n_cols) + static_cast<std::size_t>(x);
      bool valid = true;
      if (mask)
        valid = mask[pix] != 0;
      float h = out.no_data;
      if (valid)
        h = floats[pix * static_cast<std::size_t>(n_depth)];
      out.heights_m[pix] = h;
    }
  }
}
} // namespace

bool decode_lerc_elevation(const std::uint8_t* data, std::size_t size, Elevation_tile& out, std::string& error)
{
  out = {};
  if (!data || size == 0)
  {
    error = "empty LERC payload";
    return false;
  }

  unsigned int info[11] = {};
  double       range[3] = {};
  const lerc_status info_st =
      lerc_getBlobInfo(data, static_cast<unsigned int>(size), info, range, 11, 3);
  if (info_st != 0)
  {
    error = "lerc_getBlobInfo failed";
    return false;
  }

  const unsigned int data_type = info[1];
  const int          n_depth   = static_cast<int>(info[2]);
  const int          n_cols    = static_cast<int>(info[3]);
  const int          n_rows    = static_cast<int>(info[4]);
  const int          n_bands   = static_cast<int>(info[5]);
  const int          n_masks   = static_cast<int>(info[8]);

  if (n_cols <= 0 || n_rows <= 0 || n_depth <= 0 || n_bands <= 0)
  {
    error = "invalid LERC dimensions";
    return false;
  }

  std::vector<unsigned char> mask;
  if (n_masks > 0)
    mask.resize(static_cast<std::size_t>(n_cols) * static_cast<std::size_t>(n_rows) * static_cast<std::size_t>(n_masks),
                1);
  unsigned char* mask_ptr = mask.empty() ? nullptr : mask.data();

  // Terrain3D is F32 (LERC dataType 6). Decode that path first to skip a failed double attempt.
  if (data_type == 6u)
  {
    std::vector<float> floats(static_cast<std::size_t>(n_depth) * static_cast<std::size_t>(n_cols) *
                              static_cast<std::size_t>(n_rows) * static_cast<std::size_t>(n_bands));
    const lerc_status  st =
        lerc_decode(data, static_cast<unsigned int>(size), n_masks, mask_ptr, n_depth, n_cols, n_rows, n_bands,
                    data_type, floats.data());
    if (st != 0)
    {
      error = "lerc_decode failed";
      return false;
    }
    copy_band0_float_(floats.data(), n_depth, n_cols, n_rows, mask_ptr, out);
    return true;
  }

  std::vector<double> doubles(static_cast<std::size_t>(n_depth) * static_cast<std::size_t>(n_cols) *
                              static_cast<std::size_t>(n_rows) * static_cast<std::size_t>(n_bands));

  const lerc_status dec_st = lerc_decodeToDouble(data, static_cast<unsigned int>(size), n_masks, mask_ptr, n_depth,
                                                 n_cols, n_rows, n_bands, doubles.data());
  if (dec_st != 0)
  {
    error = "lerc_decodeToDouble failed";
    return false;
  }

  copy_band0_(doubles.data(), n_depth, n_cols, n_rows, mask_ptr, out);
  return true;
}
} // namespace tiles

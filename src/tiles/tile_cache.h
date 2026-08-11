#pragma once

#include "geo/web_mercator.h"
#include "tiles/basemap_config.h"
#include "tiles/http_client.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace tiles
{
enum class Tile_layer
{
  Imagery,
  Elevation,
};

struct Tile_key
{
  Tile_layer   layer = Tile_layer::Imagery;
  geo::Tile_id id{};

  bool operator==(const Tile_key& o) const { return layer == o.layer && id == o.id; }
};

struct Tile_key_hash
{
  std::size_t operator()(const Tile_key& k) const noexcept
  {
    geo::Tile_id_hash th;
    std::size_t       h = th(k.id);
    h ^= static_cast<std::size_t>(k.layer) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
  }
};

enum class Tile_status
{
  Missing,
  Loading,
  Ready,
  Failed,
};

struct Tile_data
{
  Tile_status               status    = Tile_status::Missing;
  std::uint64_t             last_used = 0; // access stamp (older = smaller); see Tile_cache::touch_
  std::uint64_t             http_id   = 0; // Http_client request id while Loading
  std::vector<std::uint8_t> bytes;
};

// Ready imagery for rendering: exact tile, or a coarser ancestor with UV remapping.
struct Tile_render_source
{
  Tile_data*        data = nullptr;
  geo::Tile_id      request_id{};
  geo::Tile_id      source_id{};
  geo::Tile_uv_rect uv{};
  bool              is_fallback = false;
};

struct Tile_cache_stats
{
  int         capacity    = 0;
  int         entries     = 0;
  int         ready       = 0;
  int         loading     = 0;
  int         failed      = 0;
  std::size_t ready_bytes = 0;
};

class Tile_cache
{
 public:
  explicit Tile_cache(Http_client& http, std::size_t capacity = 256);

  void               set_capacity(std::size_t capacity);
  // Sets the selectable basemap list (see data/basemaps.json). Index 0 becomes current.
  void               set_basemap_catalog(std::vector<Basemap_def> catalog);
  // Switches the imagery source by catalog index; drops cached Imagery entries so stale-provider
  // tiles are not shown under the new basemap (Elevation entries are unaffected).
  void               set_basemap(int index);
  int                basemap_index() const { return m_basemap_index; }
  const std::vector<Basemap_def>& basemap_catalog() const { return m_catalog; }
  // nullptr if no catalog has been set yet.
  const Basemap_def* current_basemap() const;
  Tile_data*         try_get(const Tile_key& key); // nullptr if not Ready; may start fetch
  // Request the desired tile; if not Ready, return nearest Ready ancestor (fallback UVs).
  Tile_render_source find_render_source(const Tile_key& key);
  void               request(const Tile_key& key);
  void               poll(); // Advances frame stamp, then drains HTTP completions.
  // After visible tiles are touched: cancel Loading downloads not used this frame.
  void               cancel_unneeded_downloads();
  void               clear(); // Drop all entries; cancels in-flight / queued HTTP.
  Tile_cache_stats   stats() const;
  std::size_t        capacity() const { return m_capacity; }
  std::size_t        entry_count() const { return m_map.size(); }

  std::string        imagery_url(const geo::Tile_id& id) const;
  static std::string elevation_url(const geo::Tile_id& id);

 private:
  void       touch_(Tile_data& data);
  void       evict_();
  void       cancel_http_(Tile_data& data);
  void       on_http_(Tile_key key, Http_response resp);
  Tile_data* peek_ready_(const Tile_key& key);

  Http_client&                                           m_http;
  std::size_t                                            m_capacity;
  std::uint64_t                                          m_frame         = 1;
  std::vector<Basemap_def>                               m_catalog;
  int                                                     m_basemap_index = 0;
  std::unordered_map<Tile_key, Tile_data, Tile_key_hash> m_map;
};
} // namespace tiles

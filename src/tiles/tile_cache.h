#pragma once

#include "geo/web_mercator.h"
#include "tiles/http_client.h"

#include <cstdint>
#include <functional>
#include <list>
#include <mutex>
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
  Tile_layer  layer = Tile_layer::Imagery;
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
  Tile_status               status = Tile_status::Missing;
  std::vector<std::uint8_t> bytes;
};

class Tile_cache
{
 public:
  explicit Tile_cache(Http_client& http, std::size_t capacity = 256);

  void        set_capacity(std::size_t capacity);
  Tile_data*  try_get(const Tile_key& key); // nullptr if missing; may start fetch
  void        request(const Tile_key& key);
  void        poll();
  std::size_t ready_count() const { return m_map.size(); }

  static std::string imagery_url(const geo::Tile_id& id);
  static std::string elevation_url(const geo::Tile_id& id);

 private:
  void touch_(const Tile_key& key);
  void evict_();
  void on_http_(Tile_key key, Http_response resp);

  Http_client&                                                 m_http;
  std::size_t                                                  m_capacity;
  std::unordered_map<Tile_key, Tile_data, Tile_key_hash>       m_map;
  std::list<Tile_key>                                          m_lru;
  std::unordered_map<Tile_key, std::list<Tile_key>::iterator, Tile_key_hash> m_lru_it;
};
} // namespace tiles

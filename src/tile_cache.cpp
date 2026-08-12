#include "tile_cache.h"

#include "decoder_imagery.h"

#include <cstdio>
#include <utility>

namespace tiles
{
namespace
{
constexpr const char* c_elevation_base =
    "https://elevation3d.arcgis.com/arcgis/rest/services/WorldElevation3D/Terrain3D/ImageServer/tile";
} // namespace

Tile_cache::Tile_cache(Http_client& http, std::size_t capacity)
  : m_http(http)
  , m_capacity(capacity == 0 ? 1 : capacity)
{
}

void Tile_cache::set_capacity(std::size_t capacity)
{
  m_capacity = capacity == 0 ? 1 : capacity;
  evict_();
}

void Tile_cache::set_basemap_catalog(std::vector<Basemap_def> catalog)
{
  m_catalog       = std::move(catalog);
  m_basemap_index = 0;
}

void Tile_cache::set_basemap(int index)
{
  if (index < 0 || index >= static_cast<int>(m_catalog.size()) || index == m_basemap_index)
    return;
  m_basemap_index = index;

  // Drop cached/in-flight Imagery so the old provider's tiles are not shown under the new one;
  // Elevation is provider-independent here and stays cached.
  for (auto it = m_map.begin(); it != m_map.end();)
  {
    if (it->first.layer == Tile_layer::Imagery)
    {
      cancel_http_(it->second);
      it = m_map.erase(it);
    }
    else
    {
      ++it;
    }
  }
}

const Basemap_def* Tile_cache::current_basemap() const
{
  if (m_basemap_index < 0 || m_basemap_index >= static_cast<int>(m_catalog.size()))
    return nullptr;
  return &m_catalog[m_basemap_index];
}

std::string Tile_cache::imagery_url(const geo::Tile_id& id) const
{
  const Basemap_def* def = current_basemap();
  if (!def)
    return {};
  return expand_tile_url(def->url_template, id.z, id.x, id.y);
}

std::string Tile_cache::elevation_url(const geo::Tile_id& id)
{
  char buf[512];
  std::snprintf(buf, sizeof(buf), "%s/%d/%d/%d", c_elevation_base, id.z, id.y, id.x);
  return buf;
}

void Tile_cache::touch_(Tile_data& data)
{
  data.last_used = m_frame;
}

void Tile_cache::cancel_http_(Tile_data& data)
{
  if (data.http_id == 0)
    return;
  m_http.cancel(data.http_id);
  data.http_id = 0;
}

#if 0 // Previous strategy: classic LRU list (front = most recent, evict from back).
void Tile_cache::touch_lru_(const Tile_key& key) { /* ... */ }
void Tile_cache::evict_lru_() { /* ... */ }
#endif

// Evict by last access (last_used): oldest first. Loading entries are cancelled then dropped.
void Tile_cache::evict_()
{
  while (m_map.size() > m_capacity)
  {
    auto          victim   = m_map.end();
    std::uint64_t best_age = UINT64_MAX;

    for (auto it = m_map.begin(); it != m_map.end(); ++it)
    {
      if (victim == m_map.end() || it->second.last_used < best_age)
      {
        victim   = it;
        best_age = it->second.last_used;
      }
    }

    if (victim == m_map.end())
      break;

    cancel_http_(victim->second);
    m_map.erase(victim);
  }
}

void Tile_cache::request(const Tile_key& key)
{
  auto it = m_map.find(key);
  if (it != m_map.end())
  {
    if (it->second.status != Tile_status::Missing)
    {
      touch_(it->second);
      return;
    }
  }

  Tile_data data;
  data.status = Tile_status::Loading;
  touch_(data);
  m_map[key] = std::move(data);
  evict_();

  // Re-find: eviction may have run (should not remove the key we just inserted if capacity > 0).
  it = m_map.find(key);
  if (it == m_map.end())
    return;

  const std::string url =
      (key.layer == Tile_layer::Imagery) ? imagery_url(key.id) : elevation_url(key.id);

  it->second.http_id =
      m_http.get(url, [this, key](Http_response resp) { on_http_(key, std::move(resp)); });
}

Tile_data* Tile_cache::peek_ready_(const Tile_key& key)
{
  auto it = m_map.find(key);
  if (it == m_map.end() || it->second.status != Tile_status::Ready)
    return nullptr;
  touch_(it->second);
  return &it->second;
}

Tile_data* Tile_cache::try_get(const Tile_key& key)
{
  auto it = m_map.find(key);
  if (it == m_map.end())
  {
    request(key);
    return nullptr;
  }
  touch_(it->second);
  if (it->second.status == Tile_status::Ready)
    return &it->second;
  if (it->second.status == Tile_status::Failed || it->second.status == Tile_status::Missing)
    return &it->second;
  return nullptr;
}

Tile_render_source Tile_cache::find_render_source(const Tile_key& key)
{
  Tile_render_source out;
  out.request_id = key.id;
  out.source_id  = key.id;

  // Always pull the desired tile; refine when it arrives. Failed (including Esri's
  // "Map data not yet available" JPEG) is not Ready, so ancestors are used instead.
  request(key);

  if (Tile_data* exact = peek_ready_(key))
  {
    out.data        = exact;
    out.source_id   = key.id;
    out.uv          = {};
    out.is_fallback = false;
    return out;
  }

  // Walk ancestors for a Ready stand-in (blurry but covers the mesh).
  geo::Tile_id id = key.id;
  while (id.z > 0)
  {
    id = geo::parent_tile(id);
    Tile_key parent_key{key.layer, id};
    if (Tile_data* parent = peek_ready_(parent_key))
    {
      out.data        = parent;
      out.source_id   = id;
      out.uv          = geo::tile_uv_rect_in_ancestor(key.id, id);
      out.is_fallback = true;
      return out;
    }
  }

  // Cold start: kick the parent so the next frames can fall back sooner.
  if (key.id.z > 0)
    request(Tile_key{key.layer, geo::parent_tile(key.id)});

  return out;
}

void Tile_cache::on_http_(Tile_key key, Http_response resp)
{
  auto it = m_map.find(key);
  if (it == m_map.end())
    return;

  it->second.http_id = 0;

  if (resp.error == "cancelled")
  {
    m_map.erase(it);
    return;
  }

  if (resp.status == 200 && !resp.body.empty() && resp.error.empty())
  {
    if (key.layer == Tile_layer::Imagery && is_no_data_imagery(resp.body.data(), resp.body.size()))
    {
      it->second.status = Tile_status::Failed;
      it->second.bytes.clear();
    }
    else
    {
      it->second.status = Tile_status::Ready;
      it->second.bytes  = std::move(resp.body);
    }
  }
  else
  {
    it->second.status = Tile_status::Failed;
    it->second.bytes.clear();
  }
  touch_(it->second);
}

void Tile_cache::poll()
{
  ++m_frame;
  if (m_frame == 0)
    m_frame = 1;
  m_http.poll();
}

void Tile_cache::cancel_unneeded_downloads()
{
  for (auto it = m_map.begin(); it != m_map.end();)
  {
    if (it->second.status == Tile_status::Loading && it->second.last_used < m_frame)
    {
      cancel_http_(it->second);
      it = m_map.erase(it);
    }
    else
    {
      ++it;
    }
  }
}

void Tile_cache::clear()
{
  for (auto& kv : m_map)
    cancel_http_(kv.second);
  m_map.clear();
}

Tile_cache_stats Tile_cache::stats() const
{
  Tile_cache_stats s;
  s.capacity = static_cast<int>(m_capacity);
  s.entries  = static_cast<int>(m_map.size());
  for (const auto& kv : m_map)
  {
    switch (kv.second.status)
    {
    case Tile_status::Ready:
      ++s.ready;
      s.ready_bytes += kv.second.bytes.size();
      break;
    case Tile_status::Loading:
      ++s.loading;
      break;
    case Tile_status::Failed:
      ++s.failed;
      break;
    case Tile_status::Missing:
      break;
    }
  }
  return s;
}
} // namespace tiles

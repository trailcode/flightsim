#include "tile_cache.h"

#include "decoder_imagery.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace tiles
{
namespace
{
constexpr const char* c_elevation_base =
    "https://elevation3d.arcgis.com/arcgis/rest/services/WorldElevation3D/Terrain3D/ImageServer/tile";
} // namespace

bool elevation_uv_height_range(const Elevation_tile& elev, const geo::Tile_uv_rect& uv, double& out_min_m, double& out_max_m)
{
  if (elev.width < 1 || elev.height < 1)
    return false;

  const int w = elev.width;
  const int h = elev.height;
  if (static_cast<int>(elev.heights_m.size()) < w * h)
    return false;

  const double u0 = std::clamp(uv.u_offset, 0.0, 1.0);
  const double v0 = std::clamp(uv.v_offset, 0.0, 1.0);
  const double u1 = std::clamp(uv.u_offset + uv.uv_scale, 0.0, 1.0);
  const double v1 = std::clamp(uv.v_offset + uv.uv_scale, 0.0, 1.0);

  auto col = [w](double u)
  {
    if (w == 1)
      return 0;
    return std::clamp(static_cast<int>(std::floor(u * static_cast<double>(w - 1))), 0, w - 1);
  };
  auto row = [h](double v)
  {
    if (h == 1)
      return 0;
    return std::clamp(static_cast<int>(std::floor(v * static_cast<double>(h - 1))), 0, h - 1);
  };
  auto col_ceil = [w](double u)
  {
    if (w == 1)
      return 0;
    return std::clamp(static_cast<int>(std::ceil(u * static_cast<double>(w - 1))), 0, w - 1);
  };
  auto row_ceil = [h](double v)
  {
    if (h == 1)
      return 0;
    return std::clamp(static_cast<int>(std::ceil(v * static_cast<double>(h - 1))), 0, h - 1);
  };

  const int x0 = std::min(col(u0), col_ceil(u0));
  const int x1 = std::max(col(u1), col_ceil(u1));
  const int y0 = std::min(row(v0), row_ceil(v0));
  const int y1 = std::max(row(v1), row_ceil(v1));

  bool   any = false;
  double mn  = 0.0;
  double mx  = 0.0;
  for (int y = y0; y <= y1; ++y)
  {
    for (int x = x0; x <= x1; ++x)
    {
      const float s = elev.heights_m[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)];
      if (!std::isfinite(s) || s == elev.no_data)
        continue;

      if (!any)
      {
        mn  = static_cast<double>(s);
        mx  = mn;
        any = true;
      }
      else
      {
        mn = std::min(mn, static_cast<double>(s));
        mx = std::max(mx, static_cast<double>(s));
      }
    }
  }

  if (!any)
    return false;

  out_min_m = mn;
  out_max_m = mx;
  return true;
}

geo::Tile_id elevation_request_id(const geo::Tile_id& imagery_id, float lod_multiplier)
{
  geo::Tile_id e = imagery_id;
  while (e.z > c_elevation_max_z)
    e = geo::parent_tile(e);

  double mul = static_cast<double>(lod_multiplier);
  if (mul < 0.05)
    mul = 0.05;

  int drop = 0;
  if (mul < 1.0)
    drop = static_cast<int>(std::lround(std::log2(1.0 / mul)));

  int target_z = e.z - drop;
  if (target_z < 0)
    target_z = 0;

  while (e.z > target_z)
    e = geo::parent_tile(e);
  return e;
}

int elevation_mesh_res(const geo::Tile_id& imagery_id, const geo::Tile_id& elevation_id)
{
  int dz = imagery_id.z - elevation_id.z;
  if (dz < 0)
    dz = 0;

  int res = c_elevation_mesh_res_at_match;
  while (dz > 0 && res > c_elevation_mesh_res_min)
  {
    res /= 2;
    --dz;
  }
  if (res < c_elevation_mesh_res_min)
    res = c_elevation_mesh_res_min;
  return res;
}

Tile_cache::Tile_cache(Http_client& http, std::size_t capacity, std::string store_path)
    : m_http(http)
    , m_store(std::move(store_path))
    , m_capacity(capacity == 0 ? 1 : capacity)
{
}

void Tile_cache::set_capacity(std::size_t capacity)
{
  m_capacity = capacity == 0 ? 1 : capacity;
  evict_();
}

void Tile_cache::clear_tally()
{
  m_tally[0]       = {};
  m_tally[1]       = {};
  m_tally_frame[0] = {};
  m_tally_frame[1] = {};
}

void Tile_cache::set_tally_totals_enabled(bool enabled)
{
  if (enabled == m_tally_totals)
    return;

  m_tally_totals = enabled;
  clear_tally();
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
      cancel_loads_(it->second);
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

void Tile_cache::touch_(Tile_data& data) { data.last_used = m_frame; }

void Tile_cache::pin(const Tile_key& key)
{
  auto it = m_map.find(key);
  if (it == m_map.end())
    return;
  else
    ++it->second.pin_count;
}

void Tile_cache::unpin(const Tile_key& key)
{
  auto it = m_map.find(key);
  if (it == m_map.end())
    return;
  if (it->second.pin_count == 0)
    return;
  else
    --it->second.pin_count;
}

bool Tile_cache::contains(const Tile_key& key) const { return m_map.find(key) != m_map.end(); }

int Tile_cache::pin_count(const Tile_key& key) const
{
  auto it = m_map.find(key);
  if (it == m_map.end())
    return 0;
  else
    return it->second.pin_count;
}

void Tile_cache::cancel_loads_(Tile_data& data)
{
  if (data.store_id != 0)
  {
    m_store.cancel(data.store_id);
    data.store_id = 0;
  }

  if (data.http_id != 0)
  {
    m_http.cancel(data.http_id);
    data.http_id = 0;
  }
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
      if (it->second.pin_count > 0)
        continue;
      if (it->second.img_decode_pending || it->second.elev_decode_pending)
        continue;
      if (victim == m_map.end() || it->second.last_used < best_age)
      {
        victim   = it;
        best_age = it->second.last_used;
      }
    }

    if (victim == m_map.end())
      break;

    cancel_loads_(victim->second);
    m_map.erase(victim);
  }
}

void Tile_cache::request(const Tile_key& key)
{
  note_request_url_(key);

  auto it = m_map.find(key);
  if (it != m_map.end())
  {
    const bool stalled = it->second.status == Tile_status::Loading && it->second.store_id == 0 && it->second.http_id == 0;
    if (!stalled && it->second.status != Tile_status::Missing)
    {
      if (it->second.status == Tile_status::Ready && it->second.last_used != m_frame)
        add_ram_(key.layer, true);
      touch_(it->second);
      return;
    }
  }

  add_ram_(key.layer, false);

  if (it == m_map.end())
  {
    Tile_data data;
    data.status = Tile_status::Loading;
    touch_(data);
    m_map[key] = std::move(data);
    evict_();
    it = m_map.find(key);
    if (it == m_map.end())
      return;
  }
  else
    touch_(it->second);

  if (!m_disk_cache_enabled)
    start_http_(key, it->second);
  else
  {
    const std::string url = (key.layer == Tile_layer::Imagery) ? imagery_url(key.id) : elevation_url(key.id);
    it->second.store_id   = m_store.get(url, [this, key](Tile_store_result result) { on_store_(key, std::move(result)); });
  }
}

void Tile_cache::note_request_url_(const Tile_key& key)
{
  if (!m_request_log_enabled)
    return;

  const std::string url = (key.layer == Tile_layer::Imagery) ? imagery_url(key.id) : elevation_url(key.id);
  if (url.empty())
    return;

  if (m_request_log_seen.insert(url).second)
    m_request_log.push_back(url);
}

void Tile_cache::begin_request_log()
{
  m_request_log.clear();
  m_request_log_seen.clear();
  m_request_log_enabled = true;
}

void Tile_cache::end_request_log() { m_request_log_enabled = false; }

void Tile_cache::stop_disk_ensure()
{
  ++m_ensure_gen;
  m_ensure_queue.clear();
  m_ensure_inflight = 0;
  m_ensure_active   = false;
}

void Tile_cache::start_disk_ensure(std::vector<std::string> urls)
{
  stop_disk_ensure();

  std::unordered_set<std::string> seen;
  for (std::string& url : urls)
  {
    if (url.empty() || !seen.insert(url).second)
      continue;
    m_ensure_queue.push_back(std::move(url));
  }

  m_ensure_total    = static_cast<int>(m_ensure_queue.size());
  m_ensure_done     = 0;
  m_ensure_failed   = 0;
  m_ensure_inflight = 0;
  m_ensure_active   = m_ensure_total > 0;
}

Disk_ensure_stats Tile_cache::disk_ensure_stats() const
{
  Disk_ensure_stats s;
  s.active  = m_ensure_active;
  s.total   = m_ensure_total;
  s.done    = m_ensure_done;
  s.failed  = m_ensure_failed;
  s.pending = static_cast<int>(m_ensure_queue.size()) + m_ensure_inflight;
  return s;
}

void Tile_cache::finish_ensure_item_(bool ok)
{
  if (ok)
    ++m_ensure_done;
  else
    ++m_ensure_failed;

  if (m_ensure_inflight > 0)
    --m_ensure_inflight;

  if (m_ensure_queue.empty() && m_ensure_inflight == 0)
    m_ensure_active = false;
}

void Tile_cache::on_ensure_store_(std::uint64_t gen, std::string url, Tile_store_result result)
{
  if (gen != m_ensure_gen)
    return;

  if (result.error == "cancelled")
  {
    finish_ensure_item_(false);
    return;
  }

  if (result.hit && !result.body.empty())
  {
    finish_ensure_item_(true);
    return;
  }

  const std::uint64_t g = gen;
  m_http.get(url, [this, g, url](Http_response resp) { on_ensure_http_(g, url, std::move(resp)); });
}

void Tile_cache::on_ensure_http_(std::uint64_t gen, std::string url, Http_response resp)
{
  if (gen != m_ensure_gen)
    return;

  if (resp.status != 200 || resp.body.empty() || !resp.error.empty())
    finish_ensure_item_(false);
  else if (is_no_data_imagery(resp.body.data(), resp.body.size()))
    finish_ensure_item_(false);
  else
  {
    m_store.put(url, resp.body);
    finish_ensure_item_(true);
  }
}

void Tile_cache::pump_disk_ensure_()
{
  if (!m_ensure_active)
    return;

  int cap = static_cast<int>(m_http.max_concurrent_downloads());
  if (cap < 1)
    cap = 1;

  while (m_ensure_inflight < cap && !m_ensure_queue.empty())
  {
    std::string url = std::move(m_ensure_queue.front());
    m_ensure_queue.pop_front();
    ++m_ensure_inflight;
    const std::uint64_t gen = m_ensure_gen;
    m_store.get(url, [this, gen, url](Tile_store_result result) { on_ensure_store_(gen, url, std::move(result)); });
  }

  if (m_ensure_queue.empty() && m_ensure_inflight == 0)
    m_ensure_active = false;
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

  request(key);

  auto usable = [&](const Tile_key& k, Tile_data* data) -> bool
  {
    if (!data)
      return false;
    kick_decode_(k);
    if (k.layer == Tile_layer::Imagery)
      return imagery_decoded_(*data);
    return elevation_decoded_(*data);
  };

  if (Tile_data* exact = peek_ready_(key))
  {
    if (usable(key, exact))
    {
      out.data        = exact;
      out.source_id   = key.id;
      out.uv          = {};
      out.is_fallback = false;
      return out;
    }
  }

  geo::Tile_id id = key.id;
  while (id.z > 0)
  {
    id = geo::parent_tile(id);
    Tile_key parent_key{key.layer, id};
    if (Tile_data* parent = peek_ready_(parent_key))
    {
      if (usable(parent_key, parent))
      {
        out.data        = parent;
        out.source_id   = id;
        out.uv          = geo::tile_uv_rect_in_ancestor(key.id, id);
        out.is_fallback = true;
        return out;
      }
    }
  }

  if (key.id.z > 0)
    request(Tile_key{key.layer, geo::parent_tile(key.id)});

  return out;
}

bool Tile_cache::peek_elevation_height_range(const geo::Tile_id& imagery_id, double& out_min_m, double& out_max_m,
                                             geo::Tile_id& out_source)
{
  geo::Tile_id id = imagery_id;
  while (id.z > c_elevation_max_z)
    id = geo::parent_tile(id);

  while (true)
  {
    const Tile_key key{Tile_layer::Elevation, id};
    if (Tile_data* data = peek_ready_(key))
    {
      kick_decode_(key);
      if (elevation_decoded_(*data))
      {
        const geo::Tile_uv_rect uv = geo::tile_uv_rect_in_ancestor(imagery_id, id);
        if (elevation_uv_height_range(*data->decoded_elev, uv, out_min_m, out_max_m))
        {
          out_source = id;
          return true;
        }
      }
    }

    if (id.z == 0)
      break;
    else
      id = geo::parent_tile(id);
  }

  return false;
}

void Tile_cache::start_http_(const Tile_key& key, Tile_data& data)
{
  const std::string url = (key.layer == Tile_layer::Imagery) ? imagery_url(key.id) : elevation_url(key.id);
  data.http_id          = m_http.get(url, [this, key](Http_response resp) { on_http_(key, std::move(resp)); });
}

void Tile_cache::apply_ready_bytes_(const Tile_key& key, Tile_data& data, std::vector<std::uint8_t> body, bool persist)
{
  data.decoded_elev        = {};
  data.elev_decode_failed  = false;
  data.elev_decode_pending = false;
  data.decoded_img         = {};
  data.img_decode_failed   = false;
  data.img_decode_pending  = false;

  if (key.layer == Tile_layer::Imagery && is_no_data_imagery(body.data(), body.size()))
  {
    data.status = Tile_status::Failed;
    data.bytes.clear();
    return;
  }

  data.status = Tile_status::Ready;
  data.bytes  = std::move(body);
  if (persist && m_disk_cache_enabled)
    m_store.put((key.layer == Tile_layer::Imagery) ? imagery_url(key.id) : elevation_url(key.id), data.bytes);
  kick_decode_(key);
}

void Tile_cache::on_store_(Tile_key key, Tile_store_result result)
{
  auto it = m_map.find(key);
  if (it == m_map.end())
    return;

  if (it->second.store_id != result.request_id)
    return;

  it->second.store_id = 0;

  if (result.error == "cancelled")
  {
    m_map.erase(it);
    return;
  }

  if (result.hit && !result.body.empty())
  {
    add_disk_(key.layer, true);
    apply_ready_bytes_(key, it->second, std::move(result.body), false);
    touch_(it->second);
    return;
  }

  add_disk_(key.layer, false);
  start_http_(key, it->second);
}

void Tile_cache::on_http_(Tile_key key, Http_response resp)
{
  auto it = m_map.find(key);
  if (it == m_map.end())
    return;

  if (it->second.http_id != resp.request_id)
    return;

  it->second.http_id = 0;

  if (resp.error == "cancelled")
  {
    m_map.erase(it);
    return;
  }

  if (resp.status != 200 || resp.body.empty() || !resp.error.empty())
  {
    it->second.decoded_elev        = {};
    it->second.elev_decode_failed  = false;
    it->second.elev_decode_pending = false;
    it->second.decoded_img         = {};
    it->second.img_decode_failed   = false;
    it->second.img_decode_pending  = false;
    it->second.status              = Tile_status::Failed;
    it->second.bytes.clear();
  }
  else
    apply_ready_bytes_(key, it->second, std::move(resp.body), true);
  touch_(it->second);
}

void Tile_cache::poll()
{
  ++m_frame;
  if (m_frame == 0)
    m_frame = 1;
  m_tally_frame[0] = {};
  m_tally_frame[1] = {};
  m_store.poll();
  m_http.poll();
  pump_disk_ensure_();
  m_jobs.poll();
}

bool Tile_cache::imagery_decoded_(const Tile_data& d) const { return !d.decoded_img.rgba.empty(); }

bool Tile_cache::elevation_decoded_(const Tile_data& d) const { return d.decoded_elev && !d.decoded_elev->heights_m.empty(); }

void Tile_cache::kick_decode_(const Tile_key& key)
{
  auto it = m_map.find(key);
  if (it == m_map.end() || it->second.status != Tile_status::Ready)
    return;

  Tile_data& d = it->second;
  if (key.layer == Tile_layer::Imagery)
  {
    if (d.img_decode_failed || d.img_decode_pending || imagery_decoded_(d))
      return;

    d.img_decode_pending = true;
    ++d.decode_gen;
    const std::uint64_t gen    = d.decode_gen;
    auto                bytes  = d.bytes;
    auto                out    = std::make_shared<Image_rgba>();
    auto                failed = std::make_shared<bool>(false);

    m_jobs.submit(
        [bytes = std::move(bytes), out, failed]()
        {
          std::string err;
          if (!decode_image_rgba(bytes.data(), bytes.size(), *out, err) || out->width <= 0)
          {
            *failed = true;
            *out    = {};
          }
        },
        [this, key, gen, out, failed]()
        {
          auto jt = m_map.find(key);
          if (jt == m_map.end() || jt->second.decode_gen != gen)
            return;
          jt->second.img_decode_pending = false;
          if (*failed)
          {
            jt->second.img_decode_failed = true;
            jt->second.decoded_img       = {};
          }
          else
            jt->second.decoded_img = std::move(*out);
        });
  }
  else
  {
    if (d.elev_decode_failed || d.elev_decode_pending || elevation_decoded_(d))
      return;

    d.elev_decode_pending = true;
    ++d.decode_gen;
    const std::uint64_t gen    = d.decode_gen;
    auto                bytes  = d.bytes;
    auto                out    = std::make_shared<Elevation_tile>();
    auto                failed = std::make_shared<bool>(false);

    m_jobs.submit(
        [bytes = std::move(bytes), out, failed]()
        {
          std::string err;
          if (!decode_lerc_elevation(bytes.data(), bytes.size(), *out, err) || out->heights_m.empty())
          {
            *failed = true;
            *out    = {};
          }
        },
        [this, key, gen, out, failed]()
        {
          auto jt = m_map.find(key);
          if (jt == m_map.end() || jt->second.decode_gen != gen)
            return;
          jt->second.elev_decode_pending = false;
          if (*failed)
          {
            jt->second.elev_decode_failed = true;
            jt->second.decoded_elev       = {};
          }
          else
            jt->second.decoded_elev = std::move(out);
        });
  }
}

void Tile_cache::cancel_unneeded_downloads()
{
  for (auto it = m_map.begin(); it != m_map.end();)
  {
    if (it->second.status == Tile_status::Loading && it->second.last_used < m_frame)
    {
      cancel_loads_(it->second);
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
  m_jobs.bump_epoch();
  for (auto& kv : m_map)
    cancel_loads_(kv.second);
  m_map.clear();
}

void Tile_cache::clear_disk()
{
  stop_disk_ensure();
  m_store.clear();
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
  const Tile_store_stats st = m_store.stats();
  s.store_bytes             = st.bytes;
  s.store_entries           = st.entries;
  s.imagery                 = m_tally[0];
  s.elevation               = m_tally[1];
  s.imagery_frame           = m_tally_frame[0];
  s.elevation_frame         = m_tally_frame[1];
  return s;
}

Tile_layer_tally& Tile_cache::tally_(Tile_layer layer)
{
  if (layer == Tile_layer::Elevation)
    return m_tally[1];
  else
    return m_tally[0];
}

Tile_layer_tally& Tile_cache::tally_frame_(Tile_layer layer)
{
  if (layer == Tile_layer::Elevation)
    return m_tally_frame[1];
  else
    return m_tally_frame[0];
}

void Tile_cache::add_ram_(Tile_layer layer, bool hit)
{
  Tile_layer_tally& frame = tally_frame_(layer);
  if (!hit)
    ++frame.ram_misses;
  else
    ++frame.ram_hits;

  if (m_tally_totals)
  {
    Tile_layer_tally& all = tally_(layer);
    if (!hit)
      ++all.ram_misses;
    else
      ++all.ram_hits;
  }
}

void Tile_cache::add_disk_(Tile_layer layer, bool hit)
{
  Tile_layer_tally& frame = tally_frame_(layer);
  if (!hit)
    ++frame.disk_misses;
  else
    ++frame.disk_hits;

  if (m_tally_totals)
  {
    Tile_layer_tally& all = tally_(layer);
    if (!hit)
      ++all.disk_misses;
    else
      ++all.disk_hits;
  }
}
} // namespace tiles

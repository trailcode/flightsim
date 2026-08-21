#pragma once

#include "web_mercator.h"
#include "basemap_config.h"
#include "http_client.h"
#include "tile_store.h"
#include "tile_manifest.h"
#include "lerc_decoder.h"
#include "decoder_imagery.h"
#include "job_cpu.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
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
  std::uint64_t             store_id  = 0; // Tile_store get id while Loading from disk
  std::uint64_t             http_id   = 0; // Http_client request id while Loading
  std::vector<std::uint8_t> bytes;
  // Elevation: decoded height grid (shared so mesh jobs can keep it after eviction).
  std::shared_ptr<Elevation_tile> decoded_elev;
  bool                            elev_decode_failed  = false;
  bool                            elev_decode_pending = false;
  // Imagery: decoded RGBA, filled on a CPU worker.
  Image_rgba                      decoded_img;
  bool                            img_decode_failed  = false;
  bool                            img_decode_pending = false;
  std::uint64_t                   decode_gen         = 0;
  int                             pin_count          = 0; // GPU tiles using this entry; LRU will not evict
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

struct Tile_layer_tally
{
  std::uint64_t ram_hits    = 0;
  std::uint64_t ram_misses  = 0;
  std::uint64_t disk_hits   = 0;
  std::uint64_t disk_misses = 0;
};

struct Tile_cache_stats
{
  int           capacity      = 0;
  int           entries       = 0;
  int           ready         = 0;
  int           loading       = 0;
  int           failed        = 0;
  std::size_t   ready_bytes   = 0;
  std::uint64_t store_bytes   = 0;
  int           store_entries = 0;
  Tile_layer_tally imagery;
  Tile_layer_tally elevation;
  Tile_layer_tally imagery_frame;
  Tile_layer_tally elevation_frame;
};

class Tile_cache
{
 public:
  // store_path empty: platform default. ":memory:" is an in-process SQLite DB (tests).
  explicit Tile_cache(Http_client& http, std::size_t capacity = 256, std::string store_path = {});

  void               set_capacity(std::size_t capacity);
  // When false, RAM misses go straight to HTTP and successful bodies are not written to disk.
  // Existing store files are left in place. Default true.
  void               set_disk_cache_enabled(bool enabled) { m_disk_cache_enabled = enabled; }
  bool               disk_cache_enabled() const { return m_disk_cache_enabled; }
  void               set_disk_cache_max_bytes(std::uint64_t n) { m_store.set_max_bytes(n); }
  std::uint64_t      disk_cache_max_bytes() const { return m_store.max_bytes(); }
  // When true, accumulate session RAM/disk hit-miss. Toggling resets the totals. Default true.
  void               set_tally_totals_enabled(bool enabled);
  bool               tally_totals_enabled() const { return m_tally_totals; }
  void               clear_tally();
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
  // Min/max height in `imagery_id`'s footprint from a decoded Elevation ancestor already in
  // the map. Does not start HTTP. Ready-but-undecoded ancestors get `kick_decode_` for later
  // frames. Writes `out_source` when true.
  bool               peek_elevation_height_range(const geo::Tile_id& imagery_id, double& out_min_m, double& out_max_m,
                                                 geo::Tile_id& out_source);
  void               request(const Tile_key& key);
  void               begin_request_log();
  void               end_request_log();
  bool               request_log_enabled() const { return m_request_log_enabled; }
  const std::vector<std::string>& request_log() const { return m_request_log; }
  // Fetch missing URLs into the disk store (no RAM decode). Replaces any in-flight ensure.
  void               start_disk_ensure(std::vector<std::string> urls);
  void               stop_disk_ensure();
  Disk_ensure_stats  disk_ensure_stats() const;
  // Keep an entry out of LRU eviction while GPU tiles still sample it (elevation grids).
  void               pin(const Tile_key& key);
  void               unpin(const Tile_key& key);
  bool               contains(const Tile_key& key) const;
  int                pin_count(const Tile_key& key) const;
  void               poll(); // Frame stamp, store, HTTP completions, then CPU decode/mesh jobs.
  // After visible tiles are touched: cancel Loading downloads not used this frame.
  void               cancel_unneeded_downloads();
  void               clear(); // Drop RAM entries; cancels in-flight store/HTTP/CPU jobs. Disk store is kept.
  Job_cpu&           cpu_jobs() { return m_jobs; }
  Tile_cache_stats   stats() const;
  std::size_t        capacity() const { return m_capacity; }
  std::size_t        entry_count() const { return m_map.size(); }

  std::string        imagery_url(const geo::Tile_id& id) const;
  static std::string elevation_url(const geo::Tile_id& id);

 private:
  void       note_request_url_(const Tile_key& key);
  void       pump_disk_ensure_();
  void       on_ensure_store_(std::uint64_t gen, std::string url, Tile_store_result result);
  void       on_ensure_http_(std::uint64_t gen, std::string url, Http_response resp);
  void       finish_ensure_item_(bool ok);
  void       touch_(Tile_data& data);
  void       evict_();
  void       cancel_loads_(Tile_data& data);
  void       start_http_(const Tile_key& key, Tile_data& data);
  void       apply_ready_bytes_(const Tile_key& key, Tile_data& data, std::vector<std::uint8_t> body, bool persist);
  void       on_store_(Tile_key key, Tile_store_result result);
  void       on_http_(Tile_key key, Http_response resp);
  void       kick_decode_(const Tile_key& key);
  Tile_data* peek_ready_(const Tile_key& key);
  bool       imagery_decoded_(const Tile_data& d) const;
  bool       elevation_decoded_(const Tile_data& d) const;
  void       add_ram_(Tile_layer layer, bool hit);
  void       add_disk_(Tile_layer layer, bool hit);
  Tile_layer_tally& tally_(Tile_layer layer);
  Tile_layer_tally& tally_frame_(Tile_layer layer);

  Http_client&                                           m_http;
  Tile_store                                             m_store;
  std::size_t                                            m_capacity;
  bool                                                   m_disk_cache_enabled = true;
  bool                                                   m_tally_totals       = true;
  std::uint64_t                                          m_frame              = 1;
  std::vector<Basemap_def>                               m_catalog;
  int                                                    m_basemap_index = 0;
  std::unordered_map<Tile_key, Tile_data, Tile_key_hash> m_map;
  Job_cpu                                                m_jobs{c_default_cpu_workers};
  Tile_layer_tally                                       m_tally[2];
  Tile_layer_tally                                       m_tally_frame[2];
  bool                                                   m_request_log_enabled = false;
  std::vector<std::string>                               m_request_log;
  std::unordered_set<std::string>                        m_request_log_seen;
  std::uint64_t                                          m_ensure_gen      = 1;
  bool                                                   m_ensure_active   = false;
  int                                                    m_ensure_total    = 0;
  int                                                    m_ensure_done     = 0;
  int                                                    m_ensure_failed   = 0;
  int                                                    m_ensure_inflight = 0;
  std::deque<std::string>                                m_ensure_queue;
};

// Esri WorldElevation3D/Terrain3D advertised LODs are 0..16. Requesting finer z 404s;
// the renderer caps elevation keys at this level and UV-samples descendants in the ancestor.
constexpr int c_elevation_max_z = 16;

// Elevation tile for an imagery tile. lod_multiplier 1.0 = same z (after the max-z cap);
// 0.5 = one zoom coarser, 0.25 = two, etc. Values above 1.0 stay at the imagery tile z
// (a single mesh cannot stitch finer elevation tiles).
geo::Tile_id elevation_request_id(const geo::Tile_id& imagery_id, float lod_multiplier);

// Quads per tile edge. c_elevation_mesh_res_at_match when elevation z matches the imagery
// tile; halves for each zoom the elevation tile is coarser, down to c_elevation_mesh_res_min.
constexpr int c_elevation_mesh_res_at_match = 16;
constexpr int c_elevation_mesh_res_min      = 4;
int           elevation_mesh_res(const geo::Tile_id& imagery_id, const geo::Tile_id& elevation_id);

// Min/max finite height in the UV rectangle of an elevation grid (v=0 north). False if empty / all no-data.
bool elevation_uv_height_range(const Elevation_tile& elev, const geo::Tile_uv_rect& uv, double& out_min_m,
                               double& out_max_m);
} // namespace tiles

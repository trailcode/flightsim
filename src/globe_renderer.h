#pragma once

#include "globe_camera.h"
#include "web_mercator.h"
#include "tile_cache.h"
#include "mesh_terrain.h"
#include "buildings_osm.h"

#include <webgpu/webgpu.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace globe
{
struct Globe_stats
{
  int                     lod_level_min     = 0;
  int                     lod_level_max     = 0;
  int                     tiles_drawn       = 0;
  int                     tiles_loading     = 0;
  int                     tiles_ready       = 0;
  int                     tiles_visible     = 0;
  int                     culled_horizon    = 0;
  int                     culled_frustum    = 0;
  double                  near_m            = 0.0;
  double                  far_m             = 0.0;
  int                     cache_capacity    = 0;
  int                     cache_entries     = 0;
  int                     cache_ready       = 0;
  int                     cache_loading     = 0;
  int                     cache_failed      = 0;
  int                     store_entries     = 0;
  int                     gpu_tiles         = 0;
  int                     mesh_res_min      = 0;
  int                     mesh_res_max      = 0;
  std::size_t             cache_ready_bytes = 0;
  std::uint64_t           store_bytes       = 0;
  tiles::Tile_layer_tally cache_imagery;
  tiles::Tile_layer_tally cache_elevation;
  tiles::Tile_layer_tally cache_imagery_frame;
  tiles::Tile_layer_tally cache_elevation_frame;
};

// Draw set for a selected list: GPU-ready selected tiles, ancestor meshes that cover holes,
// and ready descendant meshes when a coarser selected tile is not exact yet.
// `gpu_exact` is the subset of `gpu_ready` that has this tile's own imagery (and elevation
// when used). The two-set overload treats every ready id as exact.
// A fallback ancestor suppresses its selected descendants so meshes do not overlap.
// Exact descendants of a non-exact selected tile are drawn on zoom-out; that selected tile
// (or a coarser ancestor) is hidden only when the descendants fully cover it.
std::vector<geo::Tile_id> gpu_draw_ids(const std::vector<geo::Tile_id>&                           selected,
                                       const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& gpu_ready);
std::vector<geo::Tile_id> gpu_draw_ids(const std::vector<geo::Tile_id>&                           selected,
                                       const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& gpu_ready,
                                       const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& gpu_exact);

// Streams ArcGIS World Imagery onto ECEF tile meshes with Esri Terrain3D elevation.
constexpr int c_min_gpu_uploads_per_frame     = 1;
constexpr int c_max_gpu_uploads_per_frame     = 64;
constexpr int c_default_gpu_uploads_per_frame = 16;

enum class Sky_theme
{
  Space = 0,
  Night,
  Dusk,
  Day,
};

constexpr int c_sky_theme_count = 4;

// Exponential atmosphere scale height (~8.5 km). Most mass sits below ~30 km.
constexpr double c_atm_scale_height_m = 8500.0;
// Lower stratosphere: zenith sky is still blue (daytime scattering).
constexpr double c_atm_scatter_alt_m = 20000.0;
// FAI / ISO Karman line: conventional edge of space; remaining air column is negligible.
constexpr double c_karman_line_m = 100000.0;
// Stars fade in over this last slice of the Karman shell.
constexpr double c_sky_star_fade_start_m = 80000.0;

// Cloud shell defaults (WGS84 mean radius + these heights). First-pass patchy stratus.
constexpr float c_cloud_default_base_m      = 1000.0f;
constexpr float c_cloud_default_top_m       = 8000.0f;
constexpr int   c_cloud_max_view_steps      = 24;
constexpr int   c_cloud_max_light_steps     = 6;
constexpr int   c_cloud_default_view_steps  = 16;
constexpr int   c_cloud_default_light_steps = 4;

class Globe_renderer
{
 public:
  bool init(WGPUDevice device, WGPUTextureFormat surface_format, std::string& error);
  void shutdown();
  void resize(int width, int height);

  void      set_clear_color(const glm::vec4& color) { m_clear_color = color; }
  glm::vec4 get_clear_color() const { return m_clear_color; }

  void                            set_debug_draw_obbs(bool enabled) { m_debug_draw_obbs = enabled; }
  void                            set_debug_obb_depth_test(bool enabled) { m_debug_obb_depth_test = enabled; }
  void                            set_debug_draw_axes(bool enabled) { m_debug_draw_axes = enabled; }
  void                            set_lock_tile_set(bool locked);
  void                            set_lod_multiplier(float m) { m_lod_multiplier = m; }
  void                            set_apply_elevation(bool enabled) { m_apply_elevation = enabled; }
  void                            set_disk_cache_enabled(bool enabled) { m_imagery.set_disk_cache_enabled(enabled); }
  void                            set_disk_cache_max_bytes(std::uint64_t n) { m_imagery.set_disk_cache_max_bytes(n); }
  void                            begin_request_log() { m_imagery.begin_request_log(); }
  void                            end_request_log() { m_imagery.end_request_log(); }
  bool                            request_log_enabled() const { return m_imagery.request_log_enabled(); }
  const std::vector<std::string>& request_log() const { return m_imagery.request_log(); }
  void                     start_disk_ensure(std::vector<std::string> urls) { m_imagery.start_disk_ensure(std::move(urls)); }
  void                     stop_disk_ensure() { m_imagery.stop_disk_ensure(); }
  tiles::Disk_ensure_stats disk_ensure_stats() const { return m_imagery.disk_ensure_stats(); }
  void                     set_tally_totals_enabled(bool enabled) { m_imagery.set_tally_totals_enabled(enabled); }
  void                     clear_tally() { m_imagery.clear_tally(); }
  void                     set_elevation_lod_multiplier(float m) { m_elevation_lod_multiplier = m; }
  void                     set_sun_offset_deg(float deg) { m_sun_offset_deg = deg; }
  void                     set_sky_enabled(bool enabled) { m_sky_enabled = enabled; }
  void                     set_atm_enabled(bool enabled) { m_atm_enabled = enabled; }
  void                     set_clouds_enabled(bool enabled) { m_clouds_enabled = enabled; }
  void                     set_cloud_base_m(float m);
  void                     set_cloud_top_m(float m);
  void                     set_cloud_coverage(float t);
  void                     set_cloud_density(float m);
  void                     set_cloud_view_steps(int n);
  void                     set_cloud_light_steps(int n);
  void                     set_cloud_wind(float w);
  void                     set_cloud_scale(float s);
  void                     set_sky_theme_a(int theme);
  void                     set_sky_theme_b(int theme);
  void                     set_sky_blend(float t);
  static const char*       sky_theme_name(int theme);
  // 0 = inside the Karman shell, 1 = stars (100 km and above). Fades 80-100 km.
  static float sky_space_factor(double alt_m);
  // Same altitude mix as sky_space_factor; cubemap weight when the NASA faces loaded.
  static float sky_starmap_factor(double alt_m);
  static bool  camera_inside_atmosphere(double alt_m);
  // Depth buffer format: sampleable so the cloud pass can occlude against terrain.
  static WGPUTextureFormat depth_attachment_format();
  void                     set_debug_wireframe(bool enabled) { m_debug_wireframe = enabled; }
  void                     set_osm_buildings_enabled(bool enabled) { m_osm_buildings.set_enabled(enabled); }
  bool                     osm_buildings_enabled() const { return m_osm_buildings.enabled(); }
  bool                     osm_buildings_loaded() const { return m_osm_buildings.loaded(); }
  const std::vector<Osm_landmark>& osm_landmarks() const { return m_osm_buildings.landmarks(); }
  void                     set_max_concurrent_downloads(unsigned n) { m_http.set_max_concurrent_downloads(n); }
  void                     set_max_gpu_uploads_per_frame(int n);
  int                      max_gpu_uploads_per_frame() const { return m_max_gpu_uploads_per_frame; }
  // Sets the selectable basemap list (see data/basemaps.json); index 0 becomes current.
  void set_basemap_catalog(std::vector<tiles::Basemap_def> catalog) { m_imagery.set_basemap_catalog(std::move(catalog)); }
  void set_basemap(int index);
  int  basemap_index() const { return m_imagery.basemap_index(); }
  const std::vector<tiles::Basemap_def>& basemap_catalog() const { return m_imagery.basemap_catalog(); }
  const tiles::Basemap_def*              current_basemap() const { return m_imagery.current_basemap(); }

  // Drop GPU tiles and the imagery HTTP cache; next update() refetches/rebuilds from disk or network.
  void clear_tiles();
  // Same as clear_tiles, then wipe the persistent disk store (SQLite / Cache Storage).
  void clear_cache();

  bool          debug_draw_obbs() const { return m_debug_draw_obbs; }
  bool          debug_obb_depth_test() const { return m_debug_obb_depth_test; }
  bool          debug_draw_axes() const { return m_debug_draw_axes; }
  bool          debug_wireframe() const { return m_debug_wireframe; }
  bool          lock_tile_set() const { return m_lock_tile_set; }
  float         lod_multiplier() const { return m_lod_multiplier; }
  bool          apply_elevation() const { return m_apply_elevation; }
  bool          disk_cache_enabled() const { return m_imagery.disk_cache_enabled(); }
  std::uint64_t disk_cache_max_bytes() const { return m_imagery.disk_cache_max_bytes(); }
  bool          tally_totals_enabled() const { return m_imagery.tally_totals_enabled(); }
  float         elevation_lod_multiplier() const { return m_elevation_lod_multiplier; }
  float         sun_offset_deg() const { return m_sun_offset_deg; }
  bool          sky_enabled() const { return m_sky_enabled; }
  bool          atm_enabled() const { return m_atm_enabled; }
  bool          clouds_enabled() const { return m_clouds_enabled; }
  float         cloud_base_m() const { return m_cloud_base_m; }
  float         cloud_top_m() const { return m_cloud_top_m; }
  float         cloud_coverage() const { return m_cloud_coverage; }
  float         cloud_density() const { return m_cloud_density; }
  int           cloud_view_steps() const { return m_cloud_view_steps; }
  int           cloud_light_steps() const { return m_cloud_light_steps; }
  float         cloud_wind() const { return m_cloud_wind; }
  float         cloud_scale() const { return m_cloud_scale; }
  int           sky_theme_a() const { return m_sky_theme_a; }
  int           sky_theme_b() const { return m_sky_theme_b; }
  float         sky_blend() const { return m_sky_blend; }
  unsigned      max_concurrent_downloads() const { return m_http.max_concurrent_downloads(); }

  void update(const camera::Globe_camera& cam);
  void draw(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect);
  // Second pass: sample depth, raymarch the cloud shell, premultiplied blend. No depth attach.
  void draw_clouds(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect, double time);
  bool pick_terrain(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out) const;

  bool               ensure_depth(int width, int height);
  WGPUTextureView    depth_view() const { return m_depth_view; }
  const Globe_stats& stats() const { return m_stats; }

 private:
  struct Gpu_tile
  {
    geo::Tile_id        id{};
    WGPUBuffer          uniform_buffer    = nullptr;
    WGPUBuffer          vertex_buffer     = nullptr;
    WGPUBuffer          index_buffer      = nullptr;
    WGPUBuffer          line_index_buffer = nullptr;
    WGPUTexture         texture           = nullptr;
    WGPUTextureView     texture_view      = nullptr;
    WGPUBindGroup       bind_group        = nullptr;
    std::uint32_t       index_count       = 0;
    std::uint32_t       line_index_count  = 0;
    double              origin_x          = 0.0;
    double              origin_y          = 0.0;
    double              origin_z          = 0.0;
    bool                has_imagery       = false;
    bool                has_exact_imagery = false;
    geo::Tile_id        imagery_source{};
    bool                has_elevation       = false;
    bool                has_exact_elevation = false;
    geo::Tile_id        elevation_source{};
    geo::Tile_id        elevation_request{};
    int                 mesh_res         = 0;
    std::uint64_t       last_used        = 0;
    int                 pending_mesh_res = 0;
    geo::Tile_id        pending_elev_src{};
    std::uint64_t       pending_mesh_job   = 0;
    std::uint64_t       pending_stitch_job = 0;
    tiles::Mesh_terrain cpu_mesh;
    std::uint64_t       mesh_gen    = 0;
    std::uint64_t       normals_sig = 0;
  };

  struct Cpu_mesh
  {
    std::uint64_t       job_id = 0;
    geo::Tile_id        id{};
    int                 mesh_res = 0;
    geo::Tile_id        elevation_source{};
    geo::Tile_id        elevation_request{};
    bool                has_elevation       = false;
    bool                has_exact_elevation = false;
    tiles::Mesh_terrain mesh;
  };

  struct Cpu_stitch
  {
    std::uint64_t                    job_id = 0;
    geo::Tile_id                     id{};
    std::uint64_t                    mesh_gen = 0;
    std::uint64_t                    sig      = 0;
    tiles::Mesh_terrain              mesh;
    std::vector<tiles::Mesh_terrain> neighbors;
  };

  void release_gpu_tile_(Gpu_tile& t);
  void write_tile_mesh_(Gpu_tile& gpu, tiles::Mesh_terrain&& mesh, int mesh_res);
  void upload_tile_vertices_(Gpu_tile& gpu);
  void queue_stitch_jobs_();
  void submit_cpu_stitch_(Gpu_tile& gpu, std::uint64_t sig, std::vector<tiles::Mesh_terrain> neighbors);
  bool apply_cpu_stitch_(Cpu_stitch&& job);
  void apply_pending_meshes_(int& budget);
  void apply_pending_stitches_(int& budget);
  void submit_cpu_mesh_(Gpu_tile& gpu, const geo::Tile_id& id, const tiles::Tile_render_source& elev_src,
                        const tiles::Elevation_tile* elev_ptr, const geo::Tile_uv_rect& elev_uv, int mesh_res);
  bool apply_cpu_mesh_(Cpu_mesh&& job);
  void bind_elevation_cache_(Gpu_tile& gpu, bool has_elev, const geo::Tile_id& source, const geo::Tile_id& request, bool exact);
  bool rebuild_tile_(const geo::Tile_id& id);
  bool create_pipeline_(std::string& error);
  bool create_obb_debug_pipelines_(std::string& error);
  bool create_earth_sphere_pipeline_(std::string& error);
  bool create_sky_pipeline_(std::string& error);
  bool create_atm_pipeline_(std::string& error);
  bool create_cloud_pipeline_(std::string& error);
  bool rebuild_cloud_bind_group_();
  void release_cloud_bind_group_();
  WGPUTexture create_placeholder_texture_();
  void        evict_invisible_();
  void        build_draw_list_();
  bool        has_elevated_gpu_ancestor_(const geo::Tile_id& id) const;
  bool        gpu_tile_ready_to_draw_(const Gpu_tile& t, const geo::Tile_id& id) const;
  // sRGB texture format if the swapchain is sRGB (so the GPU decodes JPEG/PNG's gamma-encoded
  // bytes correctly on sample), else plain Unorm passthrough. Native (wgpu-native/Dawn) surfaces
  // are typically sRGB; browser WebGPU canvases are typically not, so this must be a runtime
  // check against the actual negotiated surface format rather than one hardcoded choice.
  WGPUTextureFormat tile_texture_format_() const;
  void              draw_obb_debug_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect);
  void              draw_axis_debug_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect);
  void              capture_lock_frustum_(const camera::Globe_camera& cam, float aspect);
  void              draw_lock_frustum_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect);
  // Ghost sphere (very transparent) while Lock tile set is on -- orientation context for frozen tiles.
  void draw_lock_earth_sphere_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect);
  void draw_pick_marker_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect);
  void draw_sky_(WGPURenderPassEncoder pass, const glm::dmat4& view, const glm::dmat4& proj, const glm::dvec3& eye);
  void draw_atmosphere_(WGPURenderPassEncoder pass, const glm::dmat4& view, const glm::dmat4& proj, const glm::dvec3& eye,
                        const glm::dvec3& sun);
  // Tighten near/far to the currently selected tile set (cheap: reuses OBBs already made for
  // culling, dot product per corner). Falls back to the altitude heuristic when nothing is visible.
  void       compute_near_far_(const camera::Globe_camera& cam);
  glm::dmat4 active_projection_(const camera::Globe_camera& cam, float aspect) const;
  void       prefetch_obb_elevation_atlas_(const camera::Globe_camera& cam);
  void       sync_obb_elev_pins_();
  void       unpin_obb_elev_pins_();

  WGPUDevice          m_device{nullptr};
  WGPUQueue           m_queue{nullptr};
  WGPUTextureFormat   m_surface_format{WGPUTextureFormat_Undefined};
  WGPURenderPipeline  m_pipeline{nullptr};
  WGPURenderPipeline  m_wireframe_pipeline{nullptr};
  WGPUBindGroupLayout m_bind_group_layout{nullptr};
  WGPUSampler         m_sampler{nullptr};
  WGPUTexture         m_placeholder_tex{nullptr};
  WGPUTextureView     m_placeholder_view{nullptr};

  WGPURenderPipeline  m_obb_pipeline_depth{nullptr};
  WGPURenderPipeline  m_obb_pipeline_nodepth{nullptr};
  WGPUBindGroupLayout m_obb_bind_group_layout{nullptr};
  WGPUBuffer          m_obb_uniform_buffer{nullptr};
  WGPUBindGroup       m_obb_bind_group{nullptr};
  WGPUBuffer          m_obb_vertex_buffer{nullptr};
  std::uint32_t       m_obb_vertex_capacity = 0;
  WGPUBuffer          m_frustum_vertex_buffer{nullptr}; // dedicated; never shared with OBB lines
  WGPUBuffer          m_axis_vertex_buffer{nullptr};    // debug Earth / radial axes

  // Unit-sphere mesh + alpha pipeline for Lock tile set ghost Earth (reuses OBB UBO/bind group).
  WGPURenderPipeline  m_earth_pipeline{nullptr};
  WGPURenderPipeline  m_pick_marker_pipeline{nullptr};
  WGPURenderPipeline  m_sky_pipeline{nullptr};
  WGPUBindGroupLayout m_sky_bind_group_layout{nullptr};
  WGPUBuffer          m_sky_uniform_buffer{nullptr};
  WGPUBindGroup       m_sky_bind_group{nullptr};
  WGPURenderPipeline  m_atm_pipeline{nullptr};
  WGPUBindGroupLayout m_atm_bind_group_layout{nullptr};
  WGPUBuffer          m_atm_uniform_buffer{nullptr};
  WGPUBindGroup       m_atm_bind_group{nullptr};
  WGPURenderPipeline  m_cloud_pipeline{nullptr};
  WGPUBindGroupLayout m_cloud_bind_group_layout{nullptr};
  WGPUBuffer          m_cloud_uniform_buffer{nullptr};
  WGPUBindGroup       m_cloud_bind_group{nullptr};
  WGPUSampler         m_cloud_noise_samp{nullptr};
  WGPUTexture         m_cloud_noise_tex{nullptr};
  WGPUTextureView     m_cloud_noise_view{nullptr};
  WGPUSampler         m_sky_sampler{nullptr};
  WGPUTexture         m_sky_starmap_tex{nullptr};
  WGPUTextureView     m_sky_starmap_view{nullptr};
  bool                m_sky_starmap_ok = false;
  WGPUBindGroupLayout m_pick_bind_group_layout{nullptr};
  WGPUBuffer          m_pick_uniform_buffer{nullptr};
  WGPUBindGroup       m_pick_bind_group{nullptr};
  WGPUBuffer          m_earth_vertex_buffer{nullptr};
  WGPUBuffer          m_earth_index_buffer{nullptr};
  std::uint32_t       m_earth_index_count = 0;

  WGPUTexture     m_depth_tex{nullptr};
  WGPUTextureView m_depth_view{nullptr};
  WGPUTextureView m_depth_sample_view{nullptr};
  int             m_depth_w    = 0;
  int             m_depth_h    = 0;
  int             m_viewport_w = 0;
  int             m_viewport_h = 0;

  tiles::Http_client m_http;
  tiles::Tile_cache  m_imagery{m_http, 4096};

  std::unordered_map<geo::Tile_id, Gpu_tile, geo::Tile_id_hash> m_gpu_tiles;
  std::vector<geo::Tile_id>                                     m_visible;
  std::vector<geo::Tile_id>                                     m_draw;

  glm::vec4   m_clear_color{0.0f, 0.0f, 0.0f, 1.0f};
  Globe_stats m_stats{};
  double      m_near                      = 1.0;
  double      m_far                       = 2.0;
  int         m_min_z                     = 0;
  int         m_max_z                     = 22;
  float       m_lod_multiplier            = 1.0f;
  bool        m_apply_elevation           = true;
  float       m_elevation_lod_multiplier  = 0.5f;
  float       m_sun_offset_deg            = 0.0f;
  bool        m_sky_enabled               = true;
  bool        m_atm_enabled               = true;
  bool        m_clouds_enabled            = false;
  float       m_cloud_base_m              = c_cloud_default_base_m;
  float       m_cloud_top_m               = c_cloud_default_top_m;
  float       m_cloud_coverage            = 0.42f;
  float       m_cloud_density             = 1.0f;
  int         m_cloud_view_steps          = c_cloud_default_view_steps;
  int         m_cloud_light_steps         = c_cloud_default_light_steps;
  float       m_cloud_wind                = 0.12f;
  float       m_cloud_scale               = 16.0f;
  int         m_sky_theme_a               = static_cast<int>(Sky_theme::Day);
  int         m_sky_theme_b               = static_cast<int>(Sky_theme::Dusk);
  float       m_sky_blend                 = 0.0f;
  int         m_max_gpu_uploads_per_frame = c_default_gpu_uploads_per_frame;

  bool                                                m_debug_draw_obbs         = false;
  bool                                                m_debug_obb_depth_test    = true;
  bool                                                m_debug_draw_axes         = false;
  bool                                                m_debug_wireframe         = false;
  bool                                                m_lock_tile_set           = false;
  bool                                                m_draw_lock_frustum       = false;
  bool                                                m_pending_frustum_capture = false;
  glm::dvec3                                          m_lock_frustum_corners[8]{}; // ECEF at lock time
  std::uint64_t                                       m_mesh_job_seq = 1;
  std::deque<Cpu_mesh>                                m_pending_meshes;
  std::deque<Cpu_stitch>                              m_pending_stitches;
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> m_obb_elev_pins;
  std::vector<geo::Tile_id>                           m_obb_atlas_ids;

  Osm_buildings m_osm_buildings;
};
} // namespace globe

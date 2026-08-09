#pragma once

#include "camera/globe_camera.h"
#include "tiles/tile_cache.h"

#include <webgpu/webgpu.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace globe
{
struct Globe_stats
{
  int  segments      = 0;
  int  rings         = 0;
  int  atlas_zoom    = 0;
  int  tiles_ready   = 0;
  int  tiles_total   = 0;
  int  tiles_loading = 0;
  bool atlas_ready   = false;
};

// ECEF unit sphere textured with a World Imagery Web Mercator atlas.
class Globe_renderer
{
 public:
  bool init(WGPUDevice device, WGPUTextureFormat surface_format, std::string& error);
  void shutdown();
  void resize(int width, int height);

  void      set_clear_color(const glm::vec4& color) { m_clear_color = color; }
  glm::vec4 get_clear_color() const { return m_clear_color; }

  void update(const camera::Globe_camera& cam);
  void draw(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect);

  bool               ensure_depth(int width, int height);
  WGPUTextureView    depth_view() const { return m_depth_view; }
  const Globe_stats& stats() const { return m_stats; }

 private:
  bool create_pipeline_(std::string& error);
  bool create_sphere_mesh_(std::string& error);
  bool create_placeholder_texture_(std::string& error);
  void rebuild_bind_group_();
  void try_build_atlas_();

  WGPUDevice          m_device{nullptr};
  WGPUQueue           m_queue{nullptr};
  WGPUTextureFormat   m_surface_format{WGPUTextureFormat_Undefined};
  WGPURenderPipeline  m_pipeline{nullptr};
  WGPUBindGroupLayout m_bind_group_layout{nullptr};
  WGPUBindGroup       m_bind_group{nullptr};
  WGPUBuffer          m_uniform_buffer{nullptr};
  WGPUBuffer          m_vertex_buffer{nullptr};
  WGPUBuffer          m_index_buffer{nullptr};
  std::uint32_t       m_index_count{0};

  WGPUSampler     m_sampler{nullptr};
  WGPUTexture     m_texture{nullptr};
  WGPUTextureView m_texture_view{nullptr};
  bool            m_owns_texture{false};

  WGPUTexture     m_depth_tex{nullptr};
  WGPUTextureView m_depth_view{nullptr};
  int             m_depth_w = 0;
  int             m_depth_h = 0;

  tiles::Http_client m_http;
  tiles::Tile_cache  m_imagery{m_http, 512};

  glm::vec4   m_clear_color{0.02f, 0.03f, 0.06f, 1.0f};
  Globe_stats m_stats{};
  int         m_segments   = 128;
  int         m_rings      = 64;
  int         m_atlas_zoom = 4; // 16x16 tiles -> 4096x4096
  bool        m_atlas_built = false;
};
} // namespace globe

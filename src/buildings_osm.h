#pragma once

#include "ecef.h"

#include <webgpu/webgpu.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace camera
{
class Globe_camera;
}

namespace globe
{
// One curated OSM landmark (Simple 3D Buildings pack under data/osm_buildings/).
struct Osm_landmark
{
  std::string   id;
  std::string   name;
  std::string   osm; // e.g. "way/446646206"
  double        lat_deg      = 0.0;
  double        lon_deg      = 0.0;
  float         ground_m     = 0.0f;
  float         view_alt_m   = 1000.0f;
  std::uint32_t vertex_count = 0;
  std::uint32_t index_count  = 0;
};

// Experimental OSM 3D buildings: load bundled meshes, upload once, draw with sun lighting.
class Osm_buildings
{
 public:
  // Load catalog meshes from meshes.bin (see scripts/fetch_osm_buildings.py). Empty path -> not loaded.
  bool load(const std::string& meshes_path, std::string& error);
  bool loaded() const { return !m_landmarks.empty(); }

  bool gpu_init(WGPUDevice device, WGPUQueue queue, WGPUTextureFormat surface_format, std::string& error);
  void gpu_shutdown();

  void set_enabled(bool enabled) { m_enabled = enabled; }
  bool enabled() const { return m_enabled; }

  const std::vector<Osm_landmark>& landmarks() const { return m_landmarks; }

  // Draw depth-tested lit meshes (ENU baked to ECEF-local at load). No-op if disabled / not ready.
  void draw(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect, double near_m, double far_m,
            float sun_offset_deg);

  // ECEF eye pose looking at a landmark from view_alt_m (Orbit-style nadir).
  static void fly_to_pose(const Osm_landmark& lm, glm::dvec3& eye, glm::dvec3& target, glm::dvec3& up);

 private:
  struct Landmark_mesh
  {
    Osm_landmark               meta;
    std::vector<float>         vertices; // px py pz nx ny nz r g b (ECEF-local meters)
    std::vector<std::uint32_t> indices;
    glm::dvec3                 origin_ecef{0.0};
    WGPUBuffer                 vertex_buffer  = nullptr;
    WGPUBuffer                 index_buffer   = nullptr;
    WGPUBuffer                 uniform_buffer = nullptr;
    WGPUBindGroup              bind_group     = nullptr;
  };

  struct Uniforms
  {
    float mvp[16];
    float sun_dir[4];
    float rte_origin[4];
  };

  bool create_pipeline_(std::string& error);
  void release_gpu_landmark_(Landmark_mesh& lm);

  bool              m_enabled = false;
  WGPUDevice        m_device{nullptr};
  WGPUQueue         m_queue{nullptr};
  WGPUTextureFormat m_surface_format{WGPUTextureFormat_Undefined};

  WGPURenderPipeline  m_pipeline{nullptr};
  WGPUBindGroupLayout m_bind_group_layout{nullptr};

  std::vector<Osm_landmark>  m_landmarks;
  std::vector<Landmark_mesh> m_meshes;
};
} // namespace globe

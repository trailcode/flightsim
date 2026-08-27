#pragma once

#include <webgpu/webgpu.h>

#include <cstdint>
#include <string>
#include <vector>

namespace hist
{
constexpr int c_hist_bins         = 256;
constexpr int c_hist_channels     = 3;
constexpr int c_hist_max_slot     = c_hist_bins * c_hist_channels;
constexpr int c_hist_u32_count    = 780;
constexpr int c_hist_plot_width   = 256;
constexpr int c_hist_plot_height  = 128;
constexpr int c_hist_workgroup    = 16;

struct Curve_point
{
  float x = 0.0f;
  float y = 0.0f;
};

struct Curve_channel
{
  std::vector<Curve_point> pts;
};

// Piecewise-linear per-channel display stretch. Identity is (0,0)-(1,1) on each channel.
struct Rgb_curves
{
  Curve_channel ch[c_hist_channels];

  Rgb_curves();
  void reset_linear();
  void reset_channel(int channel);
  bool is_identity() const;
  int  add_point(int channel, float x, float y);
  void move_point(int channel, int index, float x, float y);
  bool delete_point(int channel, int index);
  void bake(std::uint8_t lut[c_hist_bins][4]) const;
};

// GPU RGB histogram of an offscreen scene color target (no ImGui pixels, no readback).
class Viewport_hist
{
 public:
  bool init(WGPUDevice device, WGPUTextureFormat surface_format, WGPUTextureFormat depth_format, std::string& error);
  void shutdown();

  // Recreate the sampleable scene color if size changed. False if size is invalid or GPU objects are missing.
  bool ensure_scene(int width, int height);

  WGPUTextureView scene_view() const { return m_scene_view; }
  WGPUTextureView plot_view() const { return m_plot_view; }

  // Clear bins, histogram the scene, reduce max, draw the RGB overlay plot. No open render pass.
  void encode(WGPUCommandEncoder encoder, bool log_scale);

  // Fullscreen copy of the scene into the current surface pass (applies the RGB LUT).
  void blit(WGPURenderPassEncoder pass) const;

  void upload_lut(const std::uint8_t lut[c_hist_bins][4]);

 private:
  struct Params
  {
    std::uint32_t srgb      = 0;
    std::uint32_t log_scale = 0;
    std::uint32_t pad0      = 0;
    std::uint32_t pad1      = 0;
  };

  bool create_pipelines_(std::string& error);
  bool create_plot_target_();
  bool create_lut_target_();
  void release_scene_();
  void rebuild_scene_bind_groups_();

  WGPUDevice        m_device         = nullptr;
  WGPUQueue         m_queue          = nullptr;
  WGPUTextureFormat m_surface_format = WGPUTextureFormat_Undefined;
  WGPUTextureFormat m_depth_format   = WGPUTextureFormat_Undefined;
  bool              m_srgb           = false;

  WGPUTexture     m_scene_tex  = nullptr;
  WGPUTextureView m_scene_view = nullptr;
  int             m_scene_w    = 0;
  int             m_scene_h    = 0;

  WGPUTexture     m_plot_tex  = nullptr;
  WGPUTextureView m_plot_view = nullptr;

  WGPUTexture     m_lut_tex  = nullptr;
  WGPUTextureView m_lut_view = nullptr;

  WGPUBuffer m_bins   = nullptr;
  WGPUBuffer m_params = nullptr;

  WGPUSampler m_blit_sampler = nullptr;

  WGPUBindGroupLayout m_hist_bgl  = nullptr;
  WGPUBindGroupLayout m_plot_bgl  = nullptr;
  WGPUBindGroupLayout m_blit_bgl  = nullptr;
  WGPUPipelineLayout  m_hist_pll  = nullptr;
  WGPUPipelineLayout  m_plot_pll  = nullptr;
  WGPUPipelineLayout  m_blit_pll  = nullptr;
  WGPUComputePipeline m_hist_pipe = nullptr;
  WGPUComputePipeline m_reduce_pipe = nullptr;
  WGPURenderPipeline  m_plot_pipe = nullptr;
  WGPURenderPipeline  m_blit_pipe = nullptr;
  WGPUBindGroup       m_hist_bg   = nullptr;
  WGPUBindGroup       m_plot_bg   = nullptr;
  WGPUBindGroup       m_blit_bg   = nullptr;
};
} // namespace hist

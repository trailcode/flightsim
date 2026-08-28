#pragma once

#include <webgpu/webgpu.h>

#include <cstdint>
#include <string>
#include <vector>

namespace hist
{
constexpr int   c_hist_bins         = 256;
constexpr int   c_hist_channels     = 3;
constexpr int   c_hist_max_slot     = c_hist_bins * c_hist_channels;
constexpr int   c_hist_u32_count    = 780;
constexpr int   c_hist_plot_width   = 256;
constexpr int   c_hist_plot_height  = 128;
constexpr int   c_hist_workgroup    = 16;
constexpr int   c_hist_fit_points   = 8;
constexpr float c_hist_smooth_max   = 24.0f;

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
  void replace_channel(int channel, const std::vector<Curve_point>& pts);
  void bake(std::uint8_t lut[c_hist_bins][4]) const;
};

void smooth_channel(const std::uint32_t src[c_hist_bins], float dst[c_hist_bins], float radius);
void remap_bins_through_lut(const std::uint32_t src[c_hist_max_slot], const std::uint8_t lut[c_hist_bins][4],
                            std::uint32_t dst[c_hist_max_slot]);
void fit_curves_from_bins(Rgb_curves& curves, const std::uint32_t bins[c_hist_max_slot], float radius);

struct Plot_opts
{
  bool  log_scale = false;
  bool  pretty    = false;
  bool  overlay   = false;
  float smooth    = 0.0f;
  float alpha     = 1.0f;
};

// GPU RGB histogram of an offscreen scene color target (no ImGui pixels).
class Viewport_hist
{
 public:
  bool init(WGPUDevice device, WGPUTextureFormat surface_format, WGPUTextureFormat depth_format, std::string& error);
  void shutdown();

  // Recreate the sampleable scene color if size changed. False if size is invalid or GPU objects are missing.
  bool ensure_scene(int width, int height);

  WGPUTextureView scene_view() const { return m_scene_view; }
  WGPUTextureView plot_view() const { return m_plot_view; }

  // Clear bins, histogram the unstretched scene, remap through the LUT for the plot, smooth, draw. No open render pass.
  void encode(WGPUCommandEncoder encoder, const Plot_opts& opts);

  // Fullscreen copy of the scene into the current surface pass (applies the RGB LUT).
  void blit(WGPURenderPassEncoder pass) const;

  // Blend the plot onto the surface (bottom band). No-op when Viewport is off.
  void overlay(WGPURenderPassEncoder pass) const;

  void upload_lut(const std::uint8_t lut[c_hist_bins][4]);

  // Copy the unstretched 768 bin counts for Fit (not the LUT-remapped plot).
  void request_bins_copy();
  void poll_readback(WGPUInstance instance);
  bool take_bins(std::uint32_t out[c_hist_max_slot]);

 private:
  struct Params
  {
    std::uint32_t srgb      = 0;
    std::uint32_t log_scale = 0;
    std::uint32_t pretty    = 0;
    std::uint32_t pad0      = 0;
    float         radius    = 0.0f;
    float         alpha     = 1.0f;
    float         pad1      = 0.0f;
    float         pad2      = 0.0f;
  };

  enum class Read_state
  {
    Idle,
    NeedCopy,
    Copied,
    Mapping,
    Ready
  };

  bool create_pipelines_(std::string& error);
  bool create_plot_target_();
  bool create_lut_target_();
  void release_scene_();
  void rebuild_scene_bind_groups_();
  void rebuild_overlay_bind_group_();
  void rebuild_remap_bind_group_();
  static void on_map_(WGPUMapAsyncStatus status, WGPUStringView message, void* userdata1, void* userdata2);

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

  WGPUSampler m_blit_sampler    = nullptr;
  WGPUSampler m_overlay_sampler = nullptr;

  WGPUBuffer m_smooth_bins = nullptr;
  WGPUBuffer m_bins_read   = nullptr;

  WGPUBindGroupLayout m_hist_bgl    = nullptr;
  WGPUBindGroupLayout m_plot_bgl    = nullptr;
  WGPUBindGroupLayout m_blit_bgl    = nullptr;
  WGPUBindGroupLayout m_smooth_bgl  = nullptr;
  WGPUBindGroupLayout m_remap_bgl   = nullptr;
  WGPUBindGroupLayout m_overlay_bgl = nullptr;
  WGPUPipelineLayout  m_hist_pll    = nullptr;
  WGPUPipelineLayout  m_plot_pll    = nullptr;
  WGPUPipelineLayout  m_blit_pll    = nullptr;
  WGPUPipelineLayout  m_smooth_pll  = nullptr;
  WGPUPipelineLayout  m_remap_pll   = nullptr;
  WGPUPipelineLayout  m_overlay_pll = nullptr;
  WGPUComputePipeline m_hist_pipe   = nullptr;
  WGPUComputePipeline m_reduce_pipe = nullptr;
  WGPUComputePipeline m_smooth_pipe = nullptr;
  WGPUComputePipeline m_smooth_reduce_pipe = nullptr;
  WGPUComputePipeline m_remap_pipe         = nullptr;
  WGPURenderPipeline  m_plot_pipe    = nullptr;
  WGPURenderPipeline  m_blit_pipe    = nullptr;
  WGPURenderPipeline  m_overlay_pipe = nullptr;
  WGPUBindGroup       m_hist_bg      = nullptr;
  WGPUBindGroup       m_plot_bg      = nullptr;
  WGPUBindGroup       m_blit_bg      = nullptr;
  WGPUBindGroup       m_smooth_bg    = nullptr;
  WGPUBindGroup       m_remap_bg     = nullptr;
  WGPUBindGroup       m_overlay_bg   = nullptr;

  bool              m_pretty     = false;
  bool              m_overlay    = false;
  Read_state        m_read_state = Read_state::Idle;
  bool              m_map_done   = false;
  bool              m_map_ok     = false;
  std::uint32_t     m_cpu_bins[c_hist_max_slot]{};
};
} // namespace hist

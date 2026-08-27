#include "hist_viewport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace hist
{
namespace
{
float clamp01_(float v)
{
  if (v < 0.0f)
    return 0.0f;
  else if (v > 1.0f)
    return 1.0f;
  else
    return v;
}

float sample_channel_(const Curve_channel& ch, float t)
{
  if (ch.pts.empty())
    return clamp01_(t);

  if (t <= ch.pts.front().x)
    return ch.pts.front().y;

  if (t >= ch.pts.back().x)
    return ch.pts.back().y;

  for (std::size_t i = 0; i + 1 < ch.pts.size(); ++i)
  {
    if (t <= ch.pts[i + 1].x)
    {
      const float x0 = ch.pts[i].x;
      const float x1 = ch.pts[i + 1].x;
      const float y0 = ch.pts[i].y;
      const float y1 = ch.pts[i + 1].y;
      const float dx = x1 - x0;
      if (dx <= 0.0f)
        return y1;

      const float u = (t - x0) / dx;
      return y0 + (y1 - y0) * u;
    }
  }

  return ch.pts.back().y;
}

std::uint8_t to_u8_(float y)
{
  const float scaled = clamp01_(y) * 255.0f + 0.5f;
  if (scaled >= 255.0f)
    return 255;

  return static_cast<std::uint8_t>(scaled);
}
} // namespace

Rgb_curves::Rgb_curves() { reset_linear(); }

void Rgb_curves::reset_channel(int channel)
{
  if (channel < 0 || channel >= c_hist_channels)
    return;

  ch[channel].pts.clear();
  ch[channel].pts.push_back({0.0f, 0.0f});
  ch[channel].pts.push_back({1.0f, 1.0f});
}

void Rgb_curves::reset_linear()
{
  for (int i = 0; i < c_hist_channels; ++i)
    reset_channel(i);
}

bool Rgb_curves::is_identity() const
{
  for (int i = 0; i < c_hist_channels; ++i)
  {
    if (ch[i].pts.size() != 2)
      return false;

    if (ch[i].pts[0].x != 0.0f || ch[i].pts[0].y != 0.0f || ch[i].pts[1].x != 1.0f || ch[i].pts[1].y != 1.0f)
      return false;
  }

  return true;
}

int Rgb_curves::add_point(int channel, float x, float y)
{
  if (channel < 0 || channel >= c_hist_channels)
    return -1;

  Curve_channel& c = ch[channel];
  if (c.pts.size() < 2)
    reset_channel(channel);

  x = clamp01_(x);
  y = clamp01_(y);
  const float lo = c.pts.front().x;
  const float hi = c.pts.back().x;
  if (x <= lo || x >= hi)
    return -1;

  constexpr float c_min_dx = 1.0f / 255.0f;
  for (const Curve_point& p : c.pts)
  {
    const float d = p.x - x;
    if (d < c_min_dx && d > -c_min_dx)
      return -1;
  }

  std::size_t ins = 1;
  while (ins + 1 < c.pts.size() && c.pts[ins].x < x)
    ++ins;

  c.pts.insert(c.pts.begin() + static_cast<std::ptrdiff_t>(ins), Curve_point{x, y});
  return static_cast<int>(ins);
}

void Rgb_curves::move_point(int channel, int index, float x, float y)
{
  if (channel < 0 || channel >= c_hist_channels)
    return;

  Curve_channel& c = ch[channel];
  if (index < 0 || index >= static_cast<int>(c.pts.size()))
    return;

  y = clamp01_(y);
  if (index == 0)
  {
    c.pts[0].x = 0.0f;
    c.pts[0].y = y;
    return;
  }

  if (index == static_cast<int>(c.pts.size()) - 1)
  {
    c.pts.back().x = 1.0f;
    c.pts.back().y = y;
    return;
  }

  constexpr float c_min_dx = 1.0f / 255.0f;
  const float     xmin     = c.pts[static_cast<std::size_t>(index) - 1].x + c_min_dx;
  const float     xmax     = c.pts[static_cast<std::size_t>(index) + 1].x - c_min_dx;
  if (xmin >= xmax)
    x = 0.5f * (c.pts[static_cast<std::size_t>(index) - 1].x + c.pts[static_cast<std::size_t>(index) + 1].x);
  else
    x = std::min(xmax, std::max(xmin, x));

  c.pts[static_cast<std::size_t>(index)].x = x;
  c.pts[static_cast<std::size_t>(index)].y = y;
}

bool Rgb_curves::delete_point(int channel, int index)
{
  if (channel < 0 || channel >= c_hist_channels)
    return false;

  Curve_channel& c = ch[channel];
  if (c.pts.size() <= 2)
    return false;

  if (index <= 0 || index >= static_cast<int>(c.pts.size()) - 1)
    return false;

  c.pts.erase(c.pts.begin() + index);
  return true;
}

void Rgb_curves::bake(std::uint8_t lut[c_hist_bins][4]) const
{
  for (int i = 0; i < c_hist_bins; ++i)
  {
    const float t = static_cast<float>(i) / 255.0f;
    lut[i][0]     = to_u8_(sample_channel_(ch[0], t));
    lut[i][1]     = to_u8_(sample_channel_(ch[1], t));
    lut[i][2]     = to_u8_(sample_channel_(ch[2], t));
    lut[i][3]     = 255;
  }
}

namespace
{
WGPUShaderModule create_shader_module_(WGPUDevice device, const char* code)
{
  WGPUShaderSourceWGSL wgsl       = {};
  wgsl.chain.sType                = WGPUSType_ShaderSourceWGSL;
  wgsl.code                       = {code, WGPU_STRLEN};
  WGPUShaderModuleDescriptor desc = {};
  desc.nextInChain                = &wgsl.chain;
  return wgpuDeviceCreateShaderModule(device, &desc);
}

bool format_is_srgb_(WGPUTextureFormat format)
{
  return format == WGPUTextureFormat_RGBA8UnormSrgb || format == WGPUTextureFormat_BGRA8UnormSrgb;
}

void release_bind_group_(WGPUBindGroup& bg)
{
  if (!bg)
    return;

  wgpuBindGroupRelease(bg);
  bg = nullptr;
}

void release_view_(WGPUTextureView& view)
{
  if (!view)
    return;

  wgpuTextureViewRelease(view);
  view = nullptr;
}

void release_tex_(WGPUTexture& tex)
{
  if (!tex)
    return;

  wgpuTextureRelease(tex);
  tex = nullptr;
}

const char* c_hist_compute_wgsl = R"(
struct Params {
  srgb : u32,
  log_scale : u32,
  pad0 : u32,
  pad1 : u32,
};

@group(0) @binding(0) var src : texture_2d<f32>;
@group(0) @binding(1) var<storage, read_write> bins : array<atomic<u32>>;
@group(0) @binding(2) var<uniform> params : Params;

fn linear_to_srgb(c : f32) -> f32 {
  if (c <= 0.0031308) {
    return 12.92 * c;
  }
  return 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055;
}

fn to_bin(c : f32, srgb : bool) -> u32 {
  var x = c;
  if (srgb) {
    x = linear_to_srgb(c);
  }
  return u32(clamp(x, 0.0, 1.0) * 255.0 + 0.5);
}

@compute @workgroup_size(16, 16)
fn hist_main(@builtin(global_invocation_id) gid : vec3u) {
  let dims = textureDimensions(src);
  if (gid.x >= dims.x || gid.y >= dims.y) {
    return;
  }
  let rgba = textureLoad(src, vec2i(gid.xy), 0);
  let srgb = params.srgb != 0u;
  atomicAdd(&bins[to_bin(rgba.r, srgb)], 1u);
  atomicAdd(&bins[256u + to_bin(rgba.g, srgb)], 1u);
  atomicAdd(&bins[512u + to_bin(rgba.b, srgb)], 1u);
}

@compute @workgroup_size(1)
fn reduce_max() {
  var m = 0u;
  for (var i = 0u; i < 768u; i++) {
    m = max(m, atomicLoad(&bins[i]));
  }
  atomicStore(&bins[768], m);
}
)";

const char* c_plot_wgsl = R"(
struct Params {
  srgb : u32,
  log_scale : u32,
  pad0 : u32,
  pad1 : u32,
};

struct VertexOutput {
  @builtin(position) position : vec4f,
};

@group(0) @binding(0) var<storage, read> bins : array<u32>;
@group(0) @binding(1) var<uniform> params : Params;

fn bar_h(count : u32, maxv : u32, log_scale : bool) -> f32 {
  if (maxv == 0u) {
    return 0.0;
  }
  if (log_scale) {
    return log(1.0 + f32(count)) / log(1.0 + f32(maxv));
  }
  return f32(count) / f32(maxv);
}

@vertex
fn vs_main(@builtin(vertex_index) i : u32) -> VertexOutput {
  var pos = vec2f(-1.0, -1.0);
  if (i == 1u) {
    pos = vec2f(3.0, -1.0);
  } else if (i == 2u) {
    pos = vec2f(-1.0, 3.0);
  }
  var out : VertexOutput;
  out.position = vec4f(pos, 0.0, 1.0);
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let col = u32(clamp(in.position.x, 0.0, 255.0));
  let t = 1.0 - in.position.y / 128.0;
  let maxv = bins[768];
  let log_scale = params.log_scale != 0u;
  let hr = bar_h(bins[col], maxv, log_scale);
  let hg = bar_h(bins[256u + col], maxv, log_scale);
  let hb = bar_h(bins[512u + col], maxv, log_scale);
  var rgb = vec3f(0.0);
  if (t <= hr) {
    rgb.r = 1.0;
  }
  if (t <= hg) {
    rgb.g = 1.0;
  }
  if (t <= hb) {
    rgb.b = 1.0;
  }
  return vec4f(rgb, 1.0);
}
)";

const char* c_blit_wgsl = R"(
struct Params {
  srgb : u32,
  log_scale : u32,
  pad0 : u32,
  pad1 : u32,
};

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) uv : vec2f,
};

@group(0) @binding(0) var samp : sampler;
@group(0) @binding(1) var src : texture_2d<f32>;
@group(0) @binding(2) var lut : texture_2d<f32>;
@group(0) @binding(3) var<uniform> params : Params;

fn linear_to_srgb(c : f32) -> f32 {
  if (c <= 0.0031308) {
    return 12.92 * c;
  }
  return 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055;
}

fn srgb_to_linear(c : f32) -> f32 {
  if (c <= 0.04045) {
    return c / 12.92;
  }
  return pow((c + 0.055) / 1.055, 2.4);
}

fn to_bin(c : f32, srgb : bool) -> i32 {
  var x = c;
  if (srgb) {
    x = linear_to_srgb(c);
  }
  return i32(clamp(x, 0.0, 1.0) * 255.0 + 0.5);
}

@vertex
fn vs_main(@builtin(vertex_index) i : u32) -> VertexOutput {
  var pos = vec2f(-1.0, -1.0);
  if (i == 1u) {
    pos = vec2f(3.0, -1.0);
  } else if (i == 2u) {
    pos = vec2f(-1.0, 3.0);
  }
  var out : VertexOutput;
  out.position = vec4f(pos, 0.0, 1.0);
  out.uv = vec2f(pos.x * 0.5 + 0.5, -pos.y * 0.5 + 0.5);
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let rgba = textureSample(src, samp, in.uv);
  let srgb = params.srgb != 0u;
  let ir = to_bin(rgba.r, srgb);
  let ig = to_bin(rgba.g, srgb);
  let ib = to_bin(rgba.b, srgb);
  let lr = textureLoad(lut, vec2i(ir, 0), 0).r;
  let lg = textureLoad(lut, vec2i(ig, 0), 0).g;
  let lb = textureLoad(lut, vec2i(ib, 0), 0).b;
  var outc = vec3f(lr, lg, lb);
  if (srgb) {
    outc = vec3f(srgb_to_linear(lr), srgb_to_linear(lg), srgb_to_linear(lb));
  }
  return vec4f(outc, 1.0);
}
)";
} // namespace

bool Viewport_hist::init(WGPUDevice device, WGPUTextureFormat surface_format, WGPUTextureFormat depth_format,
                         std::string& error)
{
  if (!device)
  {
    error = "WGPUDevice is null";
    return false;
  }

  m_device         = device;
  m_queue          = wgpuDeviceGetQueue(m_device);
  m_surface_format = surface_format;
  m_depth_format   = depth_format;
  m_srgb           = format_is_srgb_(surface_format);

  if (!create_pipelines_(error) || !create_plot_target_() || !create_lut_target_())
  {
    shutdown();
    return false;
  }

  Params p{};
  p.srgb = m_srgb ? 1u : 0u;
  wgpuQueueWriteBuffer(m_queue, m_params, 0, &p, sizeof(p));

  std::uint8_t identity[c_hist_bins][4];
  Rgb_curves{}.bake(identity);
  upload_lut(identity);

  return true;
}

void Viewport_hist::shutdown()
{
  release_scene_();
  release_bind_group_(m_plot_bg);
  release_view_(m_plot_view);
  release_tex_(m_plot_tex);
  release_view_(m_lut_view);
  release_tex_(m_lut_tex);

  if (m_hist_pipe)
  {
    wgpuComputePipelineRelease(m_hist_pipe);
    m_hist_pipe = nullptr;
  }
  if (m_reduce_pipe)
  {
    wgpuComputePipelineRelease(m_reduce_pipe);
    m_reduce_pipe = nullptr;
  }
  if (m_plot_pipe)
  {
    wgpuRenderPipelineRelease(m_plot_pipe);
    m_plot_pipe = nullptr;
  }
  if (m_blit_pipe)
  {
    wgpuRenderPipelineRelease(m_blit_pipe);
    m_blit_pipe = nullptr;
  }
  if (m_hist_pll)
  {
    wgpuPipelineLayoutRelease(m_hist_pll);
    m_hist_pll = nullptr;
  }
  if (m_plot_pll)
  {
    wgpuPipelineLayoutRelease(m_plot_pll);
    m_plot_pll = nullptr;
  }
  if (m_blit_pll)
  {
    wgpuPipelineLayoutRelease(m_blit_pll);
    m_blit_pll = nullptr;
  }
  if (m_hist_bgl)
  {
    wgpuBindGroupLayoutRelease(m_hist_bgl);
    m_hist_bgl = nullptr;
  }
  if (m_plot_bgl)
  {
    wgpuBindGroupLayoutRelease(m_plot_bgl);
    m_plot_bgl = nullptr;
  }
  if (m_blit_bgl)
  {
    wgpuBindGroupLayoutRelease(m_blit_bgl);
    m_blit_bgl = nullptr;
  }
  if (m_blit_sampler)
  {
    wgpuSamplerRelease(m_blit_sampler);
    m_blit_sampler = nullptr;
  }
  if (m_bins)
  {
    wgpuBufferRelease(m_bins);
    m_bins = nullptr;
  }
  if (m_params)
  {
    wgpuBufferRelease(m_params);
    m_params = nullptr;
  }
  if (m_queue)
  {
    wgpuQueueRelease(m_queue);
    m_queue = nullptr;
  }
  m_device         = nullptr;
  m_surface_format = WGPUTextureFormat_Undefined;
  m_depth_format   = WGPUTextureFormat_Undefined;
  m_srgb           = false;
}

bool Viewport_hist::create_pipelines_(std::string& error)
{
  WGPUBufferDescriptor bins_desc = {};
  bins_desc.usage                = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
  bins_desc.size                 = static_cast<std::uint64_t>(c_hist_u32_count) * sizeof(std::uint32_t);
  m_bins                         = wgpuDeviceCreateBuffer(m_device, &bins_desc);

  WGPUBufferDescriptor params_desc = {};
  params_desc.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  params_desc.size                 = sizeof(Params);
  m_params                         = wgpuDeviceCreateBuffer(m_device, &params_desc);

  WGPUSamplerDescriptor samp_desc = {};
  samp_desc.addressModeU          = WGPUAddressMode_ClampToEdge;
  samp_desc.addressModeV          = WGPUAddressMode_ClampToEdge;
  samp_desc.addressModeW          = WGPUAddressMode_ClampToEdge;
  samp_desc.magFilter             = WGPUFilterMode_Nearest;
  samp_desc.minFilter             = WGPUFilterMode_Nearest;
  samp_desc.mipmapFilter          = WGPUMipmapFilterMode_Nearest;
  samp_desc.maxAnisotropy         = 1;
  m_blit_sampler                  = wgpuDeviceCreateSampler(m_device, &samp_desc);

  WGPUBindGroupLayoutEntry hist_entries[3] = {};
  hist_entries[0].binding                  = 0;
  hist_entries[0].visibility               = WGPUShaderStage_Compute;
  hist_entries[0].texture.sampleType       = WGPUTextureSampleType_Float;
  hist_entries[0].texture.viewDimension    = WGPUTextureViewDimension_2D;
  hist_entries[1].binding                  = 1;
  hist_entries[1].visibility               = WGPUShaderStage_Compute;
  hist_entries[1].buffer.type              = WGPUBufferBindingType_Storage;
  hist_entries[1].buffer.minBindingSize    = bins_desc.size;
  hist_entries[2].binding                  = 2;
  hist_entries[2].visibility               = WGPUShaderStage_Compute;
  hist_entries[2].buffer.type              = WGPUBufferBindingType_Uniform;
  hist_entries[2].buffer.minBindingSize    = sizeof(Params);

  WGPUBindGroupLayoutDescriptor hist_bgl_desc = {};
  hist_bgl_desc.entryCount                    = 3;
  hist_bgl_desc.entries                       = hist_entries;
  m_hist_bgl                                  = wgpuDeviceCreateBindGroupLayout(m_device, &hist_bgl_desc);

  WGPUBindGroupLayoutEntry plot_entries[2] = {};
  plot_entries[0].binding                  = 0;
  plot_entries[0].visibility               = WGPUShaderStage_Fragment;
  plot_entries[0].buffer.type              = WGPUBufferBindingType_ReadOnlyStorage;
  plot_entries[0].buffer.minBindingSize    = bins_desc.size;
  plot_entries[1].binding                  = 1;
  plot_entries[1].visibility               = WGPUShaderStage_Fragment;
  plot_entries[1].buffer.type              = WGPUBufferBindingType_Uniform;
  plot_entries[1].buffer.minBindingSize    = sizeof(Params);

  WGPUBindGroupLayoutDescriptor plot_bgl_desc = {};
  plot_bgl_desc.entryCount                    = 2;
  plot_bgl_desc.entries                       = plot_entries;
  m_plot_bgl                                  = wgpuDeviceCreateBindGroupLayout(m_device, &plot_bgl_desc);

  WGPUBindGroupLayoutEntry blit_entries[4] = {};
  blit_entries[0].binding                  = 0;
  blit_entries[0].visibility               = WGPUShaderStage_Fragment;
  blit_entries[0].sampler.type             = WGPUSamplerBindingType_NonFiltering;
  blit_entries[1].binding                  = 1;
  blit_entries[1].visibility               = WGPUShaderStage_Fragment;
  blit_entries[1].texture.sampleType       = WGPUTextureSampleType_Float;
  blit_entries[1].texture.viewDimension    = WGPUTextureViewDimension_2D;
  blit_entries[2].binding                  = 2;
  blit_entries[2].visibility               = WGPUShaderStage_Fragment;
  blit_entries[2].texture.sampleType       = WGPUTextureSampleType_Float;
  blit_entries[2].texture.viewDimension    = WGPUTextureViewDimension_2D;
  blit_entries[3].binding                  = 3;
  blit_entries[3].visibility               = WGPUShaderStage_Fragment;
  blit_entries[3].buffer.type              = WGPUBufferBindingType_Uniform;
  blit_entries[3].buffer.minBindingSize    = sizeof(Params);

  WGPUBindGroupLayoutDescriptor blit_bgl_desc = {};
  blit_bgl_desc.entryCount                    = 4;
  blit_bgl_desc.entries                       = blit_entries;
  m_blit_bgl                                  = wgpuDeviceCreateBindGroupLayout(m_device, &blit_bgl_desc);

  WGPUPipelineLayoutDescriptor hist_pll_desc = {};
  hist_pll_desc.bindGroupLayoutCount         = 1;
  hist_pll_desc.bindGroupLayouts             = &m_hist_bgl;
  m_hist_pll                                 = wgpuDeviceCreatePipelineLayout(m_device, &hist_pll_desc);

  WGPUPipelineLayoutDescriptor plot_pll_desc = {};
  plot_pll_desc.bindGroupLayoutCount         = 1;
  plot_pll_desc.bindGroupLayouts             = &m_plot_bgl;
  m_plot_pll                                 = wgpuDeviceCreatePipelineLayout(m_device, &plot_pll_desc);

  WGPUPipelineLayoutDescriptor blit_pll_desc = {};
  blit_pll_desc.bindGroupLayoutCount         = 1;
  blit_pll_desc.bindGroupLayouts             = &m_blit_bgl;
  m_blit_pll                                 = wgpuDeviceCreatePipelineLayout(m_device, &blit_pll_desc);

  WGPUShaderModule hist_shader = create_shader_module_(m_device, c_hist_compute_wgsl);
  WGPUShaderModule plot_shader = create_shader_module_(m_device, c_plot_wgsl);
  WGPUShaderModule blit_shader = create_shader_module_(m_device, c_blit_wgsl);
  if (!hist_shader || !plot_shader || !blit_shader)
  {
    if (hist_shader)
      wgpuShaderModuleRelease(hist_shader);

    if (plot_shader)
      wgpuShaderModuleRelease(plot_shader);

    if (blit_shader)
      wgpuShaderModuleRelease(blit_shader);

    error = "Failed to create histogram shaders";
    return false;
  }

  WGPUComputePipelineDescriptor hist_pd = {};
  hist_pd.layout                        = m_hist_pll;
  hist_pd.compute.module                = hist_shader;
  hist_pd.compute.entryPoint            = {"hist_main", WGPU_STRLEN};
  m_hist_pipe                           = wgpuDeviceCreateComputePipeline(m_device, &hist_pd);

  WGPUComputePipelineDescriptor reduce_pd = {};
  reduce_pd.layout                        = m_hist_pll;
  reduce_pd.compute.module                = hist_shader;
  reduce_pd.compute.entryPoint            = {"reduce_max", WGPU_STRLEN};
  m_reduce_pipe                           = wgpuDeviceCreateComputePipeline(m_device, &reduce_pd);

  WGPUColorTargetState plot_target = {};
  plot_target.format               = WGPUTextureFormat_RGBA8Unorm;
  plot_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState plot_frag = {};
  plot_frag.module            = plot_shader;
  plot_frag.entryPoint        = {"fs_main", WGPU_STRLEN};
  plot_frag.targetCount       = 1;
  plot_frag.targets           = &plot_target;

  WGPURenderPipelineDescriptor plot_pd = {};
  plot_pd.layout                       = m_plot_pll;
  plot_pd.vertex.module                = plot_shader;
  plot_pd.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
  plot_pd.fragment                     = &plot_frag;
  plot_pd.primitive.topology           = WGPUPrimitiveTopology_TriangleList;
  plot_pd.primitive.frontFace          = WGPUFrontFace_CCW;
  plot_pd.primitive.cullMode           = WGPUCullMode_None;
  plot_pd.multisample.count            = 1;
  plot_pd.multisample.mask             = ~0u;
  m_plot_pipe                          = wgpuDeviceCreateRenderPipeline(m_device, &plot_pd);

  WGPUColorTargetState blit_target = {};
  blit_target.format               = m_surface_format;
  blit_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState blit_frag = {};
  blit_frag.module            = blit_shader;
  blit_frag.entryPoint        = {"fs_main", WGPU_STRLEN};
  blit_frag.targetCount       = 1;
  blit_frag.targets           = &blit_target;

  WGPUDepthStencilState blit_depth = {};
  blit_depth.format                = m_depth_format;
  blit_depth.depthWriteEnabled     = WGPUOptionalBool_False;
  blit_depth.depthCompare          = WGPUCompareFunction_Always;

  WGPURenderPipelineDescriptor blit_pd = {};
  blit_pd.layout                       = m_blit_pll;
  blit_pd.vertex.module                = blit_shader;
  blit_pd.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
  blit_pd.fragment                     = &blit_frag;
  blit_pd.primitive.topology           = WGPUPrimitiveTopology_TriangleList;
  blit_pd.primitive.frontFace          = WGPUFrontFace_CCW;
  blit_pd.primitive.cullMode           = WGPUCullMode_None;
  blit_pd.depthStencil                 = &blit_depth;
  blit_pd.multisample.count            = 1;
  blit_pd.multisample.mask             = ~0u;
  m_blit_pipe                          = wgpuDeviceCreateRenderPipeline(m_device, &blit_pd);

  wgpuShaderModuleRelease(hist_shader);
  wgpuShaderModuleRelease(plot_shader);
  wgpuShaderModuleRelease(blit_shader);

  WGPUBindGroupEntry plot_bg_entries[2] = {};
  plot_bg_entries[0].binding            = 0;
  plot_bg_entries[0].buffer             = m_bins;
  plot_bg_entries[0].size               = bins_desc.size;
  plot_bg_entries[1].binding            = 1;
  plot_bg_entries[1].buffer             = m_params;
  plot_bg_entries[1].size               = sizeof(Params);

  WGPUBindGroupDescriptor plot_bg_desc = {};
  plot_bg_desc.layout                  = m_plot_bgl;
  plot_bg_desc.entryCount              = 2;
  plot_bg_desc.entries                 = plot_bg_entries;
  m_plot_bg                            = wgpuDeviceCreateBindGroup(m_device, &plot_bg_desc);

  if (!m_bins || !m_params || !m_blit_sampler || !m_hist_bgl || !m_plot_bgl || !m_blit_bgl || !m_hist_pll || !m_plot_pll ||
      !m_blit_pll || !m_hist_pipe || !m_reduce_pipe || !m_plot_pipe || !m_blit_pipe || !m_plot_bg)
  {
    error = "Failed to create histogram pipelines";
    return false;
  }

  return true;
}

bool Viewport_hist::create_plot_target_()
{
  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {static_cast<std::uint32_t>(c_hist_plot_width), static_cast<std::uint32_t>(c_hist_plot_height), 1};
  td.format                = WGPUTextureFormat_RGBA8Unorm;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  m_plot_tex               = wgpuDeviceCreateTexture(m_device, &td);
  if (!m_plot_tex)
    return false;

  m_plot_view = wgpuTextureCreateView(m_plot_tex, nullptr);
  return m_plot_view != nullptr;
}

bool Viewport_hist::create_lut_target_()
{
  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {static_cast<std::uint32_t>(c_hist_bins), 1, 1};
  td.format                = WGPUTextureFormat_RGBA8Unorm;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  m_lut_tex                = wgpuDeviceCreateTexture(m_device, &td);
  if (!m_lut_tex)
    return false;

  m_lut_view = wgpuTextureCreateView(m_lut_tex, nullptr);
  return m_lut_view != nullptr;
}

void Viewport_hist::release_scene_()
{
  release_bind_group_(m_hist_bg);
  release_bind_group_(m_blit_bg);
  release_view_(m_scene_view);
  release_tex_(m_scene_tex);
  m_scene_w = 0;
  m_scene_h = 0;
}

void Viewport_hist::rebuild_scene_bind_groups_()
{
  release_bind_group_(m_hist_bg);
  release_bind_group_(m_blit_bg);
  if (!m_scene_view || !m_bins || !m_params || !m_blit_sampler || !m_lut_view)
    return;

  const std::uint64_t bins_bytes = static_cast<std::uint64_t>(c_hist_u32_count) * sizeof(std::uint32_t);

  WGPUBindGroupEntry hist_entries[3] = {};
  hist_entries[0].binding            = 0;
  hist_entries[0].textureView        = m_scene_view;
  hist_entries[1].binding            = 1;
  hist_entries[1].buffer             = m_bins;
  hist_entries[1].size               = bins_bytes;
  hist_entries[2].binding            = 2;
  hist_entries[2].buffer             = m_params;
  hist_entries[2].size               = sizeof(Params);

  WGPUBindGroupDescriptor hist_bg_desc = {};
  hist_bg_desc.layout                  = m_hist_bgl;
  hist_bg_desc.entryCount              = 3;
  hist_bg_desc.entries                 = hist_entries;
  m_hist_bg                            = wgpuDeviceCreateBindGroup(m_device, &hist_bg_desc);

  WGPUBindGroupEntry blit_entries[4] = {};
  blit_entries[0].binding            = 0;
  blit_entries[0].sampler            = m_blit_sampler;
  blit_entries[1].binding            = 1;
  blit_entries[1].textureView        = m_scene_view;
  blit_entries[2].binding            = 2;
  blit_entries[2].textureView        = m_lut_view;
  blit_entries[3].binding            = 3;
  blit_entries[3].buffer             = m_params;
  blit_entries[3].size               = sizeof(Params);

  WGPUBindGroupDescriptor blit_bg_desc = {};
  blit_bg_desc.layout                  = m_blit_bgl;
  blit_bg_desc.entryCount              = 4;
  blit_bg_desc.entries                 = blit_entries;
  m_blit_bg                            = wgpuDeviceCreateBindGroup(m_device, &blit_bg_desc);
}

bool Viewport_hist::ensure_scene(int width, int height)
{
  if (width <= 0 || height <= 0 || !m_device)
    return false;

  if (m_scene_tex && m_scene_w == width && m_scene_h == height)
    return m_scene_view && m_hist_bg && m_blit_bg;

  release_scene_();

  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
  td.format                = m_surface_format;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  m_scene_tex              = wgpuDeviceCreateTexture(m_device, &td);
  if (!m_scene_tex)
    return false;

  m_scene_view = wgpuTextureCreateView(m_scene_tex, nullptr);
  m_scene_w    = width;
  m_scene_h    = height;
  rebuild_scene_bind_groups_();
  return m_scene_view && m_hist_bg && m_blit_bg;
}

void Viewport_hist::encode(WGPUCommandEncoder encoder, bool log_scale)
{
  if (!encoder || !m_hist_pipe || !m_reduce_pipe || !m_plot_pipe || !m_hist_bg || !m_plot_bg || !m_plot_view || !m_bins ||
      !m_params || !m_queue)
    return;

  Params p{};
  p.srgb      = m_srgb ? 1u : 0u;
  p.log_scale = log_scale ? 1u : 0u;
  wgpuQueueWriteBuffer(m_queue, m_params, 0, &p, sizeof(p));

  const std::uint64_t clear_bytes = static_cast<std::uint64_t>(c_hist_max_slot + 1) * sizeof(std::uint32_t);
  wgpuCommandEncoderClearBuffer(encoder, m_bins, 0, clear_bytes);

  const std::uint32_t gx = (static_cast<std::uint32_t>(m_scene_w) + static_cast<std::uint32_t>(c_hist_workgroup) - 1u) /
                           static_cast<std::uint32_t>(c_hist_workgroup);
  const std::uint32_t gy = (static_cast<std::uint32_t>(m_scene_h) + static_cast<std::uint32_t>(c_hist_workgroup) - 1u) /
                           static_cast<std::uint32_t>(c_hist_workgroup);

  WGPUComputePassDescriptor cp_desc = {};
  WGPUComputePassEncoder    cp      = wgpuCommandEncoderBeginComputePass(encoder, &cp_desc);
  wgpuComputePassEncoderSetPipeline(cp, m_hist_pipe);
  wgpuComputePassEncoderSetBindGroup(cp, 0, m_hist_bg, 0, nullptr);
  wgpuComputePassEncoderDispatchWorkgroups(cp, gx, gy, 1);
  wgpuComputePassEncoderSetPipeline(cp, m_reduce_pipe);
  wgpuComputePassEncoderSetBindGroup(cp, 0, m_hist_bg, 0, nullptr);
  wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
  wgpuComputePassEncoderEnd(cp);
  wgpuComputePassEncoderRelease(cp);

  WGPURenderPassColorAttachment color = {};
  color.depthSlice                    = WGPU_DEPTH_SLICE_UNDEFINED;
  color.loadOp                        = WGPULoadOp_Clear;
  color.storeOp                       = WGPUStoreOp_Store;
  color.clearValue                    = {0.0, 0.0, 0.0, 1.0};
  color.view                          = m_plot_view;

  WGPURenderPassDescriptor rp_desc = {};
  rp_desc.colorAttachmentCount     = 1;
  rp_desc.colorAttachments         = &color;
  WGPURenderPassEncoder plot_pass  = wgpuCommandEncoderBeginRenderPass(encoder, &rp_desc);
  wgpuRenderPassEncoderSetPipeline(plot_pass, m_plot_pipe);
  wgpuRenderPassEncoderSetBindGroup(plot_pass, 0, m_plot_bg, 0, nullptr);
  wgpuRenderPassEncoderDraw(plot_pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(plot_pass);
  wgpuRenderPassEncoderRelease(plot_pass);
}

void Viewport_hist::blit(WGPURenderPassEncoder pass) const
{
  if (!pass || !m_blit_pipe || !m_blit_bg)
    return;

  wgpuRenderPassEncoderSetPipeline(pass, m_blit_pipe);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_blit_bg, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
}

void Viewport_hist::upload_lut(const std::uint8_t lut[c_hist_bins][4])
{
  if (!m_queue || !m_lut_tex)
    return;

  WGPUTexelCopyTextureInfo dst = {};
  dst.texture                  = m_lut_tex;
  dst.aspect                   = WGPUTextureAspect_All;

  WGPUTexelCopyBufferLayout layout = {};
  layout.bytesPerRow               = static_cast<std::uint32_t>(c_hist_bins) * 4u;
  layout.rowsPerImage              = 1;

  WGPUExtent3D extent = {static_cast<std::uint32_t>(c_hist_bins), 1, 1};
  wgpuQueueWriteTexture(m_queue, &dst, lut, static_cast<std::size_t>(c_hist_bins) * 4u, &layout, &extent);
}
} // namespace hist

#include "globe/globe_renderer.h"

#include "geo/constants.h"
#include "geo/ecef.h"
#include "geo/web_mercator.h"
#include "tiles/imagery_decoder.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace globe
{
namespace
{
struct Vertex
{
  float px, py, pz;
  float nx, ny, nz;
};

struct Uniforms
{
  float mvp[16];
};

constexpr int c_tile_px = 256;

const char* c_shader_wgsl = R"(
struct Uniforms {
  mvp : mat4x4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;
@group(0) @binding(1) var terrain_samp : sampler;
@group(0) @binding(2) var terrain_tex : texture_2d<f32>;

struct VertexInput {
  @location(0) position : vec3f,
  @location(1) normal : vec3f,
};

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) world_pos : vec3f,
  @location(1) normal : vec3f,
};

@vertex
fn vs_main(in : VertexInput) -> VertexOutput {
  var out : VertexOutput;
  out.position = uniforms.mvp * vec4f(in.position, 1.0);
  out.world_pos = in.position;
  out.normal = in.normal;
  return out;
}

fn web_mercator_uv(pos : vec3f) -> vec2f {
  let r = max(length(pos), 1e-6);
  let lat = asin(clamp(pos.z / r, -1.0, 1.0));
  let lon = atan2(pos.y, pos.x);
  let max_lat = 1.4844222297453324; // ~85.05112878 deg
  let lat_c = clamp(lat, -max_lat, max_lat);
  let x = (lon + 3.141592653589793) / (2.0 * 3.141592653589793);
  let merc_y = log(tan(0.7853981633974483 + 0.5 * lat_c));
  let y = 0.5 - merc_y / (2.0 * 3.141592653589793);
  return vec2f(fract(x), clamp(y, 0.0, 1.0));
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let uv = web_mercator_uv(in.world_pos);
  let albedo = textureSample(terrain_tex, terrain_samp, uv).rgb;
  let n = normalize(in.normal);
  let light = normalize(vec3f(0.35, 0.15, 0.9));
  let ndotl = max(dot(n, light), 0.0);
  let shade = 0.35 + 0.65 * ndotl;
  return vec4f(albedo * shade, 1.0);
}
)";

WGPUShaderModule create_shader_module_(WGPUDevice device, const char* code)
{
  WGPUShaderSourceWGSL wgsl = {};
  wgsl.chain.sType          = WGPUSType_ShaderSourceWGSL;
  wgsl.code                 = {code, WGPU_STRLEN};
  WGPUShaderModuleDescriptor desc = {};
  desc.nextInChain                = &wgsl.chain;
  return wgpuDeviceCreateShaderModule(device, &desc);
}
} // namespace

bool Globe_renderer::init(WGPUDevice device, WGPUTextureFormat surface_format, std::string& error)
{
  if (!device)
  {
    error = "WGPUDevice is null";
    return false;
  }
  m_device         = device;
  m_queue          = wgpuDeviceGetQueue(m_device);
  m_surface_format = surface_format;
  m_stats.atlas_zoom = m_atlas_zoom;
  m_stats.tiles_total = geo::tile_count_at_level(m_atlas_zoom) * geo::tile_count_at_level(m_atlas_zoom);

  if (!create_pipeline_(error) || !create_sphere_mesh_(error) || !create_placeholder_texture_(error))
  {
    shutdown();
    return false;
  }
  rebuild_bind_group_();
  return m_bind_group != nullptr;
}

bool Globe_renderer::create_pipeline_(std::string& error)
{
  WGPUShaderModule shader = create_shader_module_(m_device, c_shader_wgsl);
  if (!shader)
  {
    error = "Failed to create sphere shader";
    return false;
  }

  WGPUBufferDescriptor ubo_desc = {};
  ubo_desc.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  ubo_desc.size                 = sizeof(Uniforms);
  m_uniform_buffer              = wgpuDeviceCreateBuffer(m_device, &ubo_desc);

  WGPUSamplerDescriptor samp_desc = {};
  samp_desc.addressModeU          = WGPUAddressMode_Repeat;
  samp_desc.addressModeV          = WGPUAddressMode_ClampToEdge;
  samp_desc.addressModeW          = WGPUAddressMode_ClampToEdge;
  samp_desc.magFilter             = WGPUFilterMode_Linear;
  samp_desc.minFilter             = WGPUFilterMode_Linear;
  samp_desc.mipmapFilter          = WGPUMipmapFilterMode_Nearest;
  samp_desc.maxAnisotropy         = 1;
  m_sampler                       = wgpuDeviceCreateSampler(m_device, &samp_desc);

  WGPUBindGroupLayoutEntry entries[3] = {};
  entries[0].binding                  = 0;
  entries[0].visibility               = WGPUShaderStage_Vertex;
  entries[0].buffer.type              = WGPUBufferBindingType_Uniform;
  entries[0].buffer.minBindingSize    = sizeof(Uniforms);
  entries[1].binding                  = 1;
  entries[1].visibility               = WGPUShaderStage_Fragment;
  entries[1].sampler.type             = WGPUSamplerBindingType_Filtering;
  entries[2].binding                  = 2;
  entries[2].visibility               = WGPUShaderStage_Fragment;
  entries[2].texture.sampleType       = WGPUTextureSampleType_Float;
  entries[2].texture.viewDimension    = WGPUTextureViewDimension_2D;

  WGPUBindGroupLayoutDescriptor bgl_desc = {};
  bgl_desc.entryCount                    = 3;
  bgl_desc.entries                       = entries;
  m_bind_group_layout                    = wgpuDeviceCreateBindGroupLayout(m_device, &bgl_desc);

  WGPUPipelineLayoutDescriptor pll_desc = {};
  pll_desc.bindGroupLayoutCount         = 1;
  pll_desc.bindGroupLayouts             = &m_bind_group_layout;
  WGPUPipelineLayout pipeline_layout    = wgpuDeviceCreatePipelineLayout(m_device, &pll_desc);

  WGPUVertexAttribute attrs[2] = {};
  attrs[0].format              = WGPUVertexFormat_Float32x3;
  attrs[0].offset              = 0;
  attrs[0].shaderLocation      = 0;
  attrs[1].format              = WGPUVertexFormat_Float32x3;
  attrs[1].offset              = sizeof(float) * 3;
  attrs[1].shaderLocation      = 1;

  WGPUVertexBufferLayout vbl = {};
  vbl.arrayStride            = sizeof(Vertex);
  vbl.stepMode               = WGPUVertexStepMode_Vertex;
  vbl.attributeCount         = 2;
  vbl.attributes             = attrs;

  WGPUColorTargetState color_target = {};
  color_target.format               = m_surface_format;
  color_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState fragment = {};
  fragment.module            = shader;
  fragment.entryPoint        = {"fs_main", WGPU_STRLEN};
  fragment.targetCount       = 1;
  fragment.targets           = &color_target;

  WGPUDepthStencilState depth = {};
  depth.format                = WGPUTextureFormat_Depth24Plus;
  depth.depthWriteEnabled     = WGPUOptionalBool_True;
  depth.depthCompare          = WGPUCompareFunction_Less;

  WGPURenderPipelineDescriptor pipeline_desc = {};
  pipeline_desc.layout                       = pipeline_layout;
  pipeline_desc.vertex.module                = shader;
  pipeline_desc.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
  pipeline_desc.vertex.bufferCount           = 1;
  pipeline_desc.vertex.buffers               = &vbl;
  pipeline_desc.fragment                     = &fragment;
  pipeline_desc.primitive.topology           = WGPUPrimitiveTopology_TriangleList;
  pipeline_desc.primitive.frontFace          = WGPUFrontFace_CCW;
  pipeline_desc.primitive.cullMode           = WGPUCullMode_Back;
  pipeline_desc.depthStencil                 = &depth;
  pipeline_desc.multisample.count            = 1;
  pipeline_desc.multisample.mask             = ~0u;

  m_pipeline = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  wgpuPipelineLayoutRelease(pipeline_layout);
  wgpuShaderModuleRelease(shader);

  if (!m_pipeline || !m_uniform_buffer || !m_sampler || !m_bind_group_layout)
  {
    error = "Failed to create textured sphere pipeline";
    return false;
  }
  return true;
}

bool Globe_renderer::create_sphere_mesh_(std::string& error)
{
  const int segments = m_segments;
  const int rings    = m_rings;
  m_stats.segments   = segments;
  m_stats.rings      = rings;

  std::vector<Vertex>        vertices;
  std::vector<std::uint32_t> indices;
  vertices.reserve(static_cast<std::size_t>((rings + 1) * (segments + 1)));

  for (int j = 0; j <= rings; ++j)
  {
    const double v   = static_cast<double>(j) / static_cast<double>(rings);
    const double lat = geo::c_half_pi - v * geo::c_pi;
    for (int i = 0; i <= segments; ++i)
    {
      const double u   = static_cast<double>(i) / static_cast<double>(segments);
      const double lon = u * geo::c_two_pi - geo::c_pi;
      const glm::dvec3 n    = geo::geodetic_normal(lat, lon);
      const glm::dvec3 ecef = n * geo::c_earth_radius;
      Vertex vtx{};
      vtx.px = static_cast<float>(ecef.x);
      vtx.py = static_cast<float>(ecef.y);
      vtx.pz = static_cast<float>(ecef.z);
      vtx.nx = static_cast<float>(n.x);
      vtx.ny = static_cast<float>(n.y);
      vtx.nz = static_cast<float>(n.z);
      vertices.push_back(vtx);
    }
  }

  const int stride = segments + 1;
  indices.reserve(static_cast<std::size_t>(rings * segments * 6));
  for (int j = 0; j < rings; ++j)
  {
    for (int i = 0; i < segments; ++i)
    {
      const std::uint32_t i0 = static_cast<std::uint32_t>(j * stride + i);
      const std::uint32_t i1 = i0 + 1;
      const std::uint32_t i2 = i0 + static_cast<std::uint32_t>(stride);
      const std::uint32_t i3 = i2 + 1;
      // CCW when viewed from outside (i = east, j = south; camera looks toward -radial).
      indices.push_back(i0);
      indices.push_back(i2);
      indices.push_back(i1);
      indices.push_back(i1);
      indices.push_back(i2);
      indices.push_back(i3);
    }
  }

  {
    WGPUBufferDescriptor vd = {};
    vd.usage                = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    vd.size                 = vertices.size() * sizeof(Vertex);
    m_vertex_buffer         = wgpuDeviceCreateBuffer(m_device, &vd);
    wgpuQueueWriteBuffer(m_queue, m_vertex_buffer, 0, vertices.data(), vd.size);
  }
  {
    WGPUBufferDescriptor id = {};
    id.usage                = WGPUBufferUsage_Index | WGPUBufferUsage_CopyDst;
    id.size                 = indices.size() * sizeof(std::uint32_t);
    m_index_buffer          = wgpuDeviceCreateBuffer(m_device, &id);
    wgpuQueueWriteBuffer(m_queue, m_index_buffer, 0, indices.data(), id.size);
    m_index_count = static_cast<std::uint32_t>(indices.size());
  }

  if (!m_vertex_buffer || !m_index_buffer || m_index_count == 0)
  {
    error = "Failed to create sphere mesh buffers";
    return false;
  }
  return true;
}

bool Globe_renderer::create_placeholder_texture_(std::string& error)
{
  const std::uint8_t px[4] = {40, 80, 120, 255};
  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {1, 1, 1};
  td.format                = WGPUTextureFormat_RGBA8Unorm;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  m_texture                = wgpuDeviceCreateTexture(m_device, &td);
  if (!m_texture)
  {
    error = "Failed to create placeholder texture";
    return false;
  }
  m_owns_texture = true;

  WGPUTexelCopyTextureInfo dst = {};
  dst.texture                  = m_texture;
  dst.aspect                   = WGPUTextureAspect_All;
  WGPUTexelCopyBufferLayout layout = {};
  layout.bytesPerRow               = 256;
  layout.rowsPerImage              = 1;
  std::uint8_t row[256]            = {};
  row[0] = px[0];
  row[1] = px[1];
  row[2] = px[2];
  row[3] = px[3];
  WGPUExtent3D extent = {1, 1, 1};
  wgpuQueueWriteTexture(m_queue, &dst, row, sizeof(row), &layout, &extent);

  m_texture_view = wgpuTextureCreateView(m_texture, nullptr);
  return m_texture_view != nullptr;
}

void Globe_renderer::rebuild_bind_group_()
{
  if (m_bind_group)
  {
    wgpuBindGroupRelease(m_bind_group);
    m_bind_group = nullptr;
  }
  if (!m_bind_group_layout || !m_uniform_buffer || !m_sampler || !m_texture_view)
    return;

  WGPUBindGroupEntry bg_entries[3] = {};
  bg_entries[0].binding            = 0;
  bg_entries[0].buffer             = m_uniform_buffer;
  bg_entries[0].size               = sizeof(Uniforms);
  bg_entries[1].binding            = 1;
  bg_entries[1].sampler            = m_sampler;
  bg_entries[2].binding            = 2;
  bg_entries[2].textureView        = m_texture_view;

  WGPUBindGroupDescriptor bg_desc = {};
  bg_desc.layout                  = m_bind_group_layout;
  bg_desc.entryCount              = 3;
  bg_desc.entries                 = bg_entries;
  m_bind_group                    = wgpuDeviceCreateBindGroup(m_device, &bg_desc);
}

void Globe_renderer::try_build_atlas_()
{
  if (m_atlas_built)
    return;

  const int n = geo::tile_count_at_level(m_atlas_zoom);
  int       ready = 0;
  int       loading = 0;
  int       failed = 0;

  for (int y = 0; y < n; ++y)
  {
    for (int x = 0; x < n; ++x)
    {
      tiles::Tile_key key{tiles::Tile_layer::Imagery, {m_atlas_zoom, y, x}};
      tiles::Tile_data* data = m_imagery.try_get(key);
      if (!data || data->status == tiles::Tile_status::Loading || data->status == tiles::Tile_status::Missing)
        ++loading;
      else if (data->status == tiles::Tile_status::Ready)
        ++ready;
      else
        ++failed;
    }
  }

  m_stats.tiles_ready   = ready;
  m_stats.tiles_loading = loading;
  m_stats.tiles_total   = n * n;

  // Build when all tiles have finished (ready or failed); require at least one ready.
  if (loading > 0 || ready == 0)
    return;

  const int atlas_w = n * c_tile_px;
  const int atlas_h = n * c_tile_px;
  std::vector<std::uint8_t> atlas(static_cast<std::size_t>(atlas_w) * static_cast<std::size_t>(atlas_h) * 4u, 40);

  for (int y = 0; y < n; ++y)
  {
    for (int x = 0; x < n; ++x)
    {
      tiles::Tile_key key{tiles::Tile_layer::Imagery, {m_atlas_zoom, y, x}};
      tiles::Tile_data* data = m_imagery.try_get(key);
      if (!data || data->status != tiles::Tile_status::Ready)
        continue;

      tiles::Image_rgba image;
      std::string       err;
      if (!tiles::decode_image_rgba(data->bytes.data(), data->bytes.size(), image, err))
        continue;

      const int copy_w = std::min(image.width, c_tile_px);
      const int copy_h = std::min(image.height, c_tile_px);
      for (int row = 0; row < copy_h; ++row)
      {
        const std::uint8_t* src = image.rgba.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(image.width) * 4u;
        std::uint8_t*       dst =
            atlas.data() +
            (static_cast<std::size_t>(y * c_tile_px + row) * static_cast<std::size_t>(atlas_w) + static_cast<std::size_t>(x * c_tile_px)) *
                4u;
        std::memcpy(dst, src, static_cast<std::size_t>(copy_w) * 4u);
      }
    }
  }

  if (m_texture_view)
  {
    wgpuTextureViewRelease(m_texture_view);
    m_texture_view = nullptr;
  }
  if (m_texture && m_owns_texture)
  {
    wgpuTextureRelease(m_texture);
    m_texture = nullptr;
  }

  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {static_cast<std::uint32_t>(atlas_w), static_cast<std::uint32_t>(atlas_h), 1};
  td.format                = WGPUTextureFormat_RGBA8Unorm;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  m_texture                = wgpuDeviceCreateTexture(m_device, &td);
  m_owns_texture           = true;

  WGPUTexelCopyTextureInfo dst = {};
  dst.texture                  = m_texture;
  dst.aspect                   = WGPUTextureAspect_All;
  WGPUTexelCopyBufferLayout layout = {};
  layout.bytesPerRow               = static_cast<std::uint32_t>(atlas_w * 4);
  layout.rowsPerImage              = static_cast<std::uint32_t>(atlas_h);
  WGPUExtent3D extent              = td.size;
  wgpuQueueWriteTexture(m_queue, &dst, atlas.data(), atlas.size(), &layout, &extent);

  m_texture_view = wgpuTextureCreateView(m_texture, nullptr);
  rebuild_bind_group_();

  m_atlas_built        = true;
  m_stats.atlas_ready  = true;
}

void Globe_renderer::update(const camera::Globe_camera& /*cam*/)
{
  m_imagery.poll();

  const int n = geo::tile_count_at_level(m_atlas_zoom);
  for (int y = 0; y < n; ++y)
  {
    for (int x = 0; x < n; ++x)
      m_imagery.request({tiles::Tile_layer::Imagery, {m_atlas_zoom, y, x}});
  }

  try_build_atlas_();
}

void Globe_renderer::shutdown()
{
  m_http.shutdown();

  if (m_bind_group)
  {
    wgpuBindGroupRelease(m_bind_group);
    m_bind_group = nullptr;
  }
  if (m_texture_view)
  {
    wgpuTextureViewRelease(m_texture_view);
    m_texture_view = nullptr;
  }
  if (m_texture && m_owns_texture)
  {
    wgpuTextureRelease(m_texture);
    m_texture = nullptr;
  }
  m_owns_texture = false;
  if (m_sampler)
  {
    wgpuSamplerRelease(m_sampler);
    m_sampler = nullptr;
  }
  if (m_depth_view)
  {
    wgpuTextureViewRelease(m_depth_view);
    m_depth_view = nullptr;
  }
  if (m_depth_tex)
  {
    wgpuTextureRelease(m_depth_tex);
    m_depth_tex = nullptr;
  }
  if (m_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_bind_group_layout);
    m_bind_group_layout = nullptr;
  }
  if (m_pipeline)
  {
    wgpuRenderPipelineRelease(m_pipeline);
    m_pipeline = nullptr;
  }
  if (m_uniform_buffer)
  {
    wgpuBufferRelease(m_uniform_buffer);
    m_uniform_buffer = nullptr;
  }
  if (m_index_buffer)
  {
    wgpuBufferRelease(m_index_buffer);
    m_index_buffer = nullptr;
  }
  if (m_vertex_buffer)
  {
    wgpuBufferRelease(m_vertex_buffer);
    m_vertex_buffer = nullptr;
  }
  if (m_queue)
  {
    wgpuQueueRelease(m_queue);
    m_queue = nullptr;
  }
  m_device      = nullptr;
  m_index_count = 0;
}

void Globe_renderer::resize(int width, int height)
{
  ensure_depth(width, height);
}

bool Globe_renderer::ensure_depth(int width, int height)
{
  if (width <= 0 || height <= 0)
    return false;
  if (m_depth_tex && m_depth_w == width && m_depth_h == height)
    return true;

  if (m_depth_view)
  {
    wgpuTextureViewRelease(m_depth_view);
    m_depth_view = nullptr;
  }
  if (m_depth_tex)
  {
    wgpuTextureRelease(m_depth_tex);
    m_depth_tex = nullptr;
  }

  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_RenderAttachment;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
  td.format                = WGPUTextureFormat_Depth24Plus;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  m_depth_tex              = wgpuDeviceCreateTexture(m_device, &td);
  m_depth_view             = wgpuTextureCreateView(m_depth_tex, nullptr);
  m_depth_w                = width;
  m_depth_h                = height;
  return m_depth_tex && m_depth_view;
}

void Globe_renderer::draw(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect)
{
  if (!m_pipeline || !pass || !m_bind_group || m_index_count == 0)
    return;

  // Unit-sphere ECEF fits in float; look at Earth center so the globe is screen-centered.
  const glm::mat4 mvp = glm::mat4(cam.projection_matrix(aspect > 0.0f ? aspect : 1.0f) * cam.view_matrix());

  Uniforms u{};
  std::memcpy(u.mvp, &mvp[0][0], sizeof(u.mvp));
  wgpuQueueWriteBuffer(m_queue, m_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, m_pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_bind_group, 0, nullptr);
  wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m_vertex_buffer, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderSetIndexBuffer(pass, m_index_buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderDrawIndexed(pass, m_index_count, 1, 0, 0, 0);
}
} // namespace globe

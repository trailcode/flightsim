#include "buildings_osm.h"

#include "constants.h"
#include "globe_camera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstring>
#include <fstream>

namespace globe
{
namespace
{
constexpr char          c_magic[4]       = {'G', 'L', 'B', 'M'};
constexpr std::uint16_t c_version        = 1;
constexpr double        c_draw_horizon_m = 250000.0;

bool read_bytes_(std::ifstream& in, void* dst, std::size_t n)
{
  in.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(n));
  return static_cast<std::size_t>(in.gcount()) == n;
}

bool read_u16_string_(std::ifstream& in, std::string& out)
{
  std::uint16_t n = 0;
  if (!read_bytes_(in, &n, sizeof(n)))
    return false;
  out.resize(n);
  if (n == 0)
    return true;
  return read_bytes_(in, out.data(), n);
}

void fill_mvp_(float* dst, const glm::dmat4& mvp)
{
  const glm::mat4 f = glm::mat4(mvp);
  std::memcpy(dst, &f[0][0], sizeof(float) * 16);
}

glm::dvec3 sun_dir_ecef_(float offset_deg, const glm::dvec3& eye)
{
  const geo::Geodetic g   = geo::ecef_to_geodetic(eye);
  const double        lon = g.lon_rad + static_cast<double>(offset_deg) * geo::c_deg_to_rad;
  const double        lat = 0.0;
  return geo::geodetic_normal(lat, lon);
}

WGPUShaderModule create_shader_module_(WGPUDevice device, const char* code)
{
  WGPUShaderSourceWGSL wgsl = {};
  wgsl.chain.sType          = WGPUSType_ShaderSourceWGSL;
  wgsl.code                 = {code, WGPU_STRLEN};

  WGPUShaderModuleDescriptor desc = {};
  desc.nextInChain                = &wgsl.chain;
  return wgpuDeviceCreateShaderModule(device, &desc);
}

const char* c_buildings_wgsl = R"(
struct Uniforms {
  mvp : mat4x4f,
  sun_dir : vec4f,
  rte_origin : vec4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;

struct VertexInput {
  @location(0) position : vec3f,
  @location(1) normal : vec3f,
  @location(2) color : vec3f,
};

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) n : vec3f,
  @location(1) color : vec3f,
  @location(2) rte : vec3f,
};

@vertex
fn vs_main(in : VertexInput) -> VertexOutput {
  var out : VertexOutput;
  out.position = uniforms.mvp * vec4f(in.position, 1.0);
  out.n = in.normal;
  out.color = in.color;
  out.rte = uniforms.rte_origin.xyz + in.position;
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  var n = in.n;
  let nlen = length(n);
  if (nlen < 1e-20) {
    n = -in.rte;
    n = n / max(length(n), 1e-20);
  } else {
    n = n / nlen;
  }
  if (dot(n, in.rte) > 0.0) {
    n = -n;
  }
  let ndotl = max(dot(n, uniforms.sun_dir.xyz), 0.0);
  let lit = 0.22 + 0.78 * ndotl;
  return vec4f(in.color * lit, 1.0);
}
)";
} // namespace

bool Osm_buildings::load(const std::string& meshes_path, std::string& error)
{
  m_landmarks.clear();
  for (Landmark_mesh& lm : m_meshes)
    release_gpu_landmark_(lm);
  m_meshes.clear();

  if (meshes_path.empty())
  {
    error = "OSM buildings path is empty";
    return false;
  }

  std::ifstream in(meshes_path, std::ios::binary);
  if (!in)
  {
    error = "Failed to open " + meshes_path;
    return false;
  }

  char magic[4] = {};
  if (!read_bytes_(in, magic, 4) || std::memcmp(magic, c_magic, 4) != 0)
  {
    error = "Bad OSM buildings magic in " + meshes_path;
    return false;
  }

  std::uint16_t version = 0;
  std::uint16_t count   = 0;
  if (!read_bytes_(in, &version, sizeof(version)) || !read_bytes_(in, &count, sizeof(count)))
  {
    error = "Truncated OSM buildings header";
    return false;
  }
  if (version != c_version)
  {
    error = "Unsupported OSM buildings version " + std::to_string(version);
    return false;
  }

  m_meshes.reserve(count);
  m_landmarks.reserve(count);

  for (std::uint16_t i = 0; i < count; ++i)
  {
    Landmark_mesh lm;
    if (!read_u16_string_(in, lm.meta.id) || !read_u16_string_(in, lm.meta.name) || !read_u16_string_(in, lm.meta.osm))
    {
      error = "Truncated OSM landmark strings";
      return false;
    }

    double lat      = 0.0;
    double lon      = 0.0;
    float  ground_m = 0.0f;
    float  view_alt = 0.0f;
    if (!read_bytes_(in, &lat, sizeof(lat)) || !read_bytes_(in, &lon, sizeof(lon)) ||
        !read_bytes_(in, &ground_m, sizeof(ground_m)) || !read_bytes_(in, &view_alt, sizeof(view_alt)))
    {
      error = "Truncated OSM landmark pose";
      return false;
    }
    lm.meta.lat_deg    = lat;
    lm.meta.lon_deg    = lon;
    lm.meta.ground_m   = ground_m;
    lm.meta.view_alt_m = view_alt;

    std::uint32_t vcount = 0;
    std::uint32_t icount = 0;
    if (!read_bytes_(in, &vcount, sizeof(vcount)) || !read_bytes_(in, &icount, sizeof(icount)))
    {
      error = "Truncated OSM landmark mesh counts";
      return false;
    }
    if (vcount == 0 || icount == 0 || icount % 3 != 0)
    {
      error = "Invalid OSM landmark mesh counts for " + lm.meta.id;
      return false;
    }

    std::vector<float> enu(static_cast<std::size_t>(vcount) * 9u);
    if (!read_bytes_(in, enu.data(), enu.size() * sizeof(float)))
    {
      error = "Truncated OSM landmark vertices for " + lm.meta.id;
      return false;
    }
    lm.indices.resize(icount);
    if (!read_bytes_(in, lm.indices.data(), lm.indices.size() * sizeof(std::uint32_t)))
    {
      error = "Truncated OSM landmark indices for " + lm.meta.id;
      return false;
    }

    const geo::Geodetic origin_g{lat * geo::c_deg_to_rad, lon * geo::c_deg_to_rad, static_cast<double>(ground_m)};
    lm.origin_ecef         = geo::geodetic_to_ecef(origin_g);
    const glm::dmat3 basis = geo::enu_basis(origin_g.lat_rad, origin_g.lon_rad);
    lm.vertices.resize(enu.size());
    for (std::uint32_t v = 0; v < vcount; ++v)
    {
      const std::size_t o = static_cast<std::size_t>(v) * 9u;
      const glm::dvec3  enu_p(enu[o + 0], enu[o + 1], enu[o + 2]);
      const glm::dvec3  enu_n(enu[o + 3], enu[o + 4], enu[o + 5]);
      const glm::dvec3  ecef_p = basis * enu_p;
      glm::dvec3        ecef_n = basis * enu_n;
      const double      nlen   = glm::length(ecef_n);
      if (nlen > 1e-20)
        ecef_n /= nlen;
      else
        ecef_n = glm::normalize(lm.origin_ecef + ecef_p);

      lm.vertices[o + 0] = static_cast<float>(ecef_p.x);
      lm.vertices[o + 1] = static_cast<float>(ecef_p.y);
      lm.vertices[o + 2] = static_cast<float>(ecef_p.z);
      lm.vertices[o + 3] = static_cast<float>(ecef_n.x);
      lm.vertices[o + 4] = static_cast<float>(ecef_n.y);
      lm.vertices[o + 5] = static_cast<float>(ecef_n.z);
      lm.vertices[o + 6] = enu[o + 6];
      lm.vertices[o + 7] = enu[o + 7];
      lm.vertices[o + 8] = enu[o + 8];
    }

    lm.meta.vertex_count = vcount;
    lm.meta.index_count  = icount;
    m_landmarks.push_back(lm.meta);
    m_meshes.push_back(std::move(lm));
  }

  return true;
}

bool Osm_buildings::gpu_init(WGPUDevice device, WGPUQueue queue, WGPUTextureFormat surface_format, std::string& error)
{
  gpu_shutdown();
  m_device         = device;
  m_queue          = queue;
  m_surface_format = surface_format;

  if (m_meshes.empty())
    return true;

  if (!create_pipeline_(error))
    return false;

  for (Landmark_mesh& lm : m_meshes)
  {
    WGPUBufferDescriptor vb = {};
    vb.usage                = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    vb.size                 = lm.vertices.size() * sizeof(float);
    lm.vertex_buffer        = wgpuDeviceCreateBuffer(m_device, &vb);
    wgpuQueueWriteBuffer(m_queue, lm.vertex_buffer, 0, lm.vertices.data(), vb.size);

    WGPUBufferDescriptor ib = {};
    ib.usage                = WGPUBufferUsage_Index | WGPUBufferUsage_CopyDst;
    ib.size                 = lm.indices.size() * sizeof(std::uint32_t);
    lm.index_buffer         = wgpuDeviceCreateBuffer(m_device, &ib);
    wgpuQueueWriteBuffer(m_queue, lm.index_buffer, 0, lm.indices.data(), ib.size);

    WGPUBufferDescriptor ub = {};
    ub.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    ub.size                 = sizeof(Uniforms);
    lm.uniform_buffer       = wgpuDeviceCreateBuffer(m_device, &ub);

    WGPUBindGroupEntry entry = {};
    entry.binding            = 0;
    entry.buffer             = lm.uniform_buffer;
    entry.size               = sizeof(Uniforms);

    WGPUBindGroupDescriptor bg = {};
    bg.layout                  = m_bind_group_layout;
    bg.entryCount              = 1;
    bg.entries                 = &entry;
    lm.bind_group              = wgpuDeviceCreateBindGroup(m_device, &bg);

    if (!lm.vertex_buffer || !lm.index_buffer || !lm.uniform_buffer || !lm.bind_group)
    {
      error = "Failed to create OSM building GPU buffers for " + lm.meta.id;
      return false;
    }

    // CPU copies are no longer needed after upload.
    lm.vertices.clear();
    lm.vertices.shrink_to_fit();
    lm.indices.clear();
    lm.indices.shrink_to_fit();
  }

  return true;
}

void Osm_buildings::release_gpu_landmark_(Landmark_mesh& lm)
{
  if (lm.bind_group)
  {
    wgpuBindGroupRelease(lm.bind_group);
    lm.bind_group = nullptr;
  }
  if (lm.uniform_buffer)
  {
    wgpuBufferRelease(lm.uniform_buffer);
    lm.uniform_buffer = nullptr;
  }
  if (lm.index_buffer)
  {
    wgpuBufferRelease(lm.index_buffer);
    lm.index_buffer = nullptr;
  }
  if (lm.vertex_buffer)
  {
    wgpuBufferRelease(lm.vertex_buffer);
    lm.vertex_buffer = nullptr;
  }
}

void Osm_buildings::gpu_shutdown()
{
  for (Landmark_mesh& lm : m_meshes)
    release_gpu_landmark_(lm);

  if (m_pipeline)
  {
    wgpuRenderPipelineRelease(m_pipeline);
    m_pipeline = nullptr;
  }
  if (m_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_bind_group_layout);
    m_bind_group_layout = nullptr;
  }
  m_device = nullptr;
  m_queue  = nullptr;
}

bool Osm_buildings::create_pipeline_(std::string& error)
{
  WGPUShaderModule shader = create_shader_module_(m_device, c_buildings_wgsl);
  if (!shader)
  {
    error = "Failed to create OSM buildings shader";
    return false;
  }

  WGPUBindGroupLayoutEntry entry = {};
  entry.binding                  = 0;
  entry.visibility               = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
  entry.buffer.type              = WGPUBufferBindingType_Uniform;
  entry.buffer.minBindingSize    = sizeof(Uniforms);

  WGPUBindGroupLayoutDescriptor bgl = {};
  bgl.entryCount                    = 1;
  bgl.entries                       = &entry;
  m_bind_group_layout               = wgpuDeviceCreateBindGroupLayout(m_device, &bgl);

  WGPUPipelineLayoutDescriptor pll = {};
  pll.bindGroupLayoutCount         = 1;
  pll.bindGroupLayouts             = &m_bind_group_layout;
  WGPUPipelineLayout layout        = wgpuDeviceCreatePipelineLayout(m_device, &pll);

  WGPUVertexAttribute attrs[3] = {};
  attrs[0].format              = WGPUVertexFormat_Float32x3;
  attrs[0].offset              = 0;
  attrs[0].shaderLocation      = 0;
  attrs[1].format              = WGPUVertexFormat_Float32x3;
  attrs[1].offset              = sizeof(float) * 3;
  attrs[1].shaderLocation      = 1;
  attrs[2].format              = WGPUVertexFormat_Float32x3;
  attrs[2].offset              = sizeof(float) * 6;
  attrs[2].shaderLocation      = 2;

  WGPUVertexBufferLayout vbl = {};
  vbl.arrayStride            = sizeof(float) * 9;
  vbl.stepMode               = WGPUVertexStepMode_Vertex;
  vbl.attributeCount         = 3;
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
  depth.format                = WGPUTextureFormat_Depth32Float;
  depth.depthWriteEnabled     = WGPUOptionalBool_True;
  depth.depthCompare          = WGPUCompareFunction_Less;

  WGPURenderPipelineDescriptor desc = {};
  desc.layout                       = layout;
  desc.vertex.module                = shader;
  desc.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
  desc.vertex.bufferCount           = 1;
  desc.vertex.buffers               = &vbl;
  desc.fragment                     = &fragment;
  desc.primitive.topology           = WGPUPrimitiveTopology_TriangleList;
  desc.primitive.frontFace          = WGPUFrontFace_CCW;
  desc.primitive.cullMode           = WGPUCullMode_None;
  desc.depthStencil                 = &depth;
  desc.multisample.count            = 1;
  desc.multisample.mask             = ~0u;

  m_pipeline = wgpuDeviceCreateRenderPipeline(m_device, &desc);

  wgpuPipelineLayoutRelease(layout);
  wgpuShaderModuleRelease(shader);

  if (!m_pipeline || !m_bind_group_layout)
  {
    error = "Failed to create OSM buildings pipeline";
    return false;
  }
  return true;
}

void Osm_buildings::draw(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect, double near_m, double far_m,
                         float sun_offset_deg)
{
  if (!m_enabled || !m_pipeline || !pass || m_meshes.empty())
    return;

  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const glm::dmat4 view   = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj   = cam.projection_matrix(aspect, near_m, far_m);
  const glm::dvec3 sun    = sun_dir_ecef_(sun_offset_deg, eye);

  wgpuRenderPassEncoderSetPipeline(pass, m_pipeline);

  for (Landmark_mesh& lm : m_meshes)
  {
    if (!lm.bind_group || !lm.vertex_buffer || !lm.index_buffer || lm.meta.index_count == 0)
      continue;

    const double dist = glm::length(lm.origin_ecef - eye);
    if (dist > c_draw_horizon_m)
      continue;

    const glm::dvec3 rte0  = lm.origin_ecef - eye;
    const glm::dmat4 model = glm::translate(glm::dmat4(1.0), rte0);
    const glm::dmat4 mvp   = proj * view * model;

    Uniforms u{};
    fill_mvp_(u.mvp, mvp);
    u.sun_dir[0]    = static_cast<float>(sun.x);
    u.sun_dir[1]    = static_cast<float>(sun.y);
    u.sun_dir[2]    = static_cast<float>(sun.z);
    u.sun_dir[3]    = 0.0f;
    u.rte_origin[0] = static_cast<float>(rte0.x);
    u.rte_origin[1] = static_cast<float>(rte0.y);
    u.rte_origin[2] = static_cast<float>(rte0.z);
    u.rte_origin[3] = 0.0f;
    wgpuQueueWriteBuffer(m_queue, lm.uniform_buffer, 0, &u, sizeof(u));

    wgpuRenderPassEncoderSetBindGroup(pass, 0, lm.bind_group, 0, nullptr);
    wgpuRenderPassEncoderSetVertexBuffer(pass, 0, lm.vertex_buffer, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderSetIndexBuffer(pass, lm.index_buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDrawIndexed(pass, lm.meta.index_count, 1, 0, 0, 0);
  }
}

void Osm_buildings::fly_to_pose(const Osm_landmark& lm, glm::dvec3& eye, glm::dvec3& target, glm::dvec3& up)
{
  const double     lat = lm.lat_deg * geo::c_deg_to_rad;
  const double     lon = lm.lon_deg * geo::c_deg_to_rad;
  const double     alt = std::max(50.0, static_cast<double>(lm.view_alt_m));
  const glm::dvec3 n   = geo::geodetic_normal(lat, lon);
  eye                  = n * (geo::c_earth_radius + alt);
  target               = glm::dvec3(0.0);
  up                   = geo::enu_basis(lat, lon)[2];
}
} // namespace globe

#include "globe_renderer.h"

#include "constants.h"
#include "decoder_imagery.h"
#include "ecef.h"
#include "tile_obb.h"
#include "tile_selector.h"
#include "mesh_terrain.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace globe
{
namespace
{
struct Uniforms
{
  float mvp[16];
  float sun_dir[4];    // ECEF, w unused
  float rte_origin[4]; // tile origin relative to eye, w unused
  float uv_rect[4];    // ancestor imagery: xy offset, z scale, w unused
};

struct Obb_uniforms
{
  float mvp[16];
  float color[4];
};

struct Pick_uniforms
{
  float mvp[16];
  float sun_dir[4];
  float color[4];
  float center_rte[4]; // xyz = pick-eye, w = world radius
};

struct Sky_uniforms
{
  float inv_vp[16];
  float sun_dir[4]; // xyz ECEF, w = sun disk cosine
  float radial[4];  // xyz = normalize(eye), w unused
  float zenith[4];  // rgb, w = star amount
  float horizon[4]; // rgb, w = sun bloom
  float ground[4];  // rgb, w unused
};

struct Atm_uniforms
{
  float inv_vp[16];
  float planet_rte[4]; // xyz = planet center in RTE, w = planet radius
  float sun_dir[4];    // xyz ECEF/RTE, w = atmosphere radius (Karman shell)
  float params[4];     // x = scale height, y = sun intensity, z = inside shell, w unused
};

struct Cloud_uniforms
{
  float inv_vp[16];
  float planet_rte[4]; // xyz = planet center in RTE, w = planet radius
  float sun_dir[4];    // xyz ECEF/RTE, w unused
  float shell[4];      // x = r_base, y = r_top, z unused, w unused
  float density[4];    // x = coverage threshold, y = density mul, z = absorb/m view, w = absorb/m sun
  float phase[4];      // HG g1, g2, offset, scale
  float params[4];     // x = view steps, y = light steps, z = darkness, w = time
  float wind[4];       // x = wind uv/s, y unused, z = lon/lat noise scale, w unused
};

constexpr WGPUTextureFormat c_globe_depth_format = WGPUTextureFormat_Depth32Float;
constexpr int               c_cloud_noise_n      = 256;

static_assert(sizeof(Cloud_uniforms) % 16 == 0, "Cloud_uniforms must be 16-byte aligned");

struct Sky_theme_params
{
  glm::vec3 zenith;
  glm::vec3 horizon;
  glm::vec3 ground;
  float     star_amount;
  float     sun_bloom;
  float     sun_cos;
};

struct Obb_vertex
{
  float px, py, pz;
};

const char* c_shader_wgsl = R"(
struct Uniforms {
  mvp : mat4x4f,
  sun_dir : vec4f,
  rte_origin : vec4f,
  uv_rect : vec4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;
@group(0) @binding(1) var terrain_samp : sampler;
@group(0) @binding(2) var terrain_tex : texture_2d<f32>;

struct VertexInput {
  @location(0) position : vec3f,
  @location(1) normal : vec3f,
  @location(2) uv : vec2f,
};

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) uv : vec2f,
  @location(1) rte : vec3f,
  @location(2) n : vec3f,
};

@vertex
fn vs_main(in : VertexInput) -> VertexOutput {
  var out : VertexOutput;
  out.position = uniforms.mvp * vec4f(in.position, 1.0);
  out.uv = uniforms.uv_rect.xy + in.uv * uniforms.uv_rect.z;
  out.rte = uniforms.rte_origin.xyz + in.position;
  out.n = in.normal;
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let c = textureSample(terrain_tex, terrain_samp, in.uv);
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
  return vec4f(c.rgb * lit, 1.0);
}
)";

const char* c_obb_shader_wgsl = R"(
struct Uniforms {
  mvp : mat4x4f,
  color : vec4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;

struct VertexInput {
  @location(0) position : vec3f,
};

struct VertexOutput {
  @builtin(position) position : vec4f,
};

@vertex
fn vs_main(in : VertexInput) -> VertexOutput {
  var out : VertexOutput;
  out.position = uniforms.mvp * vec4f(in.position, 1.0);
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  return uniforms.color;
}
)";

const char* c_pick_marker_shader_wgsl = R"(
struct Uniforms {
  mvp : mat4x4f,
  sun_dir : vec4f,
  color : vec4f,
  center_rte : vec4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;

struct VertexInput {
  @location(0) position : vec3f,
};

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) n : vec3f,
  @location(1) view : vec3f,
};

@vertex
fn vs_main(in : VertexInput) -> VertexOutput {
  var out : VertexOutput;
  out.position = uniforms.mvp * vec4f(in.position, 1.0);
  out.n = in.position;
  let rte = uniforms.center_rte.xyz + in.position * uniforms.center_rte.w;
  out.view = -rte;
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let n = normalize(in.n);
  let l = normalize(uniforms.sun_dir.xyz);
  let v = normalize(in.view);
  let ndotl = max(dot(n, l), 0.0);
  let h = normalize(l + v);
  let spec = pow(max(dot(n, h), 0.0), 32.0);
  let lit = 0.16 + 0.62 * ndotl + 0.40 * spec;
  return vec4f(uniforms.color.rgb * lit, uniforms.color.a);
}
)";

const char* c_sky_shader_wgsl = R"(
struct Uniforms {
  inv_vp : mat4x4f,
  sun_dir : vec4f,
  radial : vec4f,
  zenith : vec4f,
  horizon : vec4f,
  ground : vec4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;
@group(0) @binding(1) var starmap_samp : sampler;
@group(0) @binding(2) var starmap_tex : texture_cube<f32>;

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) ndc : vec2f,
};

@vertex
fn vs_main(@builtin(vertex_index) i : u32) -> VertexOutput {
  var pos = vec2f(-1.0, -1.0);
  if (i == 1u) {
    pos = vec2f(3.0, -1.0);
  } else if (i == 2u) {
    pos = vec2f(-1.0, 3.0);
  }
  var out : VertexOutput;
  out.position = vec4f(pos, 1.0, 1.0);
  out.ndc = pos;
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let clip = vec4f(in.ndc, 1.0, 1.0);
  let wpos = uniforms.inv_vp * clip;
  var rd = wpos.xyz;
  if (abs(wpos.w) > 1e-8) {
    rd = wpos.xyz / wpos.w;
  }
  rd = normalize(rd);
  let map_w = uniforms.radial.w;
  let mapc = textureSample(starmap_tex, starmap_samp, rd).rgb;
  return vec4f(mapc * map_w, 1.0);
}
)";

// Karman shell as a raymarched sphere (O'Neil SkyFromAtmosphere / SkyFromSpace).
// A tessellated mesh of radius R+100 km is too coarse for the thin limb from orbit.
const char* c_atm_shader_wgsl = R"(
struct Uniforms {
  inv_vp : mat4x4f,
  planet_rte : vec4f,
  sun_dir : vec4f,
  params : vec4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) ndc : vec2f,
};

fn ray_sphere(orig : vec3f, dir : vec3f, center : vec3f, radius : f32) -> vec2f {
  let oc = orig - center;
  let b = dot(oc, dir);
  let c = dot(oc, oc) - radius * radius;
  let disc = b * b - c;
  if (disc < 0.0) {
    return vec2f(-1.0e9, -1.0e9);
  }
  let s = sqrt(disc);
  return vec2f(-b - s, -b + s);
}

fn density(p : vec3f, planet : vec3f, rp : f32, h0 : f32) -> f32 {
  let h = length(p - planet) - rp;
  return exp(-max(h, 0.0) / h0);
}

fn optical_depth(orig : vec3f, dir : vec3f, t_end : f32, planet : vec3f, rp : f32, h0 : f32) -> f32 {
  let ds = t_end / 4.0;
  var od = 0.0;
  for (var i = 0; i < 4; i++) {
    let p = orig + dir * (ds * (f32(i) + 0.5));
    od += density(p, planet, rp, h0);
  }
  return od * ds;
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
  out.position = vec4f(pos, 1.0, 1.0);
  out.ndc = pos;
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let clip = vec4f(in.ndc, 1.0, 1.0);
  let wpos = uniforms.inv_vp * clip;
  var rd = wpos.xyz;
  if (abs(wpos.w) > 1e-8) {
    rd = wpos.xyz / wpos.w;
  }
  rd = normalize(rd);

  let planet = uniforms.planet_rte.xyz;
  let rp = uniforms.planet_rte.w;
  let ra = uniforms.sun_dir.w;
  let sun = normalize(uniforms.sun_dir.xyz);
  let h0 = uniforms.params.x;
  let sun_i = uniforms.params.y;
  let inside = uniforms.params.z;

  let atm = ray_sphere(vec3f(0.0), rd, planet, ra);
  if (atm.y < 0.0) {
    return vec4f(0.0);
  }

  let t0 = max(atm.x, 0.0);
  var t1 = atm.y;
  if (t1 <= t0 + 1.0) {
    return vec4f(0.0);
  }

  let pl = ray_sphere(vec3f(0.0), rd, planet, rp);
  if (pl.y >= 0.0 && pl.x > 0.0 && pl.x < t1) {
    return vec4f(0.0);
  }

  let ds = (t1 - t0) / 8.0;
  var od_cam = 0.0;
  var insc = vec3f(0.0);
  var lit = 0.0;
  let beta = vec3f(5.8e-6, 13.5e-6, 33.1e-6) * 2.0;
  let mu = dot(rd, sun);
  let phase = 0.75 * (1.0 + mu * mu);

  for (var i = 0; i < 8; i++) {
    let t = t0 + ds * (f32(i) + 0.5);
    let p = rd * t;
    let dens = density(p, planet, rp, h0);
    od_cam += dens * ds;

    let sun_atm = ray_sphere(p, sun, planet, ra);
    if (sun_atm.y < 0.0) {
      continue;
    }
    let sun_pl = ray_sphere(p, sun, planet, rp);
    if (sun_pl.y >= 0.0 && sun_pl.x > 0.0 && sun_pl.x < sun_atm.y) {
      continue;
    }
    let od_sun = optical_depth(p, sun, max(sun_atm.y, 0.0), planet, rp, h0);
    let tr = exp(-beta * (od_cam + od_sun));
    insc += dens * tr * ds;
    lit += 1.0;
  }

  let k = mix(3.5, 1.0, inside);
  let glow = saturate(1.0 - exp(-od_cam / (h0 * k)));
  let day = mix(0.08, 1.0, lit / 8.0);
  var rgb = vec3f(0.23, 0.52, 0.96) * (0.40 + 0.60 * phase);
  rgb += min(sun_i * beta * phase * insc, vec3f(0.55));
  rgb = min(rgb * day, vec3f(1.0));
  return vec4f(rgb, glow);
}
)";

// Spherical cloud shell: Clouds-URP / Lague beer-lambert + dual HG, ECEF radii instead of an AABB.
const char* c_cloud_shader_wgsl = R"(
struct Uniforms {
  inv_vp : mat4x4f,
  planet_rte : vec4f,
  sun_dir : vec4f,
  shell : vec4f,
  density : vec4f,
  phase : vec4f,
  params : vec4f,
  wind : vec4f,
};

@group(0) @binding(0) var<uniform> uniforms : Uniforms;
@group(0) @binding(1) var noise_samp : sampler;
@group(0) @binding(2) var noise_tex : texture_2d<f32>;
@group(0) @binding(3) var depth_tex : texture_depth_2d;

struct VertexOutput {
  @builtin(position) position : vec4f,
  @location(0) ndc : vec2f,
};

fn ray_sphere(orig : vec3f, dir : vec3f, center : vec3f, radius : f32) -> vec2f {
  let oc = orig - center;
  let b = dot(oc, dir);
  let c = dot(oc, oc) - radius * radius;
  let disc = b * b - c;
  if (disc < 0.0) {
    return vec2f(-1.0e9, -1.0e9);
  }
  let s = sqrt(disc);
  return vec2f(-b - s, -b + s);
}

fn ign(p : vec2f) -> f32 {
  return fract(52.9829189 * fract(dot(p, vec2f(0.06711056, 0.00583715))));
}

fn hg(a : f32, g : f32) -> f32 {
  let g2 = g * g;
  let d = max(1.0 + g2 - 2.0 * g * a, 1.0e-4);
  return (1.0 - g2) / (12.56637 * pow(d, 1.5));
}

fn phase_fn(a : f32) -> f32 {
  let p = uniforms.phase;
  let blend = 0.5;
  let hg_blend = hg(a, p.x) * (1.0 - blend) + hg(a, -p.y) * blend;
  return p.z + hg_blend * p.w;
}

fn sample_density(p : vec3f) -> f32 {
  let planet = uniforms.planet_rte.xyz;
  let r_in = uniforms.shell.x;
  let r_out = uniforms.shell.y;
  let rel = p - planet;
  let r = length(rel);
  if (r < r_in || r > r_out) {
    return 0.0;
  }
  let ht = saturate((r - r_in) / max(r_out - r_in, 1.0));
  let vert = smoothstep(0.0, 0.18, ht) * (1.0 - smoothstep(0.62, 1.0, ht));
  let n = rel / max(r, 1.0);
  let lon = atan2(n.y, n.x);
  let lat = asin(clamp(n.z, -1.0, 1.0));
  let scale = max(uniforms.wind.z, 0.25);
  var uv = vec2f(lon * 0.15915494 + 0.5, lat * 0.31830989 + 0.5);
  uv = vec2f(uv.x * scale, uv.y * scale * 0.5) + vec2f(uniforms.params.w * uniforms.wind.x, 0.0);
  let cover = textureSampleLevel(noise_tex, noise_samp, uv, 0.0).r;
  let cover2 = textureSampleLevel(noise_tex, noise_samp, uv * 3.17 + vec2f(0.21, 0.13), 0.0).r;
  let mixed = cover * mix(1.0, cover2, 0.5);
  let gap = max(1.0 - uniforms.density.x, 0.05);
  let d0 = saturate((mixed - uniforms.density.x) / gap);
  return d0 * d0 * uniforms.density.y * vert;
}

fn lightmarch(p : vec3f, sun : vec3f, planet : vec3f, r_in : f32, r_out : f32, nlight : i32) -> f32 {
  let dark = uniforms.params.z;
  let pl = ray_sphere(p, sun, planet, uniforms.planet_rte.w);
  if (pl.y >= 0.0 && pl.x > 0.0) {
    return dark;
  }
  let hit = ray_sphere(p, sun, planet, r_out);
  var dst = max(hit.y, 0.0);
  let inner = ray_sphere(p, sun, planet, r_in);
  if (inner.x > 0.0) {
    dst = min(dst, inner.x);
  }
  let steps = max(nlight, 1);
  let step = dst / f32(steps);
  var od = 0.0;
  var pos = p;
  for (var i = 0; i < 6; i++) {
    if (i >= steps) {
      break;
    }
    pos += sun * step;
    od += sample_density(pos) * step;
  }
  let tr = exp(-od * uniforms.density.w);
  return dark + tr * (1.0 - dark);
}

fn shell_slab(dir : vec3f, planet : vec3f, r_in : f32, r_out : f32) -> vec2f {
  let outer = ray_sphere(vec3f(0.0), dir, planet, r_out);
  if (outer.y < 0.0) {
    return vec2f(1.0, 0.0);
  }
  let inner = ray_sphere(vec3f(0.0), dir, planet, r_in);
  let cam_r = length(planet);
  var t0 = max(outer.x, 0.0);
  var t1 = outer.y;
  if (cam_r < r_in) {
    if (inner.y < 0.0) {
      return vec2f(1.0, 0.0);
    }
    t0 = max(inner.y, 0.0);
    t1 = outer.y;
  } else if (cam_r < r_out) {
    t0 = 0.0;
    t1 = outer.y;
    if (inner.y >= 0.0 && inner.x > 0.0) {
      t1 = min(t1, inner.x);
    }
  } else {
    t0 = max(outer.x, 0.0);
    t1 = outer.y;
    if (inner.y >= 0.0 && inner.x > t0) {
      t1 = min(t1, inner.x);
    }
  }
  return vec2f(t0, t1);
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
  out.ndc = pos;
  return out;
}

@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4f {
  let clip = vec4f(in.ndc, 1.0, 1.0);
  let wpos = uniforms.inv_vp * clip;
  var rd = wpos.xyz;
  if (abs(wpos.w) > 1e-8) {
    rd = wpos.xyz / wpos.w;
  }
  rd = normalize(rd);

  let planet = uniforms.planet_rte.xyz;
  let r_in = uniforms.shell.x;
  let r_out = uniforms.shell.y;
  let slab = shell_slab(rd, planet, r_in, r_out);
  var t0 = slab.x;
  var t1 = slab.y;
  if (t1 <= t0 + 1.0) {
    return vec4f(0.0);
  }

  let px = vec2i(i32(in.position.x), i32(in.position.y));
  let depth = textureLoad(depth_tex, px, 0);
  if (depth < 0.999) {
    let dclip = vec4f(in.ndc, depth, 1.0);
    let dw = uniforms.inv_vp * dclip;
    var dpos = dw.xyz;
    if (abs(dw.w) > 1e-8) {
      dpos = dw.xyz / dw.w;
    }
    t1 = min(t1, length(dpos));
  }
  if (t1 <= t0 + 1.0) {
    return vec4f(0.0);
  }

  let nview = i32(uniforms.params.x);
  let nlight = i32(uniforms.params.y);
  let step = (t1 - t0) / f32(max(nview, 1));
  t0 += ign(in.position.xy) * step;

  let sun = normalize(uniforms.sun_dir.xyz);
  let mu = clamp(dot(rd, sun), -1.0, 1.0);
  let phase_v = phase_fn(mu);

  var transmittance = 1.0;
  var light_energy = 0.0;
  var t = t0;
  for (var i = 0; i < 24; i++) {
    if (i >= nview || t >= t1 || transmittance < 0.1) {
      break;
    }
    let p = rd * t;
    let dens = sample_density(p);
    if (dens > 0.0) {
      let lt = lightmarch(p, sun, planet, r_in, r_out, nlight);
      let od = dens * step * uniforms.density.z;
      let t_next = transmittance * exp(-od);
      // (T - T_next) is the absorbed fraction; dens*step in meters blows out to white from orbit.
      light_energy += (transmittance - t_next) * lt * phase_v;
      transmittance = t_next;
    }
    t += step;
  }

  let cloud_col = min(vec3f(0.92, 0.95, 1.0) * light_energy, vec3f(1.0));
  return vec4f(cloud_col, saturate(1.0 - transmittance));
}
)";

// OBB corner edge pairs (line list).
constexpr int c_obb_edge_pairs[24] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7};

// Ghost Earth while Lock tile set is enabled (very transparent).
constexpr float  c_lock_earth_alpha    = 0.08f;
constexpr float  c_pick_marker_alpha   = 0.45f;
constexpr float  c_pick_marker_r       = 0.95f;
constexpr float  c_pick_marker_g       = 0.82f;
constexpr float  c_pick_marker_b       = 0.12f;
constexpr double c_pick_marker_px      = 7.0;
constexpr int    c_earth_sphere_slices = 64;
constexpr int    c_earth_sphere_stacks = 32;

void build_unit_sphere_mesh_(int slices, int stacks, std::vector<Obb_vertex>& verts, std::vector<std::uint32_t>& indices)
{
  verts.clear();
  indices.clear();
  if (slices < 3)
    slices = 3;
  if (stacks < 2)
    stacks = 2;

  verts.reserve(static_cast<std::size_t>((stacks + 1) * (slices + 1)));
  for (int i = 0; i <= stacks; ++i)
  {
    const double v       = static_cast<double>(i) / static_cast<double>(stacks);
    const double lat     = geo::c_pi * (0.5 - v); // +pi/2 .. -pi/2
    const double cos_lat = std::cos(lat);
    const double sin_lat = std::sin(lat);
    for (int j = 0; j <= slices; ++j)
    {
      const double u   = static_cast<double>(j) / static_cast<double>(slices);
      const double lon = geo::c_two_pi * u - geo::c_pi;
      Obb_vertex   p{};
      p.px = static_cast<float>(cos_lat * std::cos(lon));
      p.py = static_cast<float>(cos_lat * std::sin(lon));
      p.pz = static_cast<float>(sin_lat);
      verts.push_back(p);
    }
  }

  indices.reserve(static_cast<std::size_t>(stacks * slices * 6));
  for (int i = 0; i < stacks; ++i)
  {
    for (int j = 0; j < slices; ++j)
    {
      const std::uint32_t i0 = static_cast<std::uint32_t>(i * (slices + 1) + j);
      const std::uint32_t i1 = i0 + 1;
      const std::uint32_t i2 = i0 + static_cast<std::uint32_t>(slices + 1);
      const std::uint32_t i3 = i2 + 1;
      indices.push_back(i0);
      indices.push_back(i2);
      indices.push_back(i1);
      indices.push_back(i1);
      indices.push_back(i2);
      indices.push_back(i3);
    }
  }
}

WGPUShaderModule create_shader_module_(WGPUDevice device, const char* code)
{
  WGPUShaderSourceWGSL wgsl       = {};
  wgsl.chain.sType                = WGPUSType_ShaderSourceWGSL;
  wgsl.code                       = {code, WGPU_STRLEN};
  WGPUShaderModuleDescriptor desc = {};
  desc.nextInChain                = &wgsl.chain;
  return wgpuDeviceCreateShaderModule(device, &desc);
}

void fill_mvp_(float* dst, const glm::dmat4& mvp)
{
  const glm::mat4 f = glm::mat4(mvp);
  std::memcpy(dst, &f[0][0], sizeof(float) * 16);
}

std::uint32_t hash_u32_(std::uint32_t x, std::uint32_t y)
{
  std::uint32_t h = x * 374761393u + y * 668265263u;
  h               = (h ^ (h >> 13u)) * 1274126177u;
  return h;
}

float hash_wrap_(int x, int y, int period)
{
  int px = x % period;
  int py = y % period;
  if (px < 0)
    px += period;
  if (py < 0)
    py += period;
  const std::uint32_t h = hash_u32_(static_cast<std::uint32_t>(px), static_cast<std::uint32_t>(py));
  return static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x00FFFFFFu);
}

float fade01_(float t) { return t * t * (3.0f - 2.0f * t); }

float value_noise_(float x, float y, int period)
{
  const int   x0 = static_cast<int>(std::floor(x));
  const int   y0 = static_cast<int>(std::floor(y));
  const float tx = fade01_(x - static_cast<float>(x0));
  const float ty = fade01_(y - static_cast<float>(y0));
  const float a  = hash_wrap_(x0, y0, period);
  const float b  = hash_wrap_(x0 + 1, y0, period);
  const float c  = hash_wrap_(x0, y0 + 1, period);
  const float d  = hash_wrap_(x0 + 1, y0 + 1, period);
  const float u  = a + (b - a) * tx;
  const float v  = c + (d - c) * tx;
  return u + (v - u) * ty;
}

float worley_wrap_(float u, float v, int cells)
{
  const float gx   = u * static_cast<float>(cells);
  const float gy   = v * static_cast<float>(cells);
  const int   ix   = static_cast<int>(std::floor(gx));
  const int   iy   = static_cast<int>(std::floor(gy));
  float       best = 8.0f;
  for (int oy = -1; oy <= 1; ++oy)
  {
    for (int ox = -1; ox <= 1; ++ox)
    {
      const int   cx = ix + ox;
      const int   cy = iy + oy;
      const float fx = hash_wrap_(cx, cy, cells);
      const float fy = hash_wrap_(cx + 19, cy + 47, cells);
      const float dx = gx - (static_cast<float>(cx) + fx);
      const float dy = gy - (static_cast<float>(cy) + fy);
      const float d  = dx * dx + dy * dy;
      if (d < best)
        best = d;
    }
  }
  return std::sqrt(best);
}

void fill_cloud_noise_(std::vector<std::uint8_t>& out, int n)
{
  out.resize(static_cast<std::size_t>(n) * static_cast<std::size_t>(n));
  const float inv = 1.0f / static_cast<float>(n);
  for (int y = 0; y < n; ++y)
  {
    for (int x = 0; x < n; ++x)
    {
      const float uu     = (static_cast<float>(x) + 0.5f) * inv;
      const float vv     = (static_cast<float>(y) + 0.5f) * inv;
      float       vn     = 0.0f;
      float       amp    = 0.5f;
      int         period = 4;
      float       freq   = 4.0f;
      for (int o = 0; o < 5; ++o)
      {
        vn += amp * value_noise_(uu * freq, vv * freq, period);
        amp *= 0.5f;
        freq *= 2.0f;
        period *= 2;
      }
      const float w                            = worley_wrap_(uu, vv, 8);
      const float c                            = std::clamp(vn * 0.55f + (1.0f - std::min(w, 1.0f)) * 0.45f, 0.0f, 1.0f);
      out[static_cast<std::size_t>(y * n + x)] = static_cast<std::uint8_t>(c * 255.0f + 0.5f);
    }
  }
}

WGPUTexture create_cloud_noise_texture_(WGPUDevice device, WGPUQueue queue)
{
  std::vector<std::uint8_t> pixels;
  fill_cloud_noise_(pixels, c_cloud_noise_n);

  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {static_cast<std::uint32_t>(c_cloud_noise_n), static_cast<std::uint32_t>(c_cloud_noise_n), 1};
  td.format                = WGPUTextureFormat_R8Unorm;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  WGPUTexture tex          = wgpuDeviceCreateTexture(device, &td);
  if (!tex)
    return nullptr;

  WGPUTexelCopyTextureInfo dst     = {};
  dst.texture                      = tex;
  dst.aspect                       = WGPUTextureAspect_All;
  WGPUTexelCopyBufferLayout layout = {};
  layout.bytesPerRow               = static_cast<std::uint32_t>(c_cloud_noise_n);
  layout.rowsPerImage              = static_cast<std::uint32_t>(c_cloud_noise_n);
  WGPUExtent3D extent = {static_cast<std::uint32_t>(c_cloud_noise_n), static_cast<std::uint32_t>(c_cloud_noise_n), 1};
  wgpuQueueWriteTexture(queue, &dst, pixels.data(), pixels.size(), &layout, &extent);
  return tex;
}

// Offset 0: sun at the camera's ECEF longitude (lights the hemisphere you look at).
glm::dvec3 sun_dir_ecef_(float offset_deg, const glm::dvec3& eye)
{
  const double xy     = std::hypot(eye.x, eye.y);
  double       cam_az = 0.0;
  if (xy < 1e-8)
    cam_az = 0.0;
  else
    cam_az = std::atan2(eye.y, eye.x);
  const double a = cam_az + static_cast<double>(offset_deg) * geo::c_deg_to_rad;
  // Rotate about Earth's axis; slight +Z so polar regions keep some light.
  return glm::normalize(glm::dvec3(std::cos(a), std::sin(a), 0.35));
}

Sky_theme_params sky_theme_at_(int i)
{
  static const Sky_theme_params c_themes[c_sky_theme_count] = {
      {{0.004f, 0.006f, 0.018f}, {0.012f, 0.016f, 0.040f}, {0.002f, 0.002f, 0.006f}, 1.00f, 0.35f, 0.9996f},
      {{0.018f, 0.028f, 0.080f}, {0.050f, 0.055f, 0.110f}, {0.010f, 0.014f, 0.028f}, 0.55f, 0.22f, 0.9994f},
      {{0.120f, 0.055f, 0.220f}, {0.820f, 0.320f, 0.110f}, {0.090f, 0.040f, 0.035f}, 0.08f, 1.10f, 0.9990f},
      {{0.220f, 0.430f, 0.860f}, {0.620f, 0.760f, 0.920f}, {0.320f, 0.400f, 0.480f}, 0.00f, 0.55f, 0.9992f},
  };
  if (i < 0 || i >= c_sky_theme_count)
    return c_themes[static_cast<int>(Sky_theme::Day)];
  else
    return c_themes[i];
}

Sky_theme_params mix_sky_theme_(const Sky_theme_params& a, const Sky_theme_params& b, float t)
{
  Sky_theme_params o{};
  o.zenith      = glm::mix(a.zenith, b.zenith, t);
  o.horizon     = glm::mix(a.horizon, b.horizon, t);
  o.ground      = glm::mix(a.ground, b.ground, t);
  o.star_amount = glm::mix(a.star_amount, b.star_amount, t);
  o.sun_bloom   = glm::mix(a.sun_bloom, b.sun_bloom, t);
  o.sun_cos     = glm::mix(a.sun_cos, b.sun_cos, t);
  return o;
}

int clamp_sky_theme_(int theme)
{
  if (theme < 0)
    return 0;
  else if (theme >= c_sky_theme_count)
    return c_sky_theme_count - 1;
  else
    return theme;
}

// Stars once the camera leaves the Karman shell (fade 80-100 km).
constexpr double c_sky_atm_alt_m   = c_sky_star_fade_start_m;
constexpr double c_sky_space_alt_m = c_karman_line_m;

const Sky_theme_params c_sky_space_params{
    {0.002f, 0.003f, 0.010f}, {0.006f, 0.008f, 0.020f}, {0.001f, 0.001f, 0.004f}, 1.00f, 0.16f, 0.9997f};

float sky_space_factor_(double alt_m)
{
  const double a = std::max(alt_m, 1.0);
  if (a <= c_sky_atm_alt_m)
    return 0.0f;
  else if (a >= c_sky_space_alt_m)
    return 1.0f;
  const float u = static_cast<float>((a - c_sky_atm_alt_m) / (c_sky_space_alt_m - c_sky_atm_alt_m));
  return u * u * (3.0f - 2.0f * u);
}

bool read_file_bytes_(const std::filesystem::path& path, std::vector<std::uint8_t>& out)
{
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return false;
  in.seekg(0, std::ios::end);
  const std::streamoff n = in.tellg();
  if (n <= 0)
    return false;
  out.resize(static_cast<std::size_t>(n));
  in.seekg(0, std::ios::beg);
  in.read(reinterpret_cast<char*>(out.data()), n);
  if (in.gcount() != n)
    return false;
  else
    return true;
}

const char* c_starmap_faces[6] = {"posx.jpg", "negx.jpg", "posy.jpg", "negy.jpg", "posz.jpg", "negz.jpg"};

bool load_starmap_faces_(tiles::Image_rgba faces[6])
{
  std::vector<std::filesystem::path> dirs;
#ifdef __EMSCRIPTEN__
  dirs.emplace_back("/starmap");
#else
  dirs.emplace_back("starmap");
  dirs.emplace_back(std::filesystem::path("data") / "starmap");
#ifdef EMGUI_DATA_DIR
  dirs.emplace_back(std::filesystem::path(EMGUI_DATA_DIR) / "starmap");
#endif
  dirs.emplace_back(std::filesystem::path("..") / "data" / "starmap");
  dirs.emplace_back(std::filesystem::path("..") / ".." / "data" / "starmap");
#endif
  for (const std::filesystem::path& dir : dirs)
  {
    bool              ok = true;
    tiles::Image_rgba loaded[6];
    for (int i = 0; i < 6; ++i)
    {
      std::vector<std::uint8_t> bytes;
      if (!read_file_bytes_(dir / c_starmap_faces[i], bytes))
      {
        ok = false;
        break;
      }
      std::string err;
      if (!tiles::decode_image_rgba(bytes.data(), bytes.size(), loaded[i], err) || loaded[i].width < 1 ||
          loaded[i].height != loaded[i].width)
      {
        ok = false;
        break;
      }
      if (i > 0 && (loaded[i].width != loaded[0].width || loaded[i].height != loaded[0].height))
      {
        ok = false;
        break;
      }
    }
    if (!ok)
      continue;
    for (int i = 0; i < 6; ++i)
      faces[i] = std::move(loaded[i]);
    return true;
  }
  return false;
}

WGPUTexture create_starmap_cube_(WGPUDevice device, WGPUQueue queue, WGPUTextureFormat format, const tiles::Image_rgba faces[6])
{
  const std::uint32_t   w  = static_cast<std::uint32_t>(faces[0].width);
  const std::uint32_t   h  = static_cast<std::uint32_t>(faces[0].height);
  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {w, h, 6};
  td.format                = format;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  WGPUTexture tex          = wgpuDeviceCreateTexture(device, &td);
  if (!tex)
    return nullptr;

  for (std::uint32_t layer = 0; layer < 6; ++layer)
  {
    WGPUTexelCopyTextureInfo dst     = {};
    dst.texture                      = tex;
    dst.aspect                       = WGPUTextureAspect_All;
    dst.origin.z                     = layer;
    WGPUTexelCopyBufferLayout layout = {};
    layout.bytesPerRow               = w * 4;
    layout.rowsPerImage              = h;
    WGPUExtent3D extent              = {w, h, 1};
    wgpuQueueWriteTexture(queue, &dst, faces[layer].rgba.data(), static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u,
                          &layout, &extent);
  }
  return tex;
}

WGPUTexture create_black_cube_(WGPUDevice device, WGPUQueue queue, WGPUTextureFormat format)
{
  tiles::Image_rgba faces[6];
  for (int i = 0; i < 6; ++i)
  {
    faces[i].width  = 1;
    faces[i].height = 1;
    faces[i].rgba   = {0, 0, 0, 255};
  }
  return create_starmap_cube_(device, queue, format, faces);
}

// Buffer/texture creates and uploads stay on the render thread. Cap rebuild_tile_ plus
// pending mesh/stitch GPU writes so a pan/zoom cannot stall a frame (`m_max_gpu_uploads_per_frame`).

std::uint64_t mix_u64_(std::uint64_t h, std::uint64_t v)
{
  h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
  return h;
}

geo::Tile_id same_z_neighbor_(const geo::Tile_id& id, int dx, int dy)
{
  const int n = geo::tile_count_at_level(id.z);
  const int y = id.y + dy;
  if (y < 0 || y >= n)
    return geo::Tile_id{-1, 0, 0};

  int x = id.x + dx;
  if (x < 0)
    x += n;
  else if (x >= n)
    x -= n;
  return geo::Tile_id{id.z, y, x};
}

void append_adjacent_visible_(const geo::Tile_id& id, const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& vis,
                              const std::unordered_map<geo::Tile_id, std::vector<geo::Tile_id>, geo::Tile_id_hash>& under,
                              std::vector<geo::Tile_id>&                                                            out)
{
  static const int c_dx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
  static const int c_dy[8] = {0, 0, -1, 1, -1, 1, -1, 1};

  for (int d = 0; d < 8; ++d)
  {
    const geo::Tile_id cand = same_z_neighbor_(id, c_dx[d], c_dy[d]);
    if (cand.z < 0)
      continue;

    if (vis.find(cand) == vis.end())
    {
      auto uit = under.find(cand);
      if (uit != under.end())
      {
        for (const geo::Tile_id& desc : uit->second)
        {
          if (tiles::tile_contact(id, desc).valid)
            out.push_back(desc);
        }
      }
      else
      {
        geo::Tile_id a = cand;
        while (a.z > 0)
        {
          a = geo::parent_tile(a);
          if (vis.find(a) != vis.end())
          {
            out.push_back(a);
            break;
          }
        }
      }
    }
    else
      out.push_back(cand);
  }
}

bool is_strict_descendant_(const geo::Tile_id& desc, const geo::Tile_id& anc)
{
  if (desc.z <= anc.z)
    return false;

  geo::Tile_id a = desc;
  while (a.z > anc.z)
    a = geo::parent_tile(a);
  return a == anc;
}

// True when `desc` tiles include a complete child quadtree for `root` (four children, or
// grandchildren that merge to the same cover). Partial leftover children must not hide `root`.
bool descendants_cover_tile_(const geo::Tile_id& root, const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& desc)
{
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> layer;
  int                                                 max_z = root.z;
  for (const geo::Tile_id& d : desc)
  {
    if (is_strict_descendant_(d, root))
    {
      layer.insert(d);
      max_z = std::max(max_z, d.z);
    }
  }

  if (layer.empty())
    return false;

  if (layer.find(root) != layer.end())
    return true;

  for (int z = max_z; z > root.z; --z)
  {
    std::unordered_set<geo::Tile_id, geo::Tile_id_hash> parents;
    for (const geo::Tile_id& t : layer)
    {
      if (t.z == z)
        parents.insert(geo::parent_tile(t));
    }

    for (const geo::Tile_id& par : parents)
    {
      const geo::Tile_id ch[4] = {
          {par.z + 1, par.y * 2, par.x * 2},
          {par.z + 1, par.y * 2, par.x * 2 + 1},
          {par.z + 1, par.y * 2 + 1, par.x * 2},
          {par.z + 1, par.y * 2 + 1, par.x * 2 + 1},
      };
      if (layer.find(ch[0]) != layer.end() && layer.find(ch[1]) != layer.end() && layer.find(ch[2]) != layer.end() &&
          layer.find(ch[3]) != layer.end())
        layer.insert(par);
    }
  }

  return layer.find(root) != layer.end();
}

void collect_ready_descendants_(const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& selected_set,
                                const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& unready_selected,
                                const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& gpu_ready,
                                std::vector<geo::Tile_id>&                                 descendants,
                                std::unordered_set<geo::Tile_id, geo::Tile_id_hash>&       covered_selected)
{
  std::vector<geo::Tile_id> cands;
  cands.reserve(gpu_ready.size());
  for (const geo::Tile_id& r : gpu_ready)
  {
    geo::Tile_id a = r;
    while (a.z > 0)
    {
      a = geo::parent_tile(a);
      if (unready_selected.find(a) != unready_selected.end())
      {
        cands.push_back(r);
        break;
      }
      else if (selected_set.find(a) != selected_set.end())
        break;
    }
  }

  std::sort(cands.begin(), cands.end(),
            [](const geo::Tile_id& a, const geo::Tile_id& b)
            {
              if (a.z != b.z)
                return a.z < b.z;
              if (a.y != b.y)
                return a.y < b.y;
              return a.x < b.x;
            });

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> keep;
  descendants.clear();
  descendants.reserve(cands.size());
  for (const geo::Tile_id& cand : cands)
  {
    geo::Tile_id a       = cand;
    bool         covered = false;
    while (a.z > 0)
    {
      a = geo::parent_tile(a);
      if (keep.find(a) != keep.end())
      {
        covered = true;
        break;
      }
    }

    if (!covered)
    {
      keep.insert(cand);
      descendants.push_back(cand);
    }
    else
      continue;
  }

  covered_selected.clear();
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> desc_set(descendants.begin(), descendants.end());
  for (const geo::Tile_id& id : unready_selected)
  {
    if (descendants_cover_tile_(id, desc_set))
      covered_selected.insert(id);
  }
}

std::filesystem::path find_osm_buildings_meshes_()
{
  std::vector<std::filesystem::path> candidates;
#ifdef __EMSCRIPTEN__
  candidates.emplace_back("/osm_buildings/meshes.bin");
#else
  candidates.emplace_back(std::filesystem::path("osm_buildings") / "meshes.bin");
  candidates.emplace_back(std::filesystem::path("data") / "osm_buildings" / "meshes.bin");
#ifdef EMGUI_DATA_DIR
  candidates.emplace_back(std::filesystem::path(EMGUI_DATA_DIR) / "osm_buildings" / "meshes.bin");
#endif
  candidates.emplace_back(std::filesystem::path("..") / "data" / "osm_buildings" / "meshes.bin");
  candidates.emplace_back(std::filesystem::path("..") / ".." / "data" / "osm_buildings" / "meshes.bin");
#endif
  for (const std::filesystem::path& p : candidates)
  {
    std::error_code ec;
    if (std::filesystem::is_regular_file(p, ec))
      return p;
  }
  return {};
}
} // namespace

std::vector<geo::Tile_id> gpu_draw_ids(const std::vector<geo::Tile_id>&                           selected,
                                       const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& gpu_ready)
{
  return gpu_draw_ids(selected, gpu_ready, gpu_ready);
}

std::vector<geo::Tile_id> gpu_draw_ids(const std::vector<geo::Tile_id>&                           selected,
                                       const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& gpu_ready,
                                       const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& gpu_exact)
{
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> selected_set(selected.begin(), selected.end());
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> unready_selected;
  unready_selected.reserve(selected.size());
  for (const geo::Tile_id& id : selected)
  {
    if (gpu_exact.find(id) == gpu_exact.end())
      unready_selected.insert(id);
  }

  std::vector<geo::Tile_id>                           descendants;
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> covered_by_desc;
  collect_ready_descendants_(selected_set, unready_selected, gpu_exact, descendants, covered_by_desc);

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> fallback;
  for (const geo::Tile_id& id : selected)
  {
    if (gpu_ready.find(id) != gpu_ready.end())
      continue;
    else if (covered_by_desc.find(id) != covered_by_desc.end())
      continue;
    else
    {
      geo::Tile_id a = id;
      while (a.z > 0)
      {
        a = geo::parent_tile(a);
        if (gpu_ready.find(a) != gpu_ready.end())
        {
          fallback.insert(a);
          break;
        }
      }
    }
  }

  std::vector<geo::Tile_id> out;
  out.reserve(selected.size() + descendants.size());
  for (const geo::Tile_id& id : selected)
  {
    if (gpu_ready.find(id) == gpu_ready.end())
      continue;
    else if (gpu_exact.find(id) == gpu_exact.end() && covered_by_desc.find(id) != covered_by_desc.end())
      continue;
    else
    {
      geo::Tile_id a       = id;
      bool         covered = false;
      while (a.z > 0)
      {
        a = geo::parent_tile(a);
        if (fallback.find(a) != fallback.end())
        {
          covered = true;
          break;
        }
      }
      if (covered)
        continue;
      else
        out.push_back(id);
    }
  }

  for (const geo::Tile_id& a : fallback)
    out.push_back(a);

  for (const geo::Tile_id& d : descendants)
    out.push_back(d);

  return out;
}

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

  if (!create_pipeline_(error) || !create_obb_debug_pipelines_(error) || !create_earth_sphere_pipeline_(error) ||
      !create_sky_pipeline_(error) || !create_atm_pipeline_(error) || !create_cloud_pipeline_(error))
  {
    shutdown();
    return false;
  }

  m_placeholder_tex  = create_placeholder_texture_();
  m_placeholder_view = wgpuTextureCreateView(m_placeholder_tex, nullptr);
  if (!m_placeholder_tex || !m_placeholder_view)
    return false;

  const std::filesystem::path meshes = find_osm_buildings_meshes_();
  if (!meshes.empty())
  {
    std::string osm_err;
    if (!m_osm_buildings.load(meshes.string(), osm_err))
      std::fprintf(stderr, "OSM buildings load failed: %s\n", osm_err.c_str());
    else if (!m_osm_buildings.gpu_init(m_device, m_queue, m_surface_format, osm_err))
      std::fprintf(stderr, "OSM buildings GPU init failed: %s\n", osm_err.c_str());
    else
      std::fprintf(stderr, "Loaded OSM buildings: %s (%zu landmarks)\n", meshes.string().c_str(),
                   m_osm_buildings.landmarks().size());
  }
  else
    std::fprintf(stderr, "OSM buildings meshes.bin not found (experimental feature inactive)\n");

  return true;
}

void Globe_renderer::clear_tiles()
{
  for (auto& kv : m_gpu_tiles)
    release_gpu_tile_(kv.second);

  m_gpu_tiles.clear();
  m_visible.clear();
  m_draw.clear();
  m_pending_meshes.clear();
  m_pending_stitches.clear();
  unpin_obb_elev_pins_();
  set_unmeshed_obb_height_pad(false, nullptr);
  m_imagery.clear();
  m_stats = {};
}

void Globe_renderer::clear_cache()
{
  clear_tiles();
  m_imagery.clear_disk();
}

void Globe_renderer::set_max_gpu_uploads_per_frame(int n)
{
  if (n < c_min_gpu_uploads_per_frame)
    n = c_min_gpu_uploads_per_frame;
  else if (n > c_max_gpu_uploads_per_frame)
    n = c_max_gpu_uploads_per_frame;
  m_max_gpu_uploads_per_frame = n;
}

void Globe_renderer::set_sky_theme_a(int theme) { m_sky_theme_a = clamp_sky_theme_(theme); }

void Globe_renderer::set_sky_theme_b(int theme) { m_sky_theme_b = clamp_sky_theme_(theme); }

void Globe_renderer::set_sky_blend(float t)
{
  if (t < 0.0f)
    m_sky_blend = 0.0f;
  else if (t > 1.0f)
    m_sky_blend = 1.0f;
  else
    m_sky_blend = t;
}

const char* Globe_renderer::sky_theme_name(int theme)
{
  static const char* c_names[c_sky_theme_count] = {"Space", "Night", "Dusk", "Day"};
  if (theme < 0 || theme >= c_sky_theme_count)
    return "";
  else
    return c_names[theme];
}

float Globe_renderer::sky_space_factor(double alt_m) { return sky_space_factor_(alt_m); }

float Globe_renderer::sky_starmap_factor(double alt_m) { return sky_space_factor_(alt_m); }

bool Globe_renderer::camera_inside_atmosphere(double alt_m) { return alt_m < c_karman_line_m; }

WGPUTextureFormat Globe_renderer::depth_attachment_format() { return c_globe_depth_format; }

void Globe_renderer::set_cloud_base_m(float m)
{
  if (m < 200.0f)
    m_cloud_base_m = 200.0f;
  else if (m > 20000.0f)
    m_cloud_base_m = 20000.0f;
  else
    m_cloud_base_m = m;
  if (m_cloud_top_m < m_cloud_base_m + 200.0f)
    m_cloud_top_m = m_cloud_base_m + 200.0f;
}

void Globe_renderer::set_cloud_top_m(float m)
{
  const float lo = m_cloud_base_m + 200.0f;
  if (m < lo)
    m_cloud_top_m = lo;
  else if (m > 25000.0f)
    m_cloud_top_m = 25000.0f;
  else
    m_cloud_top_m = m;
}

void Globe_renderer::set_cloud_coverage(float t)
{
  if (t < 0.0f)
    m_cloud_coverage = 0.0f;
  else if (t > 0.95f)
    m_cloud_coverage = 0.95f;
  else
    m_cloud_coverage = t;
}

void Globe_renderer::set_cloud_density(float m)
{
  if (m < 0.0f)
    m_cloud_density = 0.0f;
  else if (m > 4.0f)
    m_cloud_density = 4.0f;
  else
    m_cloud_density = m;
}

void Globe_renderer::set_cloud_view_steps(int n)
{
  if (n < 4)
    m_cloud_view_steps = 4;
  else if (n > c_cloud_max_view_steps)
    m_cloud_view_steps = c_cloud_max_view_steps;
  else
    m_cloud_view_steps = n;
}

void Globe_renderer::set_cloud_light_steps(int n)
{
  if (n < 1)
    m_cloud_light_steps = 1;
  else if (n > c_cloud_max_light_steps)
    m_cloud_light_steps = c_cloud_max_light_steps;
  else
    m_cloud_light_steps = n;
}

void Globe_renderer::set_cloud_wind(float w)
{
  if (w < 0.0f)
    m_cloud_wind = 0.0f;
  else if (w > 2.0f)
    m_cloud_wind = 2.0f;
  else
    m_cloud_wind = w;
}

void Globe_renderer::set_cloud_scale(float s)
{
  if (s < 1.0f)
    m_cloud_scale = 1.0f;
  else if (s > 32.0f)
    m_cloud_scale = 32.0f;
  else
    m_cloud_scale = s;
}

void Globe_renderer::set_basemap(int index)
{
  if (index == m_imagery.basemap_index())
    return;
  m_imagery.set_basemap(index); // drops cached Imagery entries for the old provider
  clear_tiles();                // GPU textures/meshes also key off the old provider's pixels
}

void Globe_renderer::set_lock_tile_set(bool locked)
{
  if (locked && !m_lock_tile_set)
    m_pending_frustum_capture = true;

  if (!locked)
  {
    m_draw_lock_frustum       = false;
    m_pending_frustum_capture = false;
  }

  m_lock_tile_set = locked;
}

void Globe_renderer::update(const camera::Globe_camera& cam)
{
  m_imagery.poll();

  set_unmeshed_obb_height_pad(m_apply_elevation, &m_imagery);
  begin_unmeshed_obb_height_frame();
  if (m_apply_elevation)
    prefetch_obb_elevation_atlas_(cam);
  else
    m_obb_atlas_ids.clear();

  if (!m_lock_tile_set)
  {
    const float      aspect = (m_viewport_h > 0) ? static_cast<float>(m_viewport_w) / static_cast<float>(m_viewport_h) : 1.0f;
    const glm::dmat4 view_proj = cam.projection_matrix(aspect) * cam.view_matrix();

    Tile_select_params params{};
    params.cam        = &cam;
    params.view_proj  = view_proj;
    params.viewport_w = m_viewport_w;
    params.viewport_h = m_viewport_h;
    params.min_z      = m_min_z;
    // Cap to the current basemap's native max zoom too: beyond that there is no coverage
    // (404 or Esri's no-data JPEG) and the cache falls back to ancestors.
    const tiles::Basemap_def* basemap = m_imagery.current_basemap();
    params.max_z                      = basemap ? std::min(m_max_z, basemap->max_z) : m_max_z;
    params.maximum_sse                = 1.0; // 1 screen px per texel at lod_multiplier 1
    params.lod_multiplier             = static_cast<double>(m_lod_multiplier);
    params.max_tiles                  = 1024;

    Tile_selector_stats sel_stats{};
    m_visible              = select_tiles(params, &sel_stats);
    m_stats.lod_level_min  = sel_stats.selected_level_min;
    m_stats.lod_level_max  = sel_stats.selected_level_max;
    m_stats.tiles_visible  = static_cast<int>(m_visible.size());
    m_stats.culled_horizon = sel_stats.culled_horizon;
    m_stats.culled_frustum = sel_stats.culled_frustum;
  }
  else
  {
    m_stats.tiles_visible = static_cast<int>(m_visible.size());
  }

  int                       loading = 0;
  int                       ready   = 0;
  int                       mesh_lo = 99;
  int                       mesh_hi = 0;
  std::vector<geo::Tile_id> rebuild_missing;
  std::vector<geo::Tile_id> rebuild_upgrade;

  for (const geo::Tile_id& id : m_visible)
  {
    tiles::Tile_key           img_key{tiles::Tile_layer::Imagery, id};
    tiles::Tile_render_source src = m_imagery.find_render_source(img_key);

    tiles::Tile_key elev_key{tiles::Tile_layer::Elevation, tiles::elevation_request_id(id, m_elevation_lod_multiplier)};
    tiles::Tile_render_source elev_src{};
    if (m_apply_elevation)
      elev_src = m_imagery.find_render_source(elev_key);
    const int want_mesh_res = tiles::elevation_mesh_res(id, elev_key.id);
    mesh_lo                 = std::min(mesh_lo, want_mesh_res);
    mesh_hi                 = std::max(mesh_hi, want_mesh_res);

    if (src.data && !src.is_fallback)
      ++ready;
    else
      ++loading;

    auto git = m_gpu_tiles.find(id);

    // While locked, keep existing textured tiles on the GPU. Only create missing ones or
    // fill/upgrade imagery / elevation -- never replace a good draw with a placeholder.
    if (m_lock_tile_set)
    {
      bool lock_rebuild = false;
      if (git == m_gpu_tiles.end())
        lock_rebuild = true;
      else if (!git->second.has_imagery && src.data)
        lock_rebuild = true;
      else if (src.data && !src.is_fallback && !git->second.has_exact_imagery)
        lock_rebuild = true;
      else if (m_apply_elevation && elev_src.data && !elev_src.is_fallback && !git->second.has_exact_elevation)
        lock_rebuild = true;
      else if (m_apply_elevation && elev_src.data && elev_src.is_fallback && !git->second.has_elevation)
        lock_rebuild = true;
      else if (m_apply_elevation && elev_src.data && git->second.elevation_request != elev_key.id)
        lock_rebuild = true;
      else if (!m_apply_elevation && git->second.has_elevation)
        lock_rebuild = true;
      else if (git->second.mesh_res != want_mesh_res)
        lock_rebuild = true;
      if (lock_rebuild)
      {
        if (git == m_gpu_tiles.end() || !git->second.has_imagery)
          rebuild_missing.push_back(id);
        else
          rebuild_upgrade.push_back(id);
      }
      continue;
    }

    const bool want_exact = src.data && !src.is_fallback;
    const bool want_fb    = src.data && src.is_fallback;

    bool need_rebuild = (git == m_gpu_tiles.end());
    if (!need_rebuild && want_exact && !git->second.has_exact_imagery)
      need_rebuild = true;
    if (!need_rebuild && want_fb && !git->second.has_imagery)
      need_rebuild = true;
    if (!need_rebuild && want_fb && !git->second.has_exact_imagery && git->second.imagery_source != src.source_id)
      need_rebuild = true;

    if (!m_apply_elevation)
    {
      if (!need_rebuild && git->second.has_elevation)
        need_rebuild = true;
    }
    else
    {
      const bool want_exact_elev = elev_src.data && !elev_src.is_fallback;
      const bool want_fb_elev    = elev_src.data && elev_src.is_fallback;
      if (!need_rebuild && want_exact_elev && !git->second.has_exact_elevation)
        need_rebuild = true;
      if (!need_rebuild && want_fb_elev && !git->second.has_elevation)
        need_rebuild = true;
      if (!need_rebuild && want_fb_elev && !git->second.has_exact_elevation &&
          git->second.elevation_source.z < elev_src.source_id.z)
        need_rebuild = true;
      if (!need_rebuild && elev_src.data && git->second.elevation_request != elev_key.id)
        need_rebuild = true;
    }
    if (!need_rebuild && git->second.mesh_res != want_mesh_res)
      need_rebuild = true;

    if (need_rebuild)
    {
      if (git == m_gpu_tiles.end() || !git->second.has_imagery)
        rebuild_missing.push_back(id);
      else
        rebuild_upgrade.push_back(id);
    }
  }

  int budget = m_max_gpu_uploads_per_frame;
  apply_pending_meshes_(budget);
  for (const geo::Tile_id& id : rebuild_missing)
  {
    if (budget <= 0)
      break;
    if (rebuild_tile_(id))
      --budget;
  }
  for (const geo::Tile_id& id : rebuild_upgrade)
  {
    if (budget <= 0)
      break;
    if (rebuild_tile_(id))
      --budget;
  }

  m_imagery.cpu_jobs().poll();
  apply_pending_meshes_(budget);

  queue_stitch_jobs_();
  m_imagery.cpu_jobs().poll();
  apply_pending_stitches_(budget);

  build_draw_list_();
  if (!m_lock_tile_set)
    evict_invisible_();

  m_stats.tiles_loading = loading;
  m_stats.tiles_ready   = ready;
  m_stats.mesh_res_min  = (mesh_hi > 0) ? mesh_lo : 0;
  m_stats.mesh_res_max  = mesh_hi;

  compute_near_far_(cam);
  m_stats.near_m = m_near;
  m_stats.far_m  = m_far;

  sync_obb_elev_pins_();
  m_imagery.cancel_unneeded_downloads();

  const tiles::Tile_cache_stats cache = m_imagery.stats();
  m_stats.cache_capacity              = cache.capacity;
  m_stats.cache_entries               = cache.entries;
  m_stats.cache_ready                 = cache.ready;
  m_stats.cache_loading               = cache.loading;
  m_stats.cache_failed                = cache.failed;
  m_stats.cache_ready_bytes           = cache.ready_bytes;
  m_stats.store_bytes                 = cache.store_bytes;
  m_stats.store_entries               = cache.store_entries;
  m_stats.cache_imagery               = cache.imagery;
  m_stats.cache_elevation             = cache.elevation;
  m_stats.cache_imagery_frame         = cache.imagery_frame;
  m_stats.cache_elevation_frame       = cache.elevation_frame;
  m_stats.gpu_tiles                   = static_cast<int>(m_gpu_tiles.size());
}

void Globe_renderer::prefetch_obb_elevation_atlas_(const camera::Globe_camera& cam)
{
  m_obb_atlas_ids.clear();
  const geo::Geodetic g = geo::ecef_to_geodetic(cam.eye_ecef());
  constexpr int       z = 8;
  const geo::Tile_id  c = geo::lon_lat_to_tile(g.lon_rad, g.lat_rad, z);
  const int           n = geo::tile_count_at_level(z);
  for (int dy = -1; dy <= 1; ++dy)
  {
    const int y = c.y + dy;
    if (y < 0 || y >= n)
      continue;

    for (int dx = -1; dx <= 1; ++dx)
    {
      int x = c.x + dx;
      x     = ((x % n) + n) % n;
      const geo::Tile_id id{z, y, x};
      m_imagery.find_render_source({tiles::Tile_layer::Elevation, id});
      m_obb_atlas_ids.push_back(id);
    }
  }
}

void Globe_renderer::sync_obb_elev_pins_()
{
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> used;
  for (const geo::Tile_id& id : take_unmeshed_obb_elevation_ids())
    used.insert(id);
  for (const geo::Tile_id& id : m_obb_atlas_ids)
    used.insert(id);

  for (const geo::Tile_id& id : m_obb_elev_pins)
  {
    if (used.find(id) == used.end())
      m_imagery.unpin({tiles::Tile_layer::Elevation, id});
  }

  for (const geo::Tile_id& id : used)
  {
    if (m_obb_elev_pins.find(id) == m_obb_elev_pins.end())
      m_imagery.pin({tiles::Tile_layer::Elevation, id});
  }

  m_obb_elev_pins.swap(used);
}

void Globe_renderer::unpin_obb_elev_pins_()
{
  for (const geo::Tile_id& id : m_obb_elev_pins)
    m_imagery.unpin({tiles::Tile_layer::Elevation, id});
  m_obb_elev_pins.clear();
  m_obb_atlas_ids.clear();
}

// The near/far actually used for a draw call this frame: tightened to the visible tile set when
// available (set by compute_near_far_ in update()), else the camera's altitude-heuristic default.
glm::dmat4 Globe_renderer::active_projection_(const camera::Globe_camera& cam, float aspect) const
{
  const float a = aspect > 0.0f ? aspect : 1.0f;
  return cam.projection_matrix(a, m_near, m_far);
}

void Globe_renderer::compute_near_far_(const camera::Globe_camera& cam)
{
  const glm::dvec3 eye   = cam.eye_ecef();
  const glm::dvec3 delta = cam.target_ecef() - eye;
  if (glm::dot(delta, delta) < 1e-12)
  {
    const double alt = cam.range();
    m_near           = std::max(0.05, std::min(alt * 0.02, alt * 0.25));
    m_far            = std::max(m_near * 100.0, glm::length(eye) + geo::c_earth_radius * 2.0);
    return;
  }

  const glm::dvec3 forward = glm::normalize(delta);

  double min_z = std::numeric_limits<double>::max();
  double max_z = 0.0;

  auto consider = [&](const glm::dvec3& corner)
  {
    const double z = glm::dot(corner - eye, forward); // view-space depth along look direction
    if (z <= 0.0)
      return; // behind the eye; irrelevant to near/far
    min_z = std::min(min_z, z);
    max_z = std::max(max_z, z);
  };

  for (const geo::Tile_id& id : m_visible)
  {
    const Tile_obb obb    = make_tile_obb(id);
    const bool     coarse = tile_obb_is_coarse(id);
    for (const glm::dvec3& corner : obb.corners)
    {
      const double z = glm::dot(corner - eye, forward);
      if (z <= 0.0)
        continue;

      max_z = std::max(max_z, z);
      if (!coarse)
        min_z = std::min(min_z, z);
    }

    // Near plane is perpendicular to `forward`. Use the box support along that axis so a
    // tilted ridge is not clipped when only the far face has a positive corner depth.
    // Coarse ENU boxes (span > 20 deg) and boxes that contain / straddle the eye must not
    // drive near: they collapse it to centimeters and punch holes, or floor it so high
    // that every mesh is clipped.
    double box_min_z = 0.0;
    double box_max_z = 0.0;
    tile_obb_view_depth_range(obb, eye, forward, box_min_z, box_max_z);
    if (box_max_z <= 0.0)
      continue;

    max_z = std::max(max_z, box_max_z);
    if (!coarse && box_min_z > 0.0)
      min_z = std::min(min_z, box_min_z);
  }

  // Keep the frozen frustum wireframe (Lock tile set) from clipping if the camera has since
  // moved farther from the tiles it was captured against.
  if (m_draw_lock_frustum)
  {
    for (const glm::dvec3& corner : m_lock_frustum_corners)
      consider(corner);
  }

  // Ghost Earth needs the full sphere in view when Lock tile set is on (orbiting away from tiles).
  if (m_lock_tile_set)
  {
    const double R = geo::c_earth_radius;
    consider(glm::dvec3(R, 0.0, 0.0));
    consider(glm::dvec3(-R, 0.0, 0.0));
    consider(glm::dvec3(0.0, R, 0.0));
    consider(glm::dvec3(0.0, -R, 0.0));
    consider(glm::dvec3(0.0, 0.0, R));
    consider(glm::dvec3(0.0, 0.0, -R));
  }

  const double alt      = cam.range();
  const double alt_near = std::max(0.05, alt * 0.02);
  const double horizon  = std::sqrt(std::max(0.0, 2.0 * geo::c_earth_radius * alt + alt * alt));
  const double heur_far = std::max(alt_near * 100.0, glm::length(eye) + geo::c_earth_radius * 2.0);

  if (max_z <= 0.0 || min_z == std::numeric_limits<double>::max())
  {
    // Nothing usable for a tight frustum (first frame, only coarse / straddling boxes).
    m_near = std::max(0.05, std::min(alt_near, alt * 0.25));
    m_far  = heur_far;
    return;
  }

  // Cap near by 2% of altitude so a distant min_z cannot push the plane past close terrain.
  // Do not floor by altitude: ellipsoid height can exceed AGL and clip the mesh.
  m_near = std::min(std::max(0.05, min_z * 0.5), alt_near);
  m_far  = std::max(max_z * 1.5, std::max(m_near * 2.0, std::max(alt + horizon, heur_far)));
}

void Globe_renderer::draw(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect)
{
  if (!m_pipeline || !pass)
    return;

  if (m_pending_frustum_capture)
  {
    capture_lock_frustum_(cam, aspect);
    m_draw_lock_frustum       = true;
    m_pending_frustum_capture = false;
  }

  // Relative-to-eye: view looks from origin; tile verts are local to tile origin.
  // Each tile needs its own UBO: queue.writeBuffer to a shared buffer before submit
  // would leave every draw seeing only the last MVP.
  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const glm::dmat4 view   = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj   = active_projection_(cam, aspect);

  draw_sky_(pass, view, proj, eye);

  // Ghost Earth behind frozen tiles so empty sky still shows globe orientation.
  if (m_lock_tile_set)
    draw_lock_earth_sphere_(pass, cam, aspect);

  const glm::dvec3 sun = sun_dir_ecef_(m_sun_offset_deg, eye);

  wgpuRenderPassEncoderSetPipeline(pass, (m_debug_wireframe && m_wireframe_pipeline) ? m_wireframe_pipeline : m_pipeline);

  int drawn = 0;
  for (const geo::Tile_id& id : m_draw)
  {
    auto it = m_gpu_tiles.find(id);
    if (it == m_gpu_tiles.end() || !it->second.bind_group || !it->second.uniform_buffer || it->second.index_count == 0)
      continue;

    Gpu_tile&        t = it->second;
    const glm::dvec3 origin(t.origin_x, t.origin_y, t.origin_z);
    const glm::dvec3 rte0  = origin - eye;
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
    // Mesh UVs stay 0-1 on the draw tile. Remap here so borrowing an ancestor texture
    // (or swapping to the exact tile) is correct on the same frame as the bind.
    geo::Tile_uv_rect img_uv{};
    if (!t.has_imagery)
      img_uv = geo::Tile_uv_rect{};
    else
      img_uv = geo::tile_uv_rect_in_ancestor(id, t.imagery_source);
    u.uv_rect[0] = static_cast<float>(img_uv.u_offset);
    u.uv_rect[1] = static_cast<float>(img_uv.v_offset);
    u.uv_rect[2] = static_cast<float>(img_uv.uv_scale);
    u.uv_rect[3] = 0.0f;
    wgpuQueueWriteBuffer(m_queue, t.uniform_buffer, 0, &u, sizeof(u));

    wgpuRenderPassEncoderSetBindGroup(pass, 0, t.bind_group, 0, nullptr);
    wgpuRenderPassEncoderSetVertexBuffer(pass, 0, t.vertex_buffer, 0, WGPU_WHOLE_SIZE);
    if (m_debug_wireframe && t.line_index_buffer && t.line_index_count > 0)
    {
      wgpuRenderPassEncoderSetIndexBuffer(pass, t.line_index_buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
      wgpuRenderPassEncoderDrawIndexed(pass, t.line_index_count, 1, 0, 0, 0);
    }
    else
    {
      wgpuRenderPassEncoderSetIndexBuffer(pass, t.index_buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
      wgpuRenderPassEncoderDrawIndexed(pass, t.index_count, 1, 0, 0, 0);
    }
    ++drawn;
  }
  m_stats.tiles_drawn = drawn;

  m_osm_buildings.draw(pass, cam, aspect, m_near, m_far, m_sun_offset_deg);

  draw_atmosphere_(pass, view, proj, eye, sun);

  if (m_debug_draw_obbs)
    draw_obb_debug_(pass, cam, aspect);
  if (m_debug_draw_axes)
    draw_axis_debug_(pass, cam, aspect);
  if (m_draw_lock_frustum)
    draw_lock_frustum_(pass, cam, aspect);
  draw_pick_marker_(pass, cam, aspect);
}

void Globe_renderer::shutdown()
{
  m_osm_buildings.gpu_shutdown();

  for (auto& kv : m_gpu_tiles)
    release_gpu_tile_(kv.second);
  m_gpu_tiles.clear();
  m_visible.clear();
  m_draw.clear();
  m_pending_meshes.clear();
  m_pending_stitches.clear();
  unpin_obb_elev_pins_();
  set_unmeshed_obb_height_pad(false, nullptr);
  m_imagery.clear();

  m_http.shutdown();

  if (m_sky_bind_group)
  {
    wgpuBindGroupRelease(m_sky_bind_group);
    m_sky_bind_group = nullptr;
  }
  if (m_sky_uniform_buffer)
  {
    wgpuBufferRelease(m_sky_uniform_buffer);
    m_sky_uniform_buffer = nullptr;
  }
  if (m_sky_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_sky_bind_group_layout);
    m_sky_bind_group_layout = nullptr;
  }
  if (m_sky_pipeline)
  {
    wgpuRenderPipelineRelease(m_sky_pipeline);
    m_sky_pipeline = nullptr;
  }
  if (m_sky_starmap_view)
  {
    wgpuTextureViewRelease(m_sky_starmap_view);
    m_sky_starmap_view = nullptr;
  }
  if (m_sky_starmap_tex)
  {
    wgpuTextureRelease(m_sky_starmap_tex);
    m_sky_starmap_tex = nullptr;
  }
  m_sky_starmap_ok = false;
  if (m_sky_sampler)
  {
    wgpuSamplerRelease(m_sky_sampler);
    m_sky_sampler = nullptr;
  }
  if (m_atm_bind_group)
  {
    wgpuBindGroupRelease(m_atm_bind_group);
    m_atm_bind_group = nullptr;
  }
  if (m_atm_uniform_buffer)
  {
    wgpuBufferRelease(m_atm_uniform_buffer);
    m_atm_uniform_buffer = nullptr;
  }
  if (m_atm_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_atm_bind_group_layout);
    m_atm_bind_group_layout = nullptr;
  }
  if (m_atm_pipeline)
  {
    wgpuRenderPipelineRelease(m_atm_pipeline);
    m_atm_pipeline = nullptr;
  }
  release_cloud_bind_group_();
  if (m_cloud_uniform_buffer)
  {
    wgpuBufferRelease(m_cloud_uniform_buffer);
    m_cloud_uniform_buffer = nullptr;
  }
  if (m_cloud_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_cloud_bind_group_layout);
    m_cloud_bind_group_layout = nullptr;
  }
  if (m_cloud_pipeline)
  {
    wgpuRenderPipelineRelease(m_cloud_pipeline);
    m_cloud_pipeline = nullptr;
  }
  if (m_cloud_noise_view)
  {
    wgpuTextureViewRelease(m_cloud_noise_view);
    m_cloud_noise_view = nullptr;
  }
  if (m_cloud_noise_tex)
  {
    wgpuTextureRelease(m_cloud_noise_tex);
    m_cloud_noise_tex = nullptr;
  }
  if (m_cloud_noise_samp)
  {
    wgpuSamplerRelease(m_cloud_noise_samp);
    m_cloud_noise_samp = nullptr;
  }
  if (m_obb_bind_group)
  {
    wgpuBindGroupRelease(m_obb_bind_group);
    m_obb_bind_group = nullptr;
  }
  if (m_obb_vertex_buffer)
  {
    wgpuBufferRelease(m_obb_vertex_buffer);
    m_obb_vertex_buffer = nullptr;
  }
  m_obb_vertex_capacity = 0;
  if (m_frustum_vertex_buffer)
  {
    wgpuBufferRelease(m_frustum_vertex_buffer);
    m_frustum_vertex_buffer = nullptr;
  }
  if (m_axis_vertex_buffer)
  {
    wgpuBufferRelease(m_axis_vertex_buffer);
    m_axis_vertex_buffer = nullptr;
  }
  if (m_earth_index_buffer)
  {
    wgpuBufferRelease(m_earth_index_buffer);
    m_earth_index_buffer = nullptr;
  }
  if (m_earth_vertex_buffer)
  {
    wgpuBufferRelease(m_earth_vertex_buffer);
    m_earth_vertex_buffer = nullptr;
  }
  m_earth_index_count = 0;
  if (m_pick_bind_group)
  {
    wgpuBindGroupRelease(m_pick_bind_group);
    m_pick_bind_group = nullptr;
  }
  if (m_pick_uniform_buffer)
  {
    wgpuBufferRelease(m_pick_uniform_buffer);
    m_pick_uniform_buffer = nullptr;
  }
  if (m_pick_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_pick_bind_group_layout);
    m_pick_bind_group_layout = nullptr;
  }
  if (m_pick_marker_pipeline)
  {
    wgpuRenderPipelineRelease(m_pick_marker_pipeline);
    m_pick_marker_pipeline = nullptr;
  }
  if (m_earth_pipeline)
  {
    wgpuRenderPipelineRelease(m_earth_pipeline);
    m_earth_pipeline = nullptr;
  }
  if (m_obb_uniform_buffer)
  {
    wgpuBufferRelease(m_obb_uniform_buffer);
    m_obb_uniform_buffer = nullptr;
  }
  if (m_obb_pipeline_depth)
  {
    wgpuRenderPipelineRelease(m_obb_pipeline_depth);
    m_obb_pipeline_depth = nullptr;
  }
  if (m_obb_pipeline_nodepth)
  {
    wgpuRenderPipelineRelease(m_obb_pipeline_nodepth);
    m_obb_pipeline_nodepth = nullptr;
  }
  if (m_obb_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_obb_bind_group_layout);
    m_obb_bind_group_layout = nullptr;
  }
  if (m_depth_sample_view)
  {
    wgpuTextureViewRelease(m_depth_sample_view);
    m_depth_sample_view = nullptr;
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
  if (m_placeholder_view)
  {
    wgpuTextureViewRelease(m_placeholder_view);
    m_placeholder_view = nullptr;
  }
  if (m_placeholder_tex)
  {
    wgpuTextureRelease(m_placeholder_tex);
    m_placeholder_tex = nullptr;
  }
  if (m_pipeline)
  {
    wgpuRenderPipelineRelease(m_pipeline);
    m_pipeline = nullptr;
  }
  if (m_wireframe_pipeline)
  {
    wgpuRenderPipelineRelease(m_wireframe_pipeline);
    m_wireframe_pipeline = nullptr;
  }
  if (m_bind_group_layout)
  {
    wgpuBindGroupLayoutRelease(m_bind_group_layout);
    m_bind_group_layout = nullptr;
  }
  if (m_sampler)
  {
    wgpuSamplerRelease(m_sampler);
    m_sampler = nullptr;
  }
  if (m_queue)
  {
    wgpuQueueRelease(m_queue);
    m_queue = nullptr;
  }
  m_device = nullptr;
}

void Globe_renderer::resize(int width, int height)
{
  m_viewport_w = width;
  m_viewport_h = height;
  ensure_depth(width, height);
}

bool Globe_renderer::ensure_depth(int width, int height)
{
  if (width <= 0 || height <= 0)
    return false;

  // Called every frame with the framebuffer size; keep the selector's viewport in sync
  // (resize() alone misses window resizes in the main loop).
  m_viewport_w = width;
  m_viewport_h = height;

  if (m_depth_tex && m_depth_w == width && m_depth_h == height)
    return true;

  release_cloud_bind_group_();
  if (m_depth_view)
  {
    wgpuTextureViewRelease(m_depth_view);
    m_depth_view = nullptr;
  }
  if (m_depth_sample_view)
  {
    wgpuTextureViewRelease(m_depth_sample_view);
    m_depth_sample_view = nullptr;
  }
  if (m_depth_tex)
  {
    wgpuTextureRelease(m_depth_tex);
    m_depth_tex = nullptr;
  }

  WGPUTextureDescriptor td = {};
  td.usage                 = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
  td.dimension             = WGPUTextureDimension_2D;
  td.size                  = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
  td.format                = c_globe_depth_format;
  td.mipLevelCount         = 1;
  td.sampleCount           = 1;
  m_depth_tex              = wgpuDeviceCreateTexture(m_device, &td);
  m_depth_view             = wgpuTextureCreateView(m_depth_tex, nullptr);

  WGPUTextureViewDescriptor sample_vd = {};
  sample_vd.format                    = c_globe_depth_format;
  sample_vd.dimension                 = WGPUTextureViewDimension_2D;
  sample_vd.mipLevelCount             = 1;
  sample_vd.arrayLayerCount           = 1;
  sample_vd.aspect                    = WGPUTextureAspect_DepthOnly;
  if (m_depth_tex)
    m_depth_sample_view = wgpuTextureCreateView(m_depth_tex, &sample_vd);

  m_depth_w = width;
  m_depth_h = height;
  rebuild_cloud_bind_group_();
  return m_depth_tex && m_depth_view && m_depth_sample_view;
}

bool Globe_renderer::create_pipeline_(std::string& error)
{
  WGPUShaderModule shader = create_shader_module_(m_device, c_shader_wgsl);
  if (!shader)
  {
    error = "Failed to create globe shader";
    return false;
  }

  WGPUSamplerDescriptor samp_desc = {};
  samp_desc.addressModeU          = WGPUAddressMode_ClampToEdge;
  samp_desc.addressModeV          = WGPUAddressMode_ClampToEdge;
  samp_desc.addressModeW          = WGPUAddressMode_ClampToEdge;
  samp_desc.magFilter             = WGPUFilterMode_Linear;
  samp_desc.minFilter             = WGPUFilterMode_Linear;
  samp_desc.mipmapFilter          = WGPUMipmapFilterMode_Nearest;
  samp_desc.maxAnisotropy         = 1;
  m_sampler                       = wgpuDeviceCreateSampler(m_device, &samp_desc);

  // Per-tile UBOs are created in rebuild_tile_; layout only needs the binding size.
  WGPUBindGroupLayoutEntry entries[3] = {};
  entries[0].binding                  = 0;
  entries[0].visibility               = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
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

  WGPUVertexAttribute attrs[3] = {};
  attrs[0].format              = WGPUVertexFormat_Float32x3;
  attrs[0].offset              = offsetof(tiles::Mesh_terrain_vertex, px);
  attrs[0].shaderLocation      = 0;
  attrs[1].format              = WGPUVertexFormat_Float32x3;
  attrs[1].offset              = offsetof(tiles::Mesh_terrain_vertex, nx);
  attrs[1].shaderLocation      = 1;
  attrs[2].format              = WGPUVertexFormat_Float32x2;
  attrs[2].offset              = offsetof(tiles::Mesh_terrain_vertex, u);
  attrs[2].shaderLocation      = 2;

  WGPUVertexBufferLayout vbl = {};
  vbl.arrayStride            = sizeof(tiles::Mesh_terrain_vertex);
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
  depth.format                = c_globe_depth_format;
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
  pipeline_desc.primitive.cullMode           = WGPUCullMode_None;
  pipeline_desc.depthStencil                 = &depth;
  pipeline_desc.multisample.count            = 1;
  pipeline_desc.multisample.mask             = ~0u;

  m_pipeline = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  pipeline_desc.primitive.topology = WGPUPrimitiveTopology_LineList;
  pipeline_desc.primitive.cullMode = WGPUCullMode_None;
  m_wireframe_pipeline             = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  wgpuPipelineLayoutRelease(pipeline_layout);
  wgpuShaderModuleRelease(shader);

  if (!m_pipeline || !m_wireframe_pipeline || !m_sampler || !m_bind_group_layout)
  {
    error = "Failed to create globe pipeline";
    return false;
  }
  return true;
}

bool Globe_renderer::create_obb_debug_pipelines_(std::string& error)
{
  WGPUShaderModule shader = create_shader_module_(m_device, c_obb_shader_wgsl);
  if (!shader)
  {
    error = "Failed to create OBB debug shader";
    return false;
  }

  WGPUBufferDescriptor ubo_desc = {};
  ubo_desc.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  ubo_desc.size                 = sizeof(Obb_uniforms);
  m_obb_uniform_buffer          = wgpuDeviceCreateBuffer(m_device, &ubo_desc);

  WGPUBindGroupLayoutEntry entry = {};
  entry.binding                  = 0;
  entry.visibility               = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
  entry.buffer.type              = WGPUBufferBindingType_Uniform;
  entry.buffer.minBindingSize    = sizeof(Obb_uniforms);

  WGPUBindGroupLayoutDescriptor bgl_desc = {};
  bgl_desc.entryCount                    = 1;
  bgl_desc.entries                       = &entry;
  m_obb_bind_group_layout                = wgpuDeviceCreateBindGroupLayout(m_device, &bgl_desc);

  WGPUBindGroupEntry bg_entry = {};
  bg_entry.binding            = 0;
  bg_entry.buffer             = m_obb_uniform_buffer;
  bg_entry.size               = sizeof(Obb_uniforms);

  WGPUBindGroupDescriptor bg_desc = {};
  bg_desc.layout                  = m_obb_bind_group_layout;
  bg_desc.entryCount              = 1;
  bg_desc.entries                 = &bg_entry;
  m_obb_bind_group                = wgpuDeviceCreateBindGroup(m_device, &bg_desc);

  WGPUPipelineLayoutDescriptor pll_desc = {};
  pll_desc.bindGroupLayoutCount         = 1;
  pll_desc.bindGroupLayouts             = &m_obb_bind_group_layout;
  WGPUPipelineLayout pipeline_layout    = wgpuDeviceCreatePipelineLayout(m_device, &pll_desc);

  WGPUVertexAttribute attr = {};
  attr.format              = WGPUVertexFormat_Float32x3;
  attr.offset              = 0;
  attr.shaderLocation      = 0;

  WGPUVertexBufferLayout vbl = {};
  vbl.arrayStride            = sizeof(Obb_vertex);
  vbl.stepMode               = WGPUVertexStepMode_Vertex;
  vbl.attributeCount         = 1;
  vbl.attributes             = &attr;

  WGPUColorTargetState color_target = {};
  color_target.format               = m_surface_format;
  color_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState fragment = {};
  fragment.module            = shader;
  fragment.entryPoint        = {"fs_main", WGPU_STRLEN};
  fragment.targetCount       = 1;
  fragment.targets           = &color_target;

  auto make_pipe = [&](bool depth_test) -> WGPURenderPipeline
  {
    WGPUDepthStencilState depth = {};
    depth.format                = c_globe_depth_format;
    depth.depthWriteEnabled     = WGPUOptionalBool_False;
    depth.depthCompare          = depth_test ? WGPUCompareFunction_Less : WGPUCompareFunction_Always;

    WGPURenderPipelineDescriptor pipeline_desc = {};
    pipeline_desc.layout                       = pipeline_layout;
    pipeline_desc.vertex.module                = shader;
    pipeline_desc.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
    pipeline_desc.vertex.bufferCount           = 1;
    pipeline_desc.vertex.buffers               = &vbl;
    pipeline_desc.fragment                     = &fragment;
    pipeline_desc.primitive.topology           = WGPUPrimitiveTopology_LineList;
    pipeline_desc.primitive.frontFace          = WGPUFrontFace_CCW;
    pipeline_desc.primitive.cullMode           = WGPUCullMode_None;
    pipeline_desc.depthStencil                 = &depth;
    pipeline_desc.multisample.count            = 1;
    pipeline_desc.multisample.mask             = ~0u;
    return wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);
  };

  m_obb_pipeline_depth   = make_pipe(true);
  m_obb_pipeline_nodepth = make_pipe(false);

  wgpuPipelineLayoutRelease(pipeline_layout);
  wgpuShaderModuleRelease(shader);

  if (!m_obb_pipeline_depth || !m_obb_pipeline_nodepth || !m_obb_uniform_buffer || !m_obb_bind_group)
  {
    error = "Failed to create OBB debug pipelines";
    return false;
  }
  return true;
}

bool Globe_renderer::create_earth_sphere_pipeline_(std::string& error)
{
  // Reuses OBB solid-color shader + UBO/bind group; triangle list with alpha blend.
  if (!m_obb_bind_group_layout || !m_obb_bind_group)
  {
    error = "Earth sphere pipeline requires OBB debug bind group";
    return false;
  }

  WGPUShaderModule shader = create_shader_module_(m_device, c_obb_shader_wgsl);
  if (!shader)
  {
    error = "Failed to create earth sphere shader";
    return false;
  }

  std::vector<Obb_vertex>    verts;
  std::vector<std::uint32_t> indices;
  build_unit_sphere_mesh_(c_earth_sphere_slices, c_earth_sphere_stacks, verts, indices);
  m_earth_index_count = static_cast<std::uint32_t>(indices.size());

  WGPUBufferDescriptor vb_desc = {};
  vb_desc.usage                = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
  vb_desc.size                 = sizeof(Obb_vertex) * verts.size();
  m_earth_vertex_buffer        = wgpuDeviceCreateBuffer(m_device, &vb_desc);
  wgpuQueueWriteBuffer(m_queue, m_earth_vertex_buffer, 0, verts.data(), vb_desc.size);

  WGPUBufferDescriptor ib_desc = {};
  ib_desc.usage                = WGPUBufferUsage_Index | WGPUBufferUsage_CopyDst;
  ib_desc.size                 = sizeof(std::uint32_t) * indices.size();
  m_earth_index_buffer         = wgpuDeviceCreateBuffer(m_device, &ib_desc);
  wgpuQueueWriteBuffer(m_queue, m_earth_index_buffer, 0, indices.data(), ib_desc.size);

  WGPUPipelineLayoutDescriptor pll_desc = {};
  pll_desc.bindGroupLayoutCount         = 1;
  pll_desc.bindGroupLayouts             = &m_obb_bind_group_layout;
  WGPUPipelineLayout pipeline_layout    = wgpuDeviceCreatePipelineLayout(m_device, &pll_desc);

  WGPUVertexAttribute attr = {};
  attr.format              = WGPUVertexFormat_Float32x3;
  attr.offset              = 0;
  attr.shaderLocation      = 0;

  WGPUVertexBufferLayout vbl = {};
  vbl.arrayStride            = sizeof(Obb_vertex);
  vbl.stepMode               = WGPUVertexStepMode_Vertex;
  vbl.attributeCount         = 1;
  vbl.attributes             = &attr;

  WGPUBlendComponent blend_color = {};
  blend_color.operation          = WGPUBlendOperation_Add;
  blend_color.srcFactor          = WGPUBlendFactor_SrcAlpha;
  blend_color.dstFactor          = WGPUBlendFactor_OneMinusSrcAlpha;

  WGPUBlendComponent blend_alpha = {};
  blend_alpha.operation          = WGPUBlendOperation_Add;
  blend_alpha.srcFactor          = WGPUBlendFactor_One;
  blend_alpha.dstFactor          = WGPUBlendFactor_OneMinusSrcAlpha;

  WGPUBlendState blend = {};
  blend.color          = blend_color;
  blend.alpha          = blend_alpha;

  WGPUColorTargetState color_target = {};
  color_target.format               = m_surface_format;
  color_target.blend                = &blend;
  color_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState fragment = {};
  fragment.module            = shader;
  fragment.entryPoint        = {"fs_main", WGPU_STRLEN};
  fragment.targetCount       = 1;
  fragment.targets           = &color_target;

  WGPUDepthStencilState depth = {};
  depth.format                = c_globe_depth_format;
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

  m_earth_pipeline = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  wgpuPipelineLayoutRelease(pipeline_layout);
  wgpuShaderModuleRelease(shader);

  if (!m_earth_pipeline || !m_earth_vertex_buffer || !m_earth_index_buffer || m_earth_index_count == 0)
  {
    error = "Failed to create earth sphere pipeline";
    return false;
  }

  WGPUShaderModule pick_shader = create_shader_module_(m_device, c_pick_marker_shader_wgsl);
  if (!pick_shader)
  {
    error = "Failed to create pick marker shader";
    return false;
  }

  WGPUBufferDescriptor pick_ubo = {};
  pick_ubo.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  pick_ubo.size                 = sizeof(Pick_uniforms);
  m_pick_uniform_buffer         = wgpuDeviceCreateBuffer(m_device, &pick_ubo);

  WGPUBindGroupLayoutEntry pick_entry = {};
  pick_entry.binding                  = 0;
  pick_entry.visibility               = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
  pick_entry.buffer.type              = WGPUBufferBindingType_Uniform;
  pick_entry.buffer.minBindingSize    = sizeof(Pick_uniforms);

  WGPUBindGroupLayoutDescriptor pick_bgl = {};
  pick_bgl.entryCount                    = 1;
  pick_bgl.entries                       = &pick_entry;
  m_pick_bind_group_layout               = wgpuDeviceCreateBindGroupLayout(m_device, &pick_bgl);

  WGPUBindGroupEntry pick_bg_entry = {};
  pick_bg_entry.binding            = 0;
  pick_bg_entry.buffer             = m_pick_uniform_buffer;
  pick_bg_entry.size               = sizeof(Pick_uniforms);

  WGPUBindGroupDescriptor pick_bg = {};
  pick_bg.layout                  = m_pick_bind_group_layout;
  pick_bg.entryCount              = 1;
  pick_bg.entries                 = &pick_bg_entry;
  m_pick_bind_group               = wgpuDeviceCreateBindGroup(m_device, &pick_bg);

  WGPUPipelineLayoutDescriptor pick_pll = {};
  pick_pll.bindGroupLayoutCount         = 1;
  pick_pll.bindGroupLayouts             = &m_pick_bind_group_layout;
  WGPUPipelineLayout pick_layout        = wgpuDeviceCreatePipelineLayout(m_device, &pick_pll);

  depth.depthWriteEnabled     = WGPUOptionalBool_False;
  depth.depthCompare          = WGPUCompareFunction_Less;
  fragment.module             = pick_shader;
  pipeline_desc.layout        = pick_layout;
  pipeline_desc.vertex.module = pick_shader;
  pipeline_desc.fragment      = &fragment;
  pipeline_desc.depthStencil  = &depth;
  m_pick_marker_pipeline      = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  wgpuPipelineLayoutRelease(pick_layout);
  wgpuShaderModuleRelease(pick_shader);

  if (!m_pick_marker_pipeline || !m_pick_uniform_buffer || !m_pick_bind_group)
  {
    error = "Failed to create pick marker pipeline";
    return false;
  }
  return true;
}

bool Globe_renderer::create_sky_pipeline_(std::string& error)
{
  WGPUShaderModule shader = create_shader_module_(m_device, c_sky_shader_wgsl);
  if (!shader)
  {
    error = "Failed to create sky shader";
    return false;
  }

  WGPUSamplerDescriptor samp_desc = {};
  samp_desc.addressModeU          = WGPUAddressMode_ClampToEdge;
  samp_desc.addressModeV          = WGPUAddressMode_ClampToEdge;
  samp_desc.addressModeW          = WGPUAddressMode_ClampToEdge;
  samp_desc.magFilter             = WGPUFilterMode_Linear;
  samp_desc.minFilter             = WGPUFilterMode_Linear;
  samp_desc.mipmapFilter          = WGPUMipmapFilterMode_Nearest;
  samp_desc.maxAnisotropy         = 1;
  m_sky_sampler                   = wgpuDeviceCreateSampler(m_device, &samp_desc);

  tiles::Image_rgba faces[6];
  m_sky_starmap_ok = load_starmap_faces_(faces);
  if (m_sky_starmap_ok)
    m_sky_starmap_tex = create_starmap_cube_(m_device, m_queue, tile_texture_format_(), faces);
  else
    m_sky_starmap_tex = create_black_cube_(m_device, m_queue, tile_texture_format_());
  if (m_sky_starmap_tex)
  {
    WGPUTextureViewDescriptor vd = {};
    vd.format                    = tile_texture_format_();
    vd.dimension                 = WGPUTextureViewDimension_Cube;
    vd.mipLevelCount             = 1;
    vd.arrayLayerCount           = 6;
    m_sky_starmap_view           = wgpuTextureCreateView(m_sky_starmap_tex, &vd);
  }

  WGPUBufferDescriptor ubo_desc = {};
  ubo_desc.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  ubo_desc.size                 = sizeof(Sky_uniforms);
  m_sky_uniform_buffer          = wgpuDeviceCreateBuffer(m_device, &ubo_desc);

  WGPUBindGroupLayoutEntry entries[3] = {};
  entries[0].binding                  = 0;
  entries[0].visibility               = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
  entries[0].buffer.type              = WGPUBufferBindingType_Uniform;
  entries[0].buffer.minBindingSize    = sizeof(Sky_uniforms);
  entries[1].binding                  = 1;
  entries[1].visibility               = WGPUShaderStage_Fragment;
  entries[1].sampler.type             = WGPUSamplerBindingType_Filtering;
  entries[2].binding                  = 2;
  entries[2].visibility               = WGPUShaderStage_Fragment;
  entries[2].texture.sampleType       = WGPUTextureSampleType_Float;
  entries[2].texture.viewDimension    = WGPUTextureViewDimension_Cube;

  WGPUBindGroupLayoutDescriptor bgl_desc = {};
  bgl_desc.entryCount                    = 3;
  bgl_desc.entries                       = entries;
  m_sky_bind_group_layout                = wgpuDeviceCreateBindGroupLayout(m_device, &bgl_desc);

  WGPUBindGroupEntry bg_entries[3] = {};
  bg_entries[0].binding            = 0;
  bg_entries[0].buffer             = m_sky_uniform_buffer;
  bg_entries[0].size               = sizeof(Sky_uniforms);
  bg_entries[1].binding            = 1;
  bg_entries[1].sampler            = m_sky_sampler;
  bg_entries[2].binding            = 2;
  bg_entries[2].textureView        = m_sky_starmap_view;

  WGPUBindGroupDescriptor bg_desc = {};
  bg_desc.layout                  = m_sky_bind_group_layout;
  bg_desc.entryCount              = 3;
  bg_desc.entries                 = bg_entries;
  m_sky_bind_group                = wgpuDeviceCreateBindGroup(m_device, &bg_desc);

  WGPUPipelineLayoutDescriptor pll_desc = {};
  pll_desc.bindGroupLayoutCount         = 1;
  pll_desc.bindGroupLayouts             = &m_sky_bind_group_layout;
  WGPUPipelineLayout pipeline_layout    = wgpuDeviceCreatePipelineLayout(m_device, &pll_desc);

  WGPUColorTargetState color_target = {};
  color_target.format               = m_surface_format;
  color_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState fragment = {};
  fragment.module            = shader;
  fragment.entryPoint        = {"fs_main", WGPU_STRLEN};
  fragment.targetCount       = 1;
  fragment.targets           = &color_target;

  WGPUDepthStencilState depth = {};
  depth.format                = c_globe_depth_format;
  depth.depthWriteEnabled     = WGPUOptionalBool_False;
  depth.depthCompare          = WGPUCompareFunction_Always;

  WGPURenderPipelineDescriptor pipeline_desc = {};
  pipeline_desc.layout                       = pipeline_layout;
  pipeline_desc.vertex.module                = shader;
  pipeline_desc.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
  pipeline_desc.vertex.bufferCount           = 0;
  pipeline_desc.fragment                     = &fragment;
  pipeline_desc.primitive.topology           = WGPUPrimitiveTopology_TriangleList;
  pipeline_desc.primitive.frontFace          = WGPUFrontFace_CCW;
  pipeline_desc.primitive.cullMode           = WGPUCullMode_None;
  pipeline_desc.depthStencil                 = &depth;
  pipeline_desc.multisample.count            = 1;
  pipeline_desc.multisample.mask             = ~0u;

  m_sky_pipeline = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  wgpuPipelineLayoutRelease(pipeline_layout);
  wgpuShaderModuleRelease(shader);

  if (!m_sky_pipeline || !m_sky_uniform_buffer || !m_sky_bind_group || !m_sky_bind_group_layout || !m_sky_sampler ||
      !m_sky_starmap_tex || !m_sky_starmap_view)
  {
    error = "Failed to create sky pipeline";
    return false;
  }
  return true;
}

void Globe_renderer::draw_sky_(WGPURenderPassEncoder pass, const glm::dmat4& view, const glm::dmat4& proj,
                               const glm::dvec3& eye)
{
  if (!m_sky_enabled || !m_sky_pipeline || !m_sky_bind_group || !m_sky_uniform_buffer)
    return;

  const glm::dmat4 inv_vp = glm::inverse(proj * view);
  const double     elen   = glm::length(eye);
  const double     alt_m  = std::max(1.0, elen - geo::c_earth_radius);
  float            map_w  = 0.0f;
  if (m_sky_starmap_ok)
    map_w = sky_space_factor_(alt_m);

  Sky_uniforms u{};
  fill_mvp_(u.inv_vp, inv_vp);
  u.radial[3] = map_w;
  wgpuQueueWriteBuffer(m_queue, m_sky_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, m_sky_pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_sky_bind_group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
}

bool Globe_renderer::create_atm_pipeline_(std::string& error)
{
  WGPUShaderModule shader = create_shader_module_(m_device, c_atm_shader_wgsl);
  if (!shader)
  {
    error = "Failed to create atmosphere shader";
    return false;
  }

  WGPUBufferDescriptor ubo_desc = {};
  ubo_desc.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  ubo_desc.size                 = sizeof(Atm_uniforms);
  m_atm_uniform_buffer          = wgpuDeviceCreateBuffer(m_device, &ubo_desc);

  WGPUBindGroupLayoutEntry entry = {};
  entry.binding                  = 0;
  entry.visibility               = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
  entry.buffer.type              = WGPUBufferBindingType_Uniform;
  entry.buffer.minBindingSize    = sizeof(Atm_uniforms);

  WGPUBindGroupLayoutDescriptor bgl_desc = {};
  bgl_desc.entryCount                    = 1;
  bgl_desc.entries                       = &entry;
  m_atm_bind_group_layout                = wgpuDeviceCreateBindGroupLayout(m_device, &bgl_desc);

  WGPUBindGroupEntry bg_entry = {};
  bg_entry.binding            = 0;
  bg_entry.buffer             = m_atm_uniform_buffer;
  bg_entry.size               = sizeof(Atm_uniforms);

  WGPUBindGroupDescriptor bg_desc = {};
  bg_desc.layout                  = m_atm_bind_group_layout;
  bg_desc.entryCount              = 1;
  bg_desc.entries                 = &bg_entry;
  m_atm_bind_group                = wgpuDeviceCreateBindGroup(m_device, &bg_desc);

  WGPUPipelineLayoutDescriptor pll_desc = {};
  pll_desc.bindGroupLayoutCount         = 1;
  pll_desc.bindGroupLayouts             = &m_atm_bind_group_layout;
  WGPUPipelineLayout pipeline_layout    = wgpuDeviceCreatePipelineLayout(m_device, &pll_desc);

  WGPUBlendComponent blend_color = {};
  blend_color.operation          = WGPUBlendOperation_Add;
  blend_color.srcFactor          = WGPUBlendFactor_SrcAlpha;
  blend_color.dstFactor          = WGPUBlendFactor_OneMinusSrcAlpha;

  WGPUBlendComponent blend_alpha = {};
  blend_alpha.operation          = WGPUBlendOperation_Add;
  blend_alpha.srcFactor          = WGPUBlendFactor_One;
  blend_alpha.dstFactor          = WGPUBlendFactor_OneMinusSrcAlpha;

  WGPUBlendState blend = {};
  blend.color          = blend_color;
  blend.alpha          = blend_alpha;

  WGPUColorTargetState color_target = {};
  color_target.format               = m_surface_format;
  color_target.blend                = &blend;
  color_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState fragment = {};
  fragment.module            = shader;
  fragment.entryPoint        = {"fs_main", WGPU_STRLEN};
  fragment.targetCount       = 1;
  fragment.targets           = &color_target;

  WGPUDepthStencilState depth = {};
  depth.format                = c_globe_depth_format;
  depth.depthWriteEnabled     = WGPUOptionalBool_False;
  depth.depthCompare          = WGPUCompareFunction_LessEqual;

  WGPURenderPipelineDescriptor pipeline_desc = {};
  pipeline_desc.layout                       = pipeline_layout;
  pipeline_desc.vertex.module                = shader;
  pipeline_desc.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
  pipeline_desc.vertex.bufferCount           = 0;
  pipeline_desc.fragment                     = &fragment;
  pipeline_desc.primitive.topology           = WGPUPrimitiveTopology_TriangleList;
  pipeline_desc.primitive.frontFace          = WGPUFrontFace_CCW;
  pipeline_desc.primitive.cullMode           = WGPUCullMode_None;
  pipeline_desc.depthStencil                 = &depth;
  pipeline_desc.multisample.count            = 1;
  pipeline_desc.multisample.mask             = ~0u;

  m_atm_pipeline = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  wgpuPipelineLayoutRelease(pipeline_layout);
  wgpuShaderModuleRelease(shader);

  if (!m_atm_pipeline || !m_atm_uniform_buffer || !m_atm_bind_group || !m_atm_bind_group_layout)
  {
    error = "Failed to create atmosphere pipeline";
    return false;
  }
  return true;
}

void Globe_renderer::draw_atmosphere_(WGPURenderPassEncoder pass, const glm::dmat4& view, const glm::dmat4& proj,
                                      const glm::dvec3& eye, const glm::dvec3& sun)
{
  if (!m_atm_enabled || !m_atm_pipeline || !m_atm_bind_group || !m_atm_uniform_buffer)
    return;

  const glm::dmat4 inv_vp = glm::inverse(proj * view);
  const double     elen   = glm::length(eye);
  const double     alt_m  = std::max(1.0, elen - geo::c_earth_radius);
  const double     rp     = geo::c_earth_radius;
  const double     ra     = rp + c_karman_line_m;
  const glm::dvec3 planet = -eye;
  const float      inside = (alt_m < c_karman_line_m) ? 1.0f : 0.0f;

  Atm_uniforms u{};
  fill_mvp_(u.inv_vp, inv_vp);
  u.planet_rte[0] = static_cast<float>(planet.x);
  u.planet_rte[1] = static_cast<float>(planet.y);
  u.planet_rte[2] = static_cast<float>(planet.z);
  u.planet_rte[3] = static_cast<float>(rp);
  u.sun_dir[0]    = static_cast<float>(sun.x);
  u.sun_dir[1]    = static_cast<float>(sun.y);
  u.sun_dir[2]    = static_cast<float>(sun.z);
  u.sun_dir[3]    = static_cast<float>(ra);
  u.params[0]     = static_cast<float>(c_atm_scale_height_m);
  u.params[1]     = 2.0f;
  u.params[2]     = inside;
  u.params[3]     = 0.0f;
  wgpuQueueWriteBuffer(m_queue, m_atm_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, m_atm_pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_atm_bind_group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
}

void Globe_renderer::release_cloud_bind_group_()
{
  if (!m_cloud_bind_group)
    return;
  wgpuBindGroupRelease(m_cloud_bind_group);
  m_cloud_bind_group = nullptr;
}

bool Globe_renderer::rebuild_cloud_bind_group_()
{
  release_cloud_bind_group_();
  if (!m_cloud_bind_group_layout || !m_cloud_uniform_buffer || !m_cloud_noise_samp || !m_cloud_noise_view ||
      !m_depth_sample_view)
    return false;

  WGPUBindGroupEntry bg_entries[4] = {};
  bg_entries[0].binding            = 0;
  bg_entries[0].buffer             = m_cloud_uniform_buffer;
  bg_entries[0].size               = sizeof(Cloud_uniforms);
  bg_entries[1].binding            = 1;
  bg_entries[1].sampler            = m_cloud_noise_samp;
  bg_entries[2].binding            = 2;
  bg_entries[2].textureView        = m_cloud_noise_view;
  bg_entries[3].binding            = 3;
  bg_entries[3].textureView        = m_depth_sample_view;

  WGPUBindGroupDescriptor bg_desc = {};
  bg_desc.layout                  = m_cloud_bind_group_layout;
  bg_desc.entryCount              = 4;
  bg_desc.entries                 = bg_entries;
  m_cloud_bind_group              = wgpuDeviceCreateBindGroup(m_device, &bg_desc);
  return m_cloud_bind_group != nullptr;
}

bool Globe_renderer::create_cloud_pipeline_(std::string& error)
{
  WGPUShaderModule shader = create_shader_module_(m_device, c_cloud_shader_wgsl);
  if (!shader)
  {
    error = "Failed to create cloud shader";
    return false;
  }

  WGPUSamplerDescriptor samp_desc = {};
  samp_desc.addressModeU          = WGPUAddressMode_Repeat;
  samp_desc.addressModeV          = WGPUAddressMode_Repeat;
  samp_desc.addressModeW          = WGPUAddressMode_Repeat;
  samp_desc.magFilter             = WGPUFilterMode_Linear;
  samp_desc.minFilter             = WGPUFilterMode_Linear;
  samp_desc.mipmapFilter          = WGPUMipmapFilterMode_Nearest;
  samp_desc.maxAnisotropy         = 1;
  m_cloud_noise_samp              = wgpuDeviceCreateSampler(m_device, &samp_desc);

  m_cloud_noise_tex = create_cloud_noise_texture_(m_device, m_queue);
  if (m_cloud_noise_tex)
    m_cloud_noise_view = wgpuTextureCreateView(m_cloud_noise_tex, nullptr);

  WGPUBufferDescriptor ubo_desc = {};
  ubo_desc.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  ubo_desc.size                 = sizeof(Cloud_uniforms);
  m_cloud_uniform_buffer        = wgpuDeviceCreateBuffer(m_device, &ubo_desc);

  WGPUBindGroupLayoutEntry entries[4] = {};
  entries[0].binding                  = 0;
  entries[0].visibility               = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
  entries[0].buffer.type              = WGPUBufferBindingType_Uniform;
  entries[0].buffer.minBindingSize    = sizeof(Cloud_uniforms);
  entries[1].binding                  = 1;
  entries[1].visibility               = WGPUShaderStage_Fragment;
  entries[1].sampler.type             = WGPUSamplerBindingType_Filtering;
  entries[2].binding                  = 2;
  entries[2].visibility               = WGPUShaderStage_Fragment;
  entries[2].texture.sampleType       = WGPUTextureSampleType_Float;
  entries[2].texture.viewDimension    = WGPUTextureViewDimension_2D;
  entries[3].binding                  = 3;
  entries[3].visibility               = WGPUShaderStage_Fragment;
  entries[3].texture.sampleType       = WGPUTextureSampleType_Depth;
  entries[3].texture.viewDimension    = WGPUTextureViewDimension_2D;

  WGPUBindGroupLayoutDescriptor bgl_desc = {};
  bgl_desc.entryCount                    = 4;
  bgl_desc.entries                       = entries;
  m_cloud_bind_group_layout              = wgpuDeviceCreateBindGroupLayout(m_device, &bgl_desc);

  WGPUPipelineLayoutDescriptor pll_desc = {};
  pll_desc.bindGroupLayoutCount         = 1;
  pll_desc.bindGroupLayouts             = &m_cloud_bind_group_layout;
  WGPUPipelineLayout pipeline_layout    = wgpuDeviceCreatePipelineLayout(m_device, &pll_desc);

  WGPUBlendComponent blend_color = {};
  blend_color.operation          = WGPUBlendOperation_Add;
  blend_color.srcFactor          = WGPUBlendFactor_One;
  blend_color.dstFactor          = WGPUBlendFactor_OneMinusSrcAlpha;

  WGPUBlendComponent blend_alpha = {};
  blend_alpha.operation          = WGPUBlendOperation_Add;
  blend_alpha.srcFactor          = WGPUBlendFactor_One;
  blend_alpha.dstFactor          = WGPUBlendFactor_OneMinusSrcAlpha;

  WGPUBlendState blend = {};
  blend.color          = blend_color;
  blend.alpha          = blend_alpha;

  WGPUColorTargetState color_target = {};
  color_target.format               = m_surface_format;
  color_target.blend                = &blend;
  color_target.writeMask            = WGPUColorWriteMask_All;

  WGPUFragmentState fragment = {};
  fragment.module            = shader;
  fragment.entryPoint        = {"fs_main", WGPU_STRLEN};
  fragment.targetCount       = 1;
  fragment.targets           = &color_target;

  WGPURenderPipelineDescriptor pipeline_desc = {};
  pipeline_desc.layout                       = pipeline_layout;
  pipeline_desc.vertex.module                = shader;
  pipeline_desc.vertex.entryPoint            = {"vs_main", WGPU_STRLEN};
  pipeline_desc.vertex.bufferCount           = 0;
  pipeline_desc.fragment                     = &fragment;
  pipeline_desc.primitive.topology           = WGPUPrimitiveTopology_TriangleList;
  pipeline_desc.primitive.frontFace          = WGPUFrontFace_CCW;
  pipeline_desc.primitive.cullMode           = WGPUCullMode_None;
  pipeline_desc.multisample.count            = 1;
  pipeline_desc.multisample.mask             = ~0u;

  m_cloud_pipeline = wgpuDeviceCreateRenderPipeline(m_device, &pipeline_desc);

  wgpuPipelineLayoutRelease(pipeline_layout);
  wgpuShaderModuleRelease(shader);

  if (!m_cloud_pipeline || !m_cloud_uniform_buffer || !m_cloud_bind_group_layout || !m_cloud_noise_samp || !m_cloud_noise_tex ||
      !m_cloud_noise_view)
  {
    error = "Failed to create cloud pipeline";
    return false;
  }
  return true;
}

void Globe_renderer::draw_clouds(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect, double time)
{
  if (!m_clouds_enabled || !m_cloud_pipeline || !m_cloud_uniform_buffer || !pass)
    return;
  if (!m_cloud_bind_group)
    rebuild_cloud_bind_group_();
  if (!m_cloud_bind_group)
    return;

  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const glm::dmat4 view   = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj   = active_projection_(cam, aspect);
  const glm::dmat4 inv_vp = glm::inverse(proj * view);
  const glm::dvec3 sun    = sun_dir_ecef_(m_sun_offset_deg, eye);
  const glm::dvec3 planet = -eye;
  const double     rp     = geo::c_earth_radius;
  const double     r_in   = rp + static_cast<double>(m_cloud_base_m);
  const double     r_out  = rp + static_cast<double>(m_cloud_top_m);

  Cloud_uniforms u{};
  fill_mvp_(u.inv_vp, inv_vp);
  u.planet_rte[0] = static_cast<float>(planet.x);
  u.planet_rte[1] = static_cast<float>(planet.y);
  u.planet_rte[2] = static_cast<float>(planet.z);
  u.planet_rte[3] = static_cast<float>(rp);
  u.sun_dir[0]    = static_cast<float>(sun.x);
  u.sun_dir[1]    = static_cast<float>(sun.y);
  u.sun_dir[2]    = static_cast<float>(sun.z);
  u.sun_dir[3]    = 0.0f;
  u.shell[0]      = static_cast<float>(r_in);
  u.shell[1]      = static_cast<float>(r_out);
  u.shell[2]      = 0.0f;
  u.shell[3]      = 0.0f;
  u.density[0]    = m_cloud_coverage;
  u.density[1]    = m_cloud_density;
  u.density[2]    = 0.00022f;
  u.density[3]    = 0.00045f;
  u.phase[0]      = 0.35f;
  u.phase[1]      = 0.2f;
  u.phase[2]      = 0.85f;
  u.phase[3]      = 0.45f;
  u.params[0]     = static_cast<float>(m_cloud_view_steps);
  u.params[1]     = static_cast<float>(m_cloud_light_steps);
  u.params[2]     = 0.12f;
  u.params[3]     = static_cast<float>(time);
  u.wind[0]       = m_cloud_wind * 0.008f;
  u.wind[1]       = 0.0f;
  u.wind[2]       = m_cloud_scale;
  u.wind[3]       = 0.0f;
  wgpuQueueWriteBuffer(m_queue, m_cloud_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, m_cloud_pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_cloud_bind_group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
}

void Globe_renderer::draw_lock_earth_sphere_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect)
{
  if (!m_earth_pipeline || !m_obb_bind_group || !m_earth_vertex_buffer || !m_earth_index_buffer || m_earth_index_count == 0)
    return;

  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const glm::dmat4 view   = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj   = active_projection_(cam, aspect);
  // Unit sphere slightly inside the sea-level tile surface so locked tiles win the depth test.
  const double     radius = geo::c_earth_radius * 0.999;
  const glm::dmat4 model  = glm::translate(glm::dmat4(1.0), -eye) * glm::scale(glm::dmat4(1.0), glm::dvec3(radius));
  const glm::dmat4 mvp    = proj * view * model;

  Obb_uniforms u{};
  fill_mvp_(u.mvp, mvp);
  u.color[0] = 0.35f;
  u.color[1] = 0.50f;
  u.color[2] = 0.70f;
  u.color[3] = c_lock_earth_alpha;
  wgpuQueueWriteBuffer(m_queue, m_obb_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, m_earth_pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_obb_bind_group, 0, nullptr);
  wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m_earth_vertex_buffer, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderSetIndexBuffer(pass, m_earth_index_buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderDrawIndexed(pass, m_earth_index_count, 1, 0, 0, 0);
}

bool Globe_renderer::pick_terrain(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out) const
{
  const glm::dvec3 nd   = glm::normalize(dir);
  bool             any  = false;
  double           best = 0.0;
  for (const geo::Tile_id& id : m_draw)
  {
    auto it = m_gpu_tiles.find(id);
    if (it == m_gpu_tiles.end() || it->second.cpu_mesh.indices.size() < 3)
      continue;

    double t = 0.0;
    if (!tiles::ray_hit_mesh_terrain(it->second.cpu_mesh, origin, nd, t))
      continue;
    if (!any || t < best)
    {
      best = t;
      any  = true;
    }
  }
  if (!any)
    return false;

  hit_out = origin + nd * best;
  return true;
}

void Globe_renderer::draw_pick_marker_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect)
{
  if (!cam.pick_marker_active() || !m_pick_marker_pipeline || !m_pick_bind_group || !m_earth_vertex_buffer ||
      !m_earth_index_buffer || m_earth_index_count == 0)
    return;
  if (m_viewport_h < 1)
    return;

  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const glm::dmat4 view   = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj   = active_projection_(cam, aspect);
  const glm::dvec3 pick   = cam.pick_marker_pivot();
  const glm::dvec3 rte0   = pick - eye;
  const double     dist   = glm::length(rte0);
  if (dist < 1e-6)
    return;

  const double world_r   = c_pick_marker_px * dist * std::tan(0.5 * cam.fovy_rad()) / (0.5 * static_cast<double>(m_viewport_h));
  const glm::dmat4 model = glm::translate(glm::dmat4(1.0), rte0) * glm::scale(glm::dmat4(1.0), glm::dvec3(world_r));
  const glm::dmat4 mvp   = proj * view * model;
  const glm::dvec3 sun   = sun_dir_ecef_(m_sun_offset_deg, eye);

  Pick_uniforms u{};
  fill_mvp_(u.mvp, mvp);
  u.sun_dir[0]    = static_cast<float>(sun.x);
  u.sun_dir[1]    = static_cast<float>(sun.y);
  u.sun_dir[2]    = static_cast<float>(sun.z);
  u.sun_dir[3]    = 0.0f;
  u.color[0]      = c_pick_marker_r;
  u.color[1]      = c_pick_marker_g;
  u.color[2]      = c_pick_marker_b;
  u.color[3]      = c_pick_marker_alpha;
  u.center_rte[0] = static_cast<float>(rte0.x);
  u.center_rte[1] = static_cast<float>(rte0.y);
  u.center_rte[2] = static_cast<float>(rte0.z);
  u.center_rte[3] = static_cast<float>(world_r);
  wgpuQueueWriteBuffer(m_queue, m_pick_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, m_pick_marker_pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_pick_bind_group, 0, nullptr);
  wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m_earth_vertex_buffer, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderSetIndexBuffer(pass, m_earth_index_buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderDrawIndexed(pass, m_earth_index_count, 1, 0, 0, 0);
}

void Globe_renderer::draw_obb_debug_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect)
{
  WGPURenderPipeline pipe = m_debug_obb_depth_test ? m_obb_pipeline_depth : m_obb_pipeline_nodepth;
  if (!pipe || !m_obb_bind_group || m_visible.empty())
    return;

  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const glm::dmat4 view   = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj   = active_projection_(cam, aspect);
  const glm::dmat4 mvp    = proj * view;

  std::vector<Obb_vertex> lines;
  lines.reserve(m_visible.size() * 24u);

  for (const geo::Tile_id& id : m_visible)
  {
    const Tile_obb obb = make_tile_obb(id);
    for (int e = 0; e < 12; ++e)
    {
      const glm::dvec3 a = obb.corners[c_obb_edge_pairs[e * 2]] - eye;
      const glm::dvec3 b = obb.corners[c_obb_edge_pairs[e * 2 + 1]] - eye;
      lines.push_back(Obb_vertex{static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z)});
      lines.push_back(Obb_vertex{static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.z)});
    }
  }

  if (lines.empty())
    return;

  const std::uint32_t needed = static_cast<std::uint32_t>(lines.size());
  if (!m_obb_vertex_buffer || m_obb_vertex_capacity < needed)
  {
    if (m_obb_vertex_buffer)
    {
      wgpuBufferRelease(m_obb_vertex_buffer);
      m_obb_vertex_buffer = nullptr;
    }
    WGPUBufferDescriptor vd = {};
    vd.usage                = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    vd.size                 = sizeof(Obb_vertex) * static_cast<std::size_t>(needed);
    m_obb_vertex_buffer     = wgpuDeviceCreateBuffer(m_device, &vd);
    m_obb_vertex_capacity   = needed;
  }

  wgpuQueueWriteBuffer(m_queue, m_obb_vertex_buffer, 0, lines.data(), lines.size() * sizeof(Obb_vertex));

  Obb_uniforms u{};
  fill_mvp_(u.mvp, mvp);
  u.color[0] = 0.15f;
  u.color[1] = 1.0f;
  u.color[2] = 0.35f;
  u.color[3] = 1.0f;
  wgpuQueueWriteBuffer(m_queue, m_obb_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, pipe);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_obb_bind_group, 0, nullptr);
  wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m_obb_vertex_buffer, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderDraw(pass, needed, 1, 0, 0);
}

void Globe_renderer::draw_axis_debug_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect)
{
  if (!m_obb_pipeline_nodepth || !m_obb_bind_group)
    return;

  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const double     elen   = glm::length(eye);
  if (elen < 1e-12)
    return;

  const glm::dvec3 radial = eye / elen;
  const double     half   = std::max(geo::c_earth_radius * 1.35, elen * 1.15);
  const glm::dvec3 north(0.0, 0.0, 1.0);

  const glm::dvec3 forward = glm::normalize(target - eye);
  const double     gdist   = std::max(80.0, cam.range() * 0.05);
  const double     glen    = std::max(25.0, cam.range() * 0.02);
  const glm::dvec3 gc      = eye + forward * gdist;

  auto to_rte = [&](const glm::dvec3& p) -> Obb_vertex
  {
    const glm::dvec3 r = p - eye;
    return Obb_vertex{static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.z)};
  };

  // Orange: camera-Earth (world diameter + view gizmo). Blue: Earth N-S (world + gizmo).
  Obb_vertex lines[8] = {
      to_rte(-radial * half), to_rte(radial * half), to_rte(gc - radial * glen), to_rte(gc + radial * glen),
      to_rte(-north * half),  to_rte(north * half),  to_rte(gc - north * glen),  to_rte(gc + north * glen),
  };

  if (!m_axis_vertex_buffer)
  {
    WGPUBufferDescriptor vd = {};
    vd.usage                = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    vd.size                 = sizeof(lines);
    m_axis_vertex_buffer    = wgpuDeviceCreateBuffer(m_device, &vd);
    if (!m_axis_vertex_buffer)
      return;
  }

  wgpuQueueWriteBuffer(m_queue, m_axis_vertex_buffer, 0, lines, sizeof(lines));

  const glm::dmat4 view = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj = active_projection_(cam, aspect);
  const glm::dmat4 mvp  = proj * view;

  Obb_uniforms u{};
  fill_mvp_(u.mvp, mvp);
  u.color[3] = 1.0f;

  wgpuRenderPassEncoderSetPipeline(pass, m_obb_pipeline_nodepth);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_obb_bind_group, 0, nullptr);
  wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m_axis_vertex_buffer, 0, WGPU_WHOLE_SIZE);

  u.color[0] = 1.0f;
  u.color[1] = 0.45f;
  u.color[2] = 0.1f;
  wgpuQueueWriteBuffer(m_queue, m_obb_uniform_buffer, 0, &u, sizeof(u));
  wgpuRenderPassEncoderDraw(pass, 4, 1, 0, 0);

  u.color[0] = 0.35f;
  u.color[1] = 0.7f;
  u.color[2] = 1.0f;
  wgpuQueueWriteBuffer(m_queue, m_obb_uniform_buffer, 0, &u, sizeof(u));
  wgpuRenderPassEncoderDraw(pass, 4, 1, 4, 0);
}

void Globe_renderer::capture_lock_frustum_(const camera::Globe_camera& cam, float aspect)
{
  const double a      = (aspect > 0.0f) ? static_cast<double>(aspect) : 1.0;
  const double alt    = cam.range();
  const double near_z = std::max(0.1, std::min(alt * 0.05, alt * 0.5));
  const double far_z  = std::max(near_z * 100.0, glm::length(cam.eye_ecef()) + geo::c_earth_radius * 2.0);

  const glm::dvec3 eye     = cam.eye_ecef();
  const glm::dvec3 forward = glm::normalize(cam.target_ecef() - eye);
  const glm::dvec3 right   = glm::normalize(glm::cross(forward, cam.up_ecef()));
  const glm::dvec3 up      = glm::normalize(glm::cross(right, forward));

  const double tan_half = std::tan(0.5 * cam.fovy_rad());
  const double nh       = near_z * tan_half;
  const double nw       = nh * a;
  const double fh       = far_z * tan_half;
  const double fw       = fh * a;

  const glm::dvec3 nc = eye + forward * near_z;
  const glm::dvec3 fc = eye + forward * far_z;

  // 0-3 near (TL, TR, BL, BR), 4-7 far -- edge table matches c_obb_edge_pairs.
  m_lock_frustum_corners[0] = nc + up * nh - right * nw;
  m_lock_frustum_corners[1] = nc + up * nh + right * nw;
  m_lock_frustum_corners[2] = nc - up * nh - right * nw;
  m_lock_frustum_corners[3] = nc - up * nh + right * nw;
  m_lock_frustum_corners[4] = fc + up * fh - right * fw;
  m_lock_frustum_corners[5] = fc + up * fh + right * fw;
  m_lock_frustum_corners[6] = fc - up * fh - right * fw;
  m_lock_frustum_corners[7] = fc - up * fh + right * fw;
}

void Globe_renderer::draw_lock_frustum_(WGPURenderPassEncoder pass, const camera::Globe_camera& cam, float aspect)
{
  WGPURenderPipeline pipe = m_obb_pipeline_nodepth;
  if (!pipe || !m_obb_bind_group)
    return;

  const glm::dvec3 eye    = cam.eye_ecef();
  const glm::dvec3 target = cam.target_ecef();
  const glm::dvec3 up     = cam.up_ecef();
  const glm::dmat4 view   = glm::lookAt(glm::dvec3(0.0), target - eye, up);
  const glm::dmat4 proj   = active_projection_(cam, aspect);
  const glm::dmat4 mvp    = proj * view;

  Obb_vertex lines[24];
  for (int e = 0; e < 12; ++e)
  {
    const glm::dvec3 a = m_lock_frustum_corners[c_obb_edge_pairs[e * 2]] - eye;
    const glm::dvec3 b = m_lock_frustum_corners[c_obb_edge_pairs[e * 2 + 1]] - eye;
    lines[e * 2]       = Obb_vertex{static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z)};
    lines[e * 2 + 1]   = Obb_vertex{static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.z)};
  }

  if (!m_frustum_vertex_buffer)
  {
    WGPUBufferDescriptor vd = {};
    vd.usage                = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    vd.size                 = sizeof(lines);
    m_frustum_vertex_buffer = wgpuDeviceCreateBuffer(m_device, &vd);
    if (!m_frustum_vertex_buffer)
      return;
  }

  wgpuQueueWriteBuffer(m_queue, m_frustum_vertex_buffer, 0, lines, sizeof(lines));

  Obb_uniforms u{};
  fill_mvp_(u.mvp, mvp);
  u.color[0] = 1.0f;
  u.color[1] = 0.85f;
  u.color[2] = 0.15f;
  u.color[3] = 1.0f;
  wgpuQueueWriteBuffer(m_queue, m_obb_uniform_buffer, 0, &u, sizeof(u));

  wgpuRenderPassEncoderSetPipeline(pass, pipe);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, m_obb_bind_group, 0, nullptr);
  wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m_frustum_vertex_buffer, 0, WGPU_WHOLE_SIZE);
  wgpuRenderPassEncoderDraw(pass, 24, 1, 0, 0);
}

WGPUTextureFormat Globe_renderer::tile_texture_format_() const
{
  return (m_surface_format == WGPUTextureFormat_RGBA8UnormSrgb || m_surface_format == WGPUTextureFormat_BGRA8UnormSrgb)
             ? WGPUTextureFormat_RGBA8UnormSrgb
             : WGPUTextureFormat_RGBA8Unorm;
}

WGPUTexture Globe_renderer::create_placeholder_texture_()
{
  const std::uint8_t    px[4] = {40, 80, 120, 255};
  WGPUTextureDescriptor td    = {};
  td.usage                    = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  td.dimension                = WGPUTextureDimension_2D;
  td.size                     = {1, 1, 1};
  td.format                   = tile_texture_format_();
  td.mipLevelCount            = 1;
  td.sampleCount              = 1;
  WGPUTexture tex             = wgpuDeviceCreateTexture(m_device, &td);

  WGPUTexelCopyTextureInfo dst = {};
  dst.texture                  = tex;
  dst.aspect                   = WGPUTextureAspect_All;

  WGPUTexelCopyBufferLayout layout = {};
  layout.bytesPerRow               = 256;
  layout.rowsPerImage              = 1;
  std::uint8_t row[256]            = {};
  row[0]                           = px[0];
  row[1]                           = px[1];
  row[2]                           = px[2];
  row[3]                           = px[3];

  WGPUExtent3D extent = {1, 1, 1};
  wgpuQueueWriteTexture(m_queue, &dst, row, sizeof(row), &layout, &extent);
  return tex;
}

void Globe_renderer::release_gpu_tile_(Gpu_tile& t)
{
  bind_elevation_cache_(t, false, {}, {}, false);
  if (t.bind_group)
  {
    wgpuBindGroupRelease(t.bind_group);
    t.bind_group = nullptr;
  }
  if (t.texture_view)
  {
    wgpuTextureViewRelease(t.texture_view);
    t.texture_view = nullptr;
  }
  if (t.texture)
  {
    wgpuTextureRelease(t.texture);
    t.texture = nullptr;
  }
  if (t.index_buffer)
  {
    wgpuBufferRelease(t.index_buffer);
    t.index_buffer = nullptr;
  }
  if (t.line_index_buffer)
  {
    wgpuBufferRelease(t.line_index_buffer);
    t.line_index_buffer = nullptr;
  }
  if (t.vertex_buffer)
  {
    wgpuBufferRelease(t.vertex_buffer);
    t.vertex_buffer = nullptr;
  }
  if (t.uniform_buffer)
  {
    wgpuBufferRelease(t.uniform_buffer);
    t.uniform_buffer = nullptr;
  }
  t.index_count        = 0;
  t.line_index_count   = 0;
  t.has_imagery        = false;
  t.has_exact_imagery  = false;
  t.imagery_source     = {};
  t.mesh_res           = 0;
  t.last_used          = 0;
  t.pending_mesh_res   = 0;
  t.pending_elev_src   = {};
  t.pending_mesh_job   = 0;
  t.pending_stitch_job = 0;
  t.cpu_mesh           = {};
  t.mesh_gen           = 0;
  t.normals_sig        = 0;
}

void Globe_renderer::write_tile_mesh_(Gpu_tile& gpu, tiles::Mesh_terrain&& mesh, int mesh_res)
{
  gpu.cpu_mesh = std::move(mesh);
  if (gpu.cpu_mesh.mesh_res < 1)
    gpu.cpu_mesh.mesh_res = mesh_res;
  ++gpu.mesh_gen;
  gpu.normals_sig = 0;

  gpu.origin_x = gpu.cpu_mesh.origin_x;
  gpu.origin_y = gpu.cpu_mesh.origin_y;
  gpu.origin_z = gpu.cpu_mesh.origin_z;

  if (gpu.vertex_buffer)
  {
    wgpuBufferRelease(gpu.vertex_buffer);
    gpu.vertex_buffer = nullptr;
  }
  if (gpu.index_buffer)
  {
    wgpuBufferRelease(gpu.index_buffer);
    gpu.index_buffer = nullptr;
  }
  if (gpu.line_index_buffer)
  {
    wgpuBufferRelease(gpu.line_index_buffer);
    gpu.line_index_buffer = nullptr;
  }

  {
    const std::size_t    vbytes = gpu.cpu_mesh.vertices.size() * sizeof(tiles::Mesh_terrain_vertex);
    WGPUBufferDescriptor vd     = {};
    vd.usage                    = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    vd.size                     = vbytes;
    gpu.vertex_buffer           = wgpuDeviceCreateBuffer(m_device, &vd);
    wgpuQueueWriteBuffer(m_queue, gpu.vertex_buffer, 0, gpu.cpu_mesh.vertices.data(), vbytes);
  }
  {
    const std::size_t    ibytes = gpu.cpu_mesh.indices.size() * sizeof(std::uint32_t);
    WGPUBufferDescriptor idesc  = {};
    idesc.usage                 = WGPUBufferUsage_Index | WGPUBufferUsage_CopyDst;
    idesc.size                  = ibytes;
    gpu.index_buffer            = wgpuDeviceCreateBuffer(m_device, &idesc);
    wgpuQueueWriteBuffer(m_queue, gpu.index_buffer, 0, gpu.cpu_mesh.indices.data(), ibytes);
    gpu.index_count = static_cast<std::uint32_t>(gpu.cpu_mesh.indices.size());
  }
  if (gpu.cpu_mesh.line_indices.empty())
    gpu.line_index_count = 0;
  else
  {
    const std::size_t    lbytes = gpu.cpu_mesh.line_indices.size() * sizeof(std::uint32_t);
    WGPUBufferDescriptor ldesc  = {};
    ldesc.usage                 = WGPUBufferUsage_Index | WGPUBufferUsage_CopyDst;
    ldesc.size                  = lbytes;
    gpu.line_index_buffer       = wgpuDeviceCreateBuffer(m_device, &ldesc);
    wgpuQueueWriteBuffer(m_queue, gpu.line_index_buffer, 0, gpu.cpu_mesh.line_indices.data(), lbytes);
    gpu.line_index_count = static_cast<std::uint32_t>(gpu.cpu_mesh.line_indices.size());
  }

  gpu.mesh_res = mesh_res;
  set_tile_obb_from_mesh(gpu.id, gpu.cpu_mesh);
}

void Globe_renderer::upload_tile_vertices_(Gpu_tile& gpu)
{
  if (!gpu.vertex_buffer || gpu.cpu_mesh.vertices.empty() || !m_queue)
    return;
  const std::size_t vbytes = gpu.cpu_mesh.vertices.size() * sizeof(tiles::Mesh_terrain_vertex);
  wgpuQueueWriteBuffer(m_queue, gpu.vertex_buffer, 0, gpu.cpu_mesh.vertices.data(), vbytes);
}

void Globe_renderer::queue_stitch_jobs_()
{
  if (m_visible.empty())
    return;

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash>                            vis(m_visible.begin(), m_visible.end());
  std::unordered_map<geo::Tile_id, std::vector<geo::Tile_id>, geo::Tile_id_hash> under;
  under.reserve(m_visible.size() * 4);
  for (const geo::Tile_id& id : m_visible)
  {
    geo::Tile_id a = id;
    while (a.z > 0)
    {
      a = geo::parent_tile(a);
      under[a].push_back(id);
    }
  }

  struct Nbr
  {
    geo::Tile_id               id{};
    std::uint64_t              gen  = 0;
    const tiles::Mesh_terrain* mesh = nullptr;
  };

  std::vector<geo::Tile_id> adj;
  adj.reserve(8);

  for (const geo::Tile_id& id : m_visible)
  {
    auto it = m_gpu_tiles.find(id);
    if (it == m_gpu_tiles.end() || it->second.cpu_mesh.vertices.empty() || !it->second.vertex_buffer)
      continue;

    Gpu_tile& gpu = it->second;
    if (gpu.pending_mesh_job != 0 || gpu.pending_stitch_job != 0)
      continue;

    adj.clear();
    append_adjacent_visible_(id, vis, under, adj);

    std::vector<Nbr> nbrs;
    nbrs.reserve(adj.size());
    for (const geo::Tile_id& oid : adj)
    {
      auto jt = m_gpu_tiles.find(oid);
      if (jt == m_gpu_tiles.end() || jt->second.cpu_mesh.vertices.empty())
        continue;
      nbrs.push_back(Nbr{oid, jt->second.mesh_gen, &jt->second.cpu_mesh});
    }

    std::sort(nbrs.begin(), nbrs.end(),
              [](const Nbr& a, const Nbr& b)
              {
                if (a.id.z != b.id.z)
                  return a.id.z < b.id.z;
                if (a.id.y != b.id.y)
                  return a.id.y < b.id.y;
                return a.id.x < b.id.x;
              });
    nbrs.erase(std::unique(nbrs.begin(), nbrs.end(), [](const Nbr& a, const Nbr& b) { return a.id == b.id; }), nbrs.end());

    std::uint64_t sig = mix_u64_(gpu.mesh_gen, static_cast<std::uint64_t>(gpu.cpu_mesh.mesh_res));
    for (const Nbr& n : nbrs)
    {
      sig = mix_u64_(sig, static_cast<std::uint64_t>(n.id.z));
      sig = mix_u64_(sig, static_cast<std::uint64_t>(n.id.y));
      sig = mix_u64_(sig, static_cast<std::uint64_t>(n.id.x));
      sig = mix_u64_(sig, n.gen);
    }

    if (sig == gpu.normals_sig)
      continue;

    std::vector<tiles::Mesh_terrain> copies;
    copies.reserve(nbrs.size());
    for (const Nbr& n : nbrs)
      copies.push_back(*n.mesh);

    submit_cpu_stitch_(gpu, sig, std::move(copies));
  }
}

void Globe_renderer::submit_cpu_stitch_(Gpu_tile& gpu, std::uint64_t sig, std::vector<tiles::Mesh_terrain> neighbors)
{
  if (gpu.pending_stitch_job != 0)
    return;

  const std::uint64_t job_id = m_mesh_job_seq++;
  gpu.pending_stitch_job     = job_id;

  auto result       = std::make_shared<Cpu_stitch>();
  result->job_id    = job_id;
  result->id        = gpu.id;
  result->mesh_gen  = gpu.mesh_gen;
  result->sig       = sig;
  result->mesh      = gpu.cpu_mesh;
  result->neighbors = std::move(neighbors);

  m_imagery.cpu_jobs().submit(
      [result]()
      {
        std::vector<const tiles::Mesh_terrain*> ptrs;
        ptrs.reserve(result->neighbors.size());
        for (const tiles::Mesh_terrain& n : result->neighbors)
          ptrs.push_back(&n);

        const tiles::Mesh_terrain* const* nptr = ptrs.empty() ? nullptr : ptrs.data();
        tiles::apply_smooth_normals(result->mesh, nptr, static_cast<int>(ptrs.size()));
      },
      [this, result]() { m_pending_stitches.push_back(std::move(*result)); });
}

bool Globe_renderer::apply_cpu_stitch_(Cpu_stitch&& job)
{
  auto it = m_gpu_tiles.find(job.id);
  if (it == m_gpu_tiles.end())
    return false;
  else if (it->second.pending_stitch_job != job.job_id)
    return false;
  else
  {
    Gpu_tile& gpu          = it->second;
    gpu.pending_stitch_job = 0;
    if (gpu.mesh_gen != job.mesh_gen || gpu.cpu_mesh.vertices.size() != job.mesh.vertices.size())
      return false;
    else
    {
      gpu.cpu_mesh.vertices = std::move(job.mesh.vertices);
      upload_tile_vertices_(gpu);
      gpu.normals_sig = job.sig;
      return true;
    }
  }
}

void Globe_renderer::apply_pending_meshes_(int& budget)
{
  while (budget > 0 && !m_pending_meshes.empty())
  {
    Cpu_mesh job = std::move(m_pending_meshes.front());
    m_pending_meshes.pop_front();
    if (apply_cpu_mesh_(std::move(job)))
      --budget;
  }
}

void Globe_renderer::apply_pending_stitches_(int& budget)
{
  while (budget > 0 && !m_pending_stitches.empty())
  {
    Cpu_stitch job = std::move(m_pending_stitches.front());
    m_pending_stitches.pop_front();
    if (apply_cpu_stitch_(std::move(job)))
      --budget;
  }
}

void Globe_renderer::submit_cpu_mesh_(Gpu_tile& gpu, const geo::Tile_id& id, const tiles::Tile_render_source& elev_src,
                                      const tiles::Elevation_tile* elev_ptr, const geo::Tile_uv_rect& elev_uv, int mesh_res)
{
  const geo::Tile_id elev_sid = elev_ptr ? elev_src.source_id : geo::Tile_id{};
  if (gpu.pending_mesh_job != 0 && gpu.pending_mesh_res == mesh_res && gpu.pending_elev_src == elev_sid)
    return;

  const std::uint64_t job_id = m_mesh_job_seq++;
  gpu.pending_mesh_job       = job_id;
  gpu.pending_mesh_res       = mesh_res;
  gpu.pending_elev_src       = elev_sid;

  Cpu_mesh job;
  job.job_id              = job_id;
  job.id                  = id;
  job.mesh_res            = mesh_res;
  job.elevation_source    = elev_sid;
  job.elevation_request   = elev_src.request_id;
  job.has_elevation       = elev_ptr != nullptr;
  job.has_exact_elevation = job.has_elevation && !elev_src.is_fallback;

  std::shared_ptr<const tiles::Elevation_tile> elev_hold;
  if (elev_src.data && elev_src.data->decoded_elev)
    elev_hold = elev_src.data->decoded_elev;

  if (job.has_elevation)
    bind_elevation_cache_(gpu, true, elev_sid, job.elevation_request, job.has_exact_elevation);

  auto result = std::make_shared<Cpu_mesh>(std::move(job));

  m_imagery.cpu_jobs().submit(
      [id, mesh_res, elev_uv, elev_hold, result]()
      {
        const tiles::Elevation_tile* e = elev_hold ? elev_hold.get() : nullptr;
        result->mesh                   = tiles::build_mesh_terrain(id, e, mesh_res, elev_uv);
      },
      [this, result]() { m_pending_meshes.push_back(std::move(*result)); });
}

bool Globe_renderer::apply_cpu_mesh_(Cpu_mesh&& job)
{
  auto it = m_gpu_tiles.find(job.id);
  if (it == m_gpu_tiles.end())
    return false;

  Gpu_tile& gpu = it->second;
  if (gpu.pending_mesh_job != job.job_id)
    return false;

  if (!m_apply_elevation && job.has_elevation)
  {
    gpu.pending_mesh_job = 0;
    gpu.pending_mesh_res = 0;
    gpu.pending_elev_src = {};
    bind_elevation_cache_(gpu, false, {}, {}, false);
    return false;
  }
  else
  {
    write_tile_mesh_(gpu, std::move(job.mesh), job.mesh_res);
    bind_elevation_cache_(gpu, job.has_elevation, job.elevation_source, job.elevation_request, job.has_exact_elevation);
    gpu.pending_mesh_job   = 0;
    gpu.pending_mesh_res   = 0;
    gpu.pending_elev_src   = {};
    gpu.pending_stitch_job = 0;
    return true;
  }
}

void Globe_renderer::bind_elevation_cache_(Gpu_tile& gpu, bool has_elev, const geo::Tile_id& source,
                                           const geo::Tile_id& request, bool exact)
{
  if (gpu.has_elevation && (!has_elev || gpu.elevation_source != source))
    m_imagery.unpin(tiles::Tile_key{tiles::Tile_layer::Elevation, gpu.elevation_source});

  if (has_elev && (!gpu.has_elevation || gpu.elevation_source != source))
    m_imagery.pin(tiles::Tile_key{tiles::Tile_layer::Elevation, source});

  gpu.has_elevation       = has_elev;
  gpu.has_exact_elevation = has_elev && exact;
  gpu.elevation_source    = has_elev ? source : geo::Tile_id{};
  gpu.elevation_request   = request;
}

bool Globe_renderer::rebuild_tile_(const geo::Tile_id& id)
{
  tiles::Tile_key           img_key{tiles::Tile_layer::Imagery, id};
  tiles::Tile_render_source src = m_imagery.find_render_source(img_key);

  tiles::Tile_key           elev_key{tiles::Tile_layer::Elevation, tiles::elevation_request_id(id, m_elevation_lod_multiplier)};
  tiles::Tile_render_source elev_src{};
  const tiles::Elevation_tile* elev_ptr = nullptr;
  geo::Tile_uv_rect            elev_uv  = {};
  if (m_apply_elevation)
  {
    elev_src = m_imagery.find_render_source(elev_key);
    if (elev_src.data && elev_src.data->decoded_elev && !elev_src.data->decoded_elev->heights_m.empty())
    {
      elev_ptr = elev_src.data->decoded_elev.get();
      elev_uv  = geo::tile_uv_rect_in_ancestor(id, elev_src.source_id);
    }
  }

  const int mesh_res = tiles::elevation_mesh_res(id, elev_key.id);

  auto      git      = m_gpu_tiles.find(id);
  Gpu_tile* existing = (git != m_gpu_tiles.end()) ? &git->second : nullptr;

  const bool can_reuse_tex = existing && existing->has_imagery && src.data && existing->imagery_source == src.source_id;

  WGPUTexture              borrowed_tex   = nullptr;
  const tiles::Image_rgba* img_ptr        = nullptr;
  bool                     have_new_image = false;
  if (src.data && !can_reuse_tex)
  {
    if (src.is_fallback)
    {
      auto ait = m_gpu_tiles.find(src.source_id);
      if (ait != m_gpu_tiles.end() && ait->second.has_imagery && ait->second.texture &&
          ait->second.imagery_source == src.source_id)
        borrowed_tex = ait->second.texture;
    }

    if (!borrowed_tex && !src.data->decoded_img.rgba.empty())
      img_ptr = &src.data->decoded_img;

    if (img_ptr)
      have_new_image = true;
  }

  const bool         have_elev    = elev_ptr != nullptr;
  const geo::Tile_id elev_src_id  = have_elev ? elev_src.source_id : geo::Tile_id{};
  const bool         keep_old_tex = existing && existing->has_imagery && can_reuse_tex;

  bool want_new_mesh = true;
  if (existing)
  {
    if (!m_apply_elevation)
      want_new_mesh = existing->has_elevation || existing->mesh_res != mesh_res;
    else
    {
      const bool elev_same = existing->mesh_res == mesh_res && existing->has_elevation == have_elev &&
                             existing->elevation_source == elev_src_id && existing->elevation_request == elev_key.id;
      want_new_mesh = !elev_same;
      if (want_new_mesh && !have_elev && existing->has_elevation)
        want_new_mesh = false;
    }
  }

  if (existing && !want_new_mesh && !have_new_image && !borrowed_tex)
    return false;

  if (!existing)
  {
    Gpu_tile created;
    created.id = id;
    git        = m_gpu_tiles.emplace(id, std::move(created)).first;
    existing   = &git->second;
  }
  Gpu_tile& gpu = *existing;

  if (!gpu.uniform_buffer)
  {
    WGPUBufferDescriptor ubo = {};
    ubo.usage                = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    ubo.size                 = sizeof(Uniforms);
    gpu.uniform_buffer       = wgpuDeviceCreateBuffer(m_device, &ubo);
  }

  const bool ancestor_mesh = m_apply_elevation && has_elevated_gpu_ancestor_(id);

  // Do not upload a sea-level mesh when a parent GPU tile already covers this area -- the
  // draw list keeps that ancestor until elevation (decoded exact or ancestor grid) is ready.
  if (want_new_mesh && (have_elev || !ancestor_mesh))
    submit_cpu_mesh_(gpu, id, elev_src, elev_ptr, elev_uv, mesh_res);

  bool texture_changed = false;
  if (borrowed_tex)
  {
    if (gpu.texture != borrowed_tex)
    {
      if (gpu.texture_view)
      {
        wgpuTextureViewRelease(gpu.texture_view);
        gpu.texture_view = nullptr;
      }
      if (gpu.texture)
      {
        wgpuTextureRelease(gpu.texture);
        gpu.texture = nullptr;
      }
      wgpuTextureAddRef(borrowed_tex);
      gpu.texture      = borrowed_tex;
      gpu.texture_view = wgpuTextureCreateView(gpu.texture, nullptr);
      texture_changed  = true;
    }
    gpu.has_imagery       = true;
    gpu.has_exact_imagery = !src.is_fallback;
    gpu.imagery_source    = src.source_id;
  }
  else if (have_new_image && img_ptr)
  {
    const tiles::Image_rgba& image = *img_ptr;
    if (gpu.texture_view)
    {
      wgpuTextureViewRelease(gpu.texture_view);
      gpu.texture_view = nullptr;
    }
    if (gpu.texture)
    {
      wgpuTextureRelease(gpu.texture);
      gpu.texture = nullptr;
    }

    WGPUTextureDescriptor td = {};
    td.usage                 = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    td.dimension             = WGPUTextureDimension_2D;
    td.size                  = {static_cast<std::uint32_t>(image.width), static_cast<std::uint32_t>(image.height), 1};
    // Source bytes (JPEG/PNG) are sRGB-gamma-encoded. Only decode on sample (sRGB texture
    // format) when the swapchain itself is sRGB, so the GPU's automatic re-encode on store
    // round-trips correctly; on a non-sRGB swapchain (e.g. typical browser WebGPU canvases),
    // decoding here without a matching re-encode washes/banding the image instead of fixing it.
    td.format        = tile_texture_format_();
    td.mipLevelCount = 1;
    td.sampleCount   = 1;
    gpu.texture      = wgpuDeviceCreateTexture(m_device, &td);

    WGPUTexelCopyTextureInfo dst     = {};
    dst.texture                      = gpu.texture;
    dst.aspect                       = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout = {};
    layout.bytesPerRow               = static_cast<std::uint32_t>(image.width * 4);
    layout.rowsPerImage              = static_cast<std::uint32_t>(image.height);
    WGPUExtent3D extent              = td.size;
    wgpuQueueWriteTexture(m_queue, &dst, image.rgba.data(), image.rgba.size(), &layout, &extent);
    gpu.texture_view      = wgpuTextureCreateView(gpu.texture, nullptr);
    gpu.has_imagery       = true;
    gpu.has_exact_imagery = !src.is_fallback;
    gpu.imagery_source    = src.source_id;
    texture_changed       = true;
  }
  else if (!keep_old_tex && gpu.texture && !src.data)
  {
    if (gpu.texture_view)
    {
      wgpuTextureViewRelease(gpu.texture_view);
      gpu.texture_view = nullptr;
    }
    wgpuTextureRelease(gpu.texture);
    gpu.texture           = nullptr;
    gpu.has_imagery       = false;
    gpu.has_exact_imagery = false;
    gpu.imagery_source    = {};
    texture_changed       = true;
  }

  WGPUTextureView tex_view = gpu.texture_view ? gpu.texture_view : m_placeholder_view;
  if (!gpu.bind_group || texture_changed)
  {
    if (gpu.bind_group)
    {
      wgpuBindGroupRelease(gpu.bind_group);
      gpu.bind_group = nullptr;
    }
    WGPUBindGroupEntry bg_entries[3] = {};
    bg_entries[0].binding            = 0;
    bg_entries[0].buffer             = gpu.uniform_buffer;
    bg_entries[0].size               = sizeof(Uniforms);
    bg_entries[1].binding            = 1;
    bg_entries[1].sampler            = m_sampler;
    bg_entries[2].binding            = 2;
    bg_entries[2].textureView        = tex_view;

    WGPUBindGroupDescriptor bg_desc = {};
    bg_desc.layout                  = m_bind_group_layout;
    bg_desc.entryCount              = 3;
    bg_desc.entries                 = bg_entries;
    gpu.bind_group                  = wgpuDeviceCreateBindGroup(m_device, &bg_desc);
  }

  return true;
}

bool Globe_renderer::has_elevated_gpu_ancestor_(const geo::Tile_id& id) const
{
  geo::Tile_id a = id;
  while (a.z > 0)
  {
    a       = geo::parent_tile(a);
    auto it = m_gpu_tiles.find(a);
    if (it != m_gpu_tiles.end() && it->second.has_elevation && it->second.bind_group && it->second.index_count > 0)
      return true;
  }
  return false;
}

bool Globe_renderer::gpu_tile_ready_to_draw_(const Gpu_tile& t, const geo::Tile_id& id) const
{
  if (!t.bind_group || t.index_count == 0)
    return false;
  // Sea-level mesh under an elevated parent: keep the parent until this tile has heights.
  if (m_apply_elevation && !t.has_elevation && has_elevated_gpu_ancestor_(id))
    return false;
  else
    return true;
}

void Globe_renderer::build_draw_list_()
{
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready;
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> exact;
  ready.reserve(m_gpu_tiles.size());
  exact.reserve(m_gpu_tiles.size());
  for (const auto& kv : m_gpu_tiles)
  {
    if (!gpu_tile_ready_to_draw_(kv.second, kv.first))
      continue;
    else
    {
      ready.insert(kv.first);
      // Exact = this tile's own pixels, and heights when elevation is on. A fallback
      // parent mesh (borrowed ancestor texture and/or sea-level grid) must not hide
      // finer GPU children that are already drawable.
      if (!kv.second.has_exact_imagery)
        continue;
      else if (m_apply_elevation && !kv.second.has_elevation)
        continue;
      else
        exact.insert(kv.first);
    }
  }
  m_draw = gpu_draw_ids(m_visible, ready, exact);
}

void Globe_renderer::evict_invisible_()
{
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> keep(m_visible.begin(), m_visible.end());
  static std::uint64_t                                s_use_stamp = 0;
  ++s_use_stamp;
  for (const geo::Tile_id& id : m_visible)
  {
    auto it = m_gpu_tiles.find(id);
    if (it != m_gpu_tiles.end())
      it->second.last_used = s_use_stamp;
  }

  // m_draw includes ancestor fallbacks and exact descendants of selected tiles that are
  // not exact yet. Pin those GPU meshes so zoom-out / rotate does not LRU-drop them.
  for (const geo::Tile_id& id : m_draw)
  {
    keep.insert(id);
    auto it = m_gpu_tiles.find(id);
    if (it != m_gpu_tiles.end())
      it->second.last_used = s_use_stamp;
  }

  // Keep recently used GPU tiles around the view so panning does not rebuild them every frame.
  const int visible_n = static_cast<int>(m_visible.size());
  const int cap       = std::min(512, std::max(128, visible_n * 2));
  if (static_cast<int>(m_gpu_tiles.size()) <= cap)
    return;

  struct Cand
  {
    std::uint64_t used = 0;
    geo::Tile_id  id{};
  };
  std::vector<Cand> drop;
  drop.reserve(m_gpu_tiles.size());
  for (const auto& kv : m_gpu_tiles)
  {
    if (keep.find(kv.first) == keep.end())
      drop.push_back(Cand{kv.second.last_used, kv.first});
  }
  std::sort(drop.begin(), drop.end(), [](const Cand& a, const Cand& b) { return a.used < b.used; });

  int need = static_cast<int>(m_gpu_tiles.size()) - cap;
  for (const Cand& c : drop)
  {
    if (need <= 0)
      break;
    auto it = m_gpu_tiles.find(c.id);
    if (it == m_gpu_tiles.end())
      continue;
    release_gpu_tile_(it->second);
    m_gpu_tiles.erase(it);
    --need;
  }
}
} // namespace globe

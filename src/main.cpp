// flightsim: ECEF globe (ImGui + GLFW + WebGPU + ArcGIS tiles).
// Native: wgpu-native or Dawn. Emscripten: emdawnwebgpu.
// Emscripten HiDPI: see third_party/imgui/PATCHES.md (imgui#7519).

#include "globe_camera.h"
#include "camera_path.h"
#include "constants.h"
#include "globe_renderer.h"
#include "hist_viewport.h"
#include "basemap_config.h"
#include "config_download.h"
#include "tile_store.h"
#include "tile_manifest.h"
#include "prefs_cache.h"
#include "prefs_session.h"
#include "prefs_ui.h"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_wgpu.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <GLFW/glfw3.h>
#include <webgpu/webgpu.h>

#if defined(IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
#include <webgpu/webgpu_cpp.h>
#endif

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#if defined(_MSC_VER) && (_MSC_VER >= 1900) && !defined(IMGUI_DISABLE_WIN32_FUNCTIONS)
#pragma comment(lib, "legacy_stdio_definitions")
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#include "emscripten/emscripten_mainloop_stub.h"

namespace
{
std::string g_cam_path_load_text;
bool        g_cam_path_load_ready = false;
std::string g_tile_manifest_load_text;
bool        g_tile_manifest_load_ready = false;
} // namespace

EM_JS(void, flightsim_camera_path_download, (const char* name, const char* text), {
  const n    = UTF8ToString(name);
  const t    = UTF8ToString(text);
  const blob = new Blob([t],
                        {
                          type:
                            "text/plain"
                        });
  const a    = document.createElement("a");
  a.href     = URL.createObjectURL(blob);
  a.download = n;
  a.click();
  URL.revokeObjectURL(a.href);
});

EM_JS(void, flightsim_camera_path_pick_file, (), {
  const input    = document.createElement("input");
  input.type     = "file";
  input.accept   = ".txt,text/plain";
  input.onchange = function(e)
  {
    const f = e.target.files[0];
    if (!f)
      return;
    const r  = new FileReader();
    r.onload = function()
    {
      const s = r.result ? String(r.result) : "";
      const n = lengthBytesUTF8(s) + 1;
      const p = _malloc(n);
      stringToUTF8(s, p, n);
      Module._flightsim_camera_path_on_file(p);
      _free(p);
    };
    r.readAsText(f);
  };
  input.click();
});

EM_JS(void, flightsim_tile_manifest_pick_file, (), {
  const input    = document.createElement("input");
  input.type     = "file";
  input.accept   = ".txt,text/plain";
  input.onchange = function(e)
  {
    const f = e.target.files[0];
    if (!f)
      return;
    const r  = new FileReader();
    r.onload = function()
    {
      const s = r.result ? String(r.result) : "";
      const n = lengthBytesUTF8(s) + 1;
      const p = _malloc(n);
      stringToUTF8(s, p, n);
      Module._flightsim_tile_manifest_on_file(p);
      _free(p);
    };
    r.readAsText(f);
  };
  input.click();
});

extern "C" EMSCRIPTEN_KEEPALIVE void flightsim_camera_path_on_file(const char* text)
{
  g_cam_path_load_text  = text ? text : "";
  g_cam_path_load_ready = true;
}

extern "C" EMSCRIPTEN_KEEPALIVE void flightsim_tile_manifest_on_file(const char* text)
{
  g_tile_manifest_load_text  = text ? text : "";
  g_tile_manifest_load_ready = true;
}
#endif

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace
{
WGPUInstance             g_instance       = nullptr;
WGPUDevice               g_device         = nullptr;
WGPUSurface              g_surface        = nullptr;
WGPUQueue                g_queue          = nullptr;
WGPUSurfaceConfiguration g_surface_config = {};
int                      g_surface_width  = 1280;
int                      g_surface_height = 800;
GLFWwindow*              g_session_window = nullptr;
camera::Globe_camera*    g_session_cam    = nullptr;
int                      g_restore_x      = 0;
int                      g_restore_y      = 0;
int                      g_restore_w      = 1280;
int                      g_restore_h      = 800;

void                            glfw_error_callback_(int error, const char* description);
void                            clamp_session_window_(ui::Session_prefs& p);
void                            fill_session_prefs_(ui::Session_prefs& p);
void                            save_session_prefs_();
#ifdef __EMSCRIPTEN__
const char*                     session_beforeunload_(int event_type, const void* reserved, void* userdata);
#endif
void                            resize_surface_(int width, int height);
bool                            init_wgpu_(GLFWwindow* window);
void                            imgui_prop_row_(const char* name, const char* value, const char* tip);
bool                            draw_curve_editor_(hist::Rgb_curves& curves, int channel, int& drag_idx);
void                            save_request_log_(globe::Globe_renderer& renderer, std::string& status);
std::vector<tiles::Basemap_def> load_basemaps_or_default_();
bool   pick_surface_(camera::Globe_camera& cam, globe::Globe_renderer& renderer, double x, double y, double vw, double vh,
                     glm::dvec3& hit);
bool   pick_orbit_tilt_pivot_(camera::Globe_camera& cam, globe::Globe_renderer& renderer, double x, double y, double vw,
                              double vh, glm::dvec3& hit);
float  key_nav_dt_(const ImGuiIO& io);
double key_nav_alt_scale_(double range_m);
void   set_fpv_mouse_capture_(GLFWwindow* window, ImGuiIO& io, bool captured);
void   gamepad_stick_deadzone_(float x, float y, float dz, float& ox, float& oy);
float  gamepad_trigger_01_(float axis, float dz);
bool   poll_gamepad_(GLFWgamepadstate& out);
#ifndef __EMSCRIPTEN__
WGPUSurface create_wgpu_surface_(const WGPUInstance& instance, GLFWwindow* window);
#endif
} // namespace

int main(int argc, char** argv)
{
  glfwSetErrorCallback(glfw_error_callback_);
  if (!glfwInit())
    return 1;

  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
#ifndef __EMSCRIPTEN__
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
#endif

  float main_scale = ImGui_ImplGlfw_GetContentScaleForMonitor(glfwGetPrimaryMonitor());
  g_surface_width  = static_cast<int>(1280 * main_scale);
  g_surface_height = static_cast<int>(800 * main_scale);

  ui::Session_prefs session_prefs;
  {
    std::string session_err;
    ui::session_prefs_load(session_prefs, session_err);
  }
#ifndef __EMSCRIPTEN__
  if (session_prefs.has_window)
  {
    clamp_session_window_(session_prefs);
    g_surface_width  = session_prefs.window_w;
    g_surface_height = session_prefs.window_h;
  }
#endif

  GLFWwindow* window = glfwCreateWindow(g_surface_width, g_surface_height, "flightsim", nullptr, nullptr);
  if (!window)
    return 1;

  g_session_window = window;
#ifndef __EMSCRIPTEN__
  if (session_prefs.has_window)
  {
    glfwSetWindowPos(window, session_prefs.window_x, session_prefs.window_y);
    if (session_prefs.maximized)
      glfwMaximizeWindow(window);
  }
  glfwGetWindowPos(window, &g_restore_x, &g_restore_y);
  glfwGetWindowSize(window, &g_restore_w, &g_restore_h);
  if (session_prefs.has_window)
  {
    g_restore_x = session_prefs.window_x;
    g_restore_y = session_prefs.window_y;
    g_restore_w = session_prefs.window_w;
    g_restore_h = session_prefs.window_h;
  }
#endif

  if (!init_wgpu_(window))
  {
    std::fprintf(stderr, "Failed to initialize WebGPU\n");
    glfwDestroyWindow(window);
    glfwTerminate();
    return 1;
  }

  glfwShowWindow(window);

  // Style / font DPI scale (logical pixels). Do not fold devicePixelRatio into this on
  // Emscripten+contrib.glfw3: DisplaySize is CSS pixels and FramebufferScale already
  // carries DPR (rasterizer density). Multiplying FontScaleDpi by DPR made WASM text larger
  // than native. (The physical-pixel canvas patch in imgui_impl_glfw only applies to
  // -sUSE_GLFW=3 / EMSCRIPTEN_USE_EMBEDDED_GLFW3, not --use-port=contrib.glfw3.)
#ifdef __EMSCRIPTEN__
  main_scale = 1.0f;
#else
  {
    float xscale = 1.0f, yscale = 1.0f;
    glfwGetWindowContentScale(window, &xscale, &yscale);
    main_scale = (xscale > yscale) ? xscale : yscale;
  }
  if (main_scale < 1.0f)
    main_scale = 1.0f;
#endif

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  // Multi-viewport is not supported by imgui_impl_wgpu yet.
#ifndef __EMSCRIPTEN__
  io.ConfigDpiScaleFonts = true;
#endif

  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
  style.ScaleAllSizes(main_scale);
  style.FontScaleDpi = main_scale;

  ImGui_ImplGlfw_InitForOther(window, true);
#ifdef __EMSCRIPTEN__
  ImGui_ImplGlfw_InstallEmscriptenCallbacks(window, "#canvas");
  io.IniFilename = nullptr;
#else
  {
    static std::string imgui_ini_path = ui::session_prefs_imgui_path();
    std::error_code    imgui_ec;
    std::filesystem::create_directories(std::filesystem::path(imgui_ini_path).parent_path(), imgui_ec);
    io.IniFilename = imgui_ini_path.c_str();
  }
#endif

  ImGui_ImplWGPU_InitInfo init_info;
  init_info.Device             = g_device;
  init_info.NumFramesInFlight  = 3;
  init_info.RenderTargetFormat = g_surface_config.format;
  init_info.DepthStencilFormat = globe::Globe_renderer::depth_attachment_format();
  ImGui_ImplWGPU_Init(&init_info);

  // Same typeface as WASM (DroidSans). Size is logical px; FontScaleDpi handles HiDPI.
  constexpr float c_imgui_base_font_size_px = 12.0f;
  ImFont*         font                      = nullptr;
#ifdef __EMSCRIPTEN__
  (void)argc;
  (void)argv;
  font = io.Fonts->AddFontFromFileTTF("/DroidSans.ttf", c_imgui_base_font_size_px);
#else
  std::vector<std::filesystem::path> font_candidates;
  font_candidates.emplace_back("DroidSans.ttf");

#if defined(_WIN32)
  {
    wchar_t module_path[MAX_PATH] = {};
    DWORD   n                     = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (n > 0 && n < MAX_PATH)
      font_candidates.emplace_back(std::filesystem::path(module_path).parent_path() / "DroidSans.ttf");
  }
#endif
  if (argc > 0 && argv[0] != nullptr)
  {
    try
    {
      std::filesystem::path exe_dir = std::filesystem::path(argv[0]).parent_path();
      if (!exe_dir.empty())
        font_candidates.emplace_back(exe_dir / "DroidSans.ttf");
    }
    catch (...)
    {
    }
  }
#ifdef EMGUI_FONT_DIR
  font_candidates.emplace_back(std::filesystem::path(EMGUI_FONT_DIR) / "DroidSans.ttf");
#endif
  font_candidates.emplace_back("third_party/imgui/fonts/DroidSans.ttf");
  font_candidates.emplace_back("../third_party/imgui/fonts/DroidSans.ttf");
  font_candidates.emplace_back("../../third_party/imgui/fonts/DroidSans.ttf");

  for (const auto& candidate : font_candidates)
  {
    try
    {
      if (!std::filesystem::exists(candidate))
        continue;
      font = io.Fonts->AddFontFromFileTTF(candidate.string().c_str(), c_imgui_base_font_size_px);
      if (font)
      {
        std::fprintf(stderr, "Loaded UI font: %s\n", candidate.string().c_str());
        break;
      }
    }
    catch (...)
    {
    }
  }
#endif

  if (!font)
  {
    // Prefer ImGui's embedded scalable sans over the classic ProggyClean bitmap font.
    std::fprintf(stderr, "DroidSans.ttf not found; using ImGui default vector font\n");
    font = io.Fonts->AddFontDefaultVector();
  }

  globe::Globe_renderer renderer;
  std::string           render_error;
  if (!renderer.init(g_device, g_surface_config.format, render_error))
  {
    std::fprintf(stderr, "Globe renderer init failed: %s\n", render_error.c_str());
    return 1;
  }
  renderer.resize(g_surface_width, g_surface_height);
  renderer.set_basemap_catalog(load_basemaps_or_default_());

  hist::Viewport_hist viewport_hist;
  std::string         hist_error;
  if (!viewport_hist.init(g_device, g_surface_config.format, globe::Globe_renderer::depth_attachment_format(), hist_error))
  {
    std::fprintf(stderr, "Histogram init failed: %s\n", hist_error.c_str());
    return 1;
  }

  camera::Globe_camera camera;
  g_session_cam = &camera;
  if (session_prefs.has_pose)
    camera.set_pose(session_prefs.eye, session_prefs.target, session_prefs.up);
  camera::Camera_path cam_path;
  std::string         cam_path_status;

  bool   show_demo        = false;
  bool   show_flightsim   = true;
  bool   show_camera      = true;
  bool   show_stats       = true;
  bool   show_cache       = true;
  bool   show_hist        = true;
  bool   hist_log         = false;
  bool   show_ui          = true;
  bool   fit_pending      = false;
  bool   show_curve[hist::c_hist_channels]     = {true, true, true};
  int    curves_drag_idx[hist::c_hist_channels] = {-1, -1, -1};
  hist::Rgb_curves rgb_curves;
  bool   show_clouds         = true;
  bool   show_osm_buildings  = true;
  bool   hide_ram         = true;
  bool   arrow_keys_pan   = true;
  float  keyboard_speed   = 0.65f;
  int    camera_nav_mode  = 0; // 0 = Orbit (surface pick), 1 = FPV (mouse look + WASD)
  bool   fpv_captured     = false;
  bool   fpv_look_skip    = false;
  bool   arcball_dragging = false;
  bool   tilt_dragging    = false;
  bool   zoom_dragging    = false;
  bool   pad_tilt_active  = false;
  ImVec2 arcball_prev{0.0f, 0.0f};
  ImVec2 tilt_prev{0.0f, 0.0f};

  {
    tiles::Cache_prefs prefs;
    std::string        err;
    if (tiles::cache_prefs_load(prefs, err))
    {
      hide_ram = prefs.hide_ram;
      renderer.set_tally_totals_enabled(prefs.totals);
      renderer.set_disk_cache_enabled(prefs.disk);
      renderer.set_disk_cache_max_bytes(prefs.disk_bytes);
      renderer.set_max_concurrent_downloads(prefs.workers);
      renderer.set_max_gpu_uploads_per_frame(prefs.gpu_uploads);
    }
  }

  auto save_cache_prefs_ = [&]()
  {
    tiles::Cache_prefs p;
    p.totals      = renderer.tally_totals_enabled();
    p.hide_ram    = hide_ram;
    p.disk        = renderer.disk_cache_enabled();
    p.disk_bytes  = renderer.disk_cache_max_bytes();
    p.workers     = renderer.max_concurrent_downloads();
    p.gpu_uploads = renderer.max_gpu_uploads_per_frame();
    std::string err;
    tiles::cache_prefs_save(p, err);
  };

  ui::Ui_prefs ui_prefs;
  ui_prefs.rounding    = style.WindowRounding;
  ui_prefs.frame_pad   = style.FramePadding.x;
  ui_prefs.window_fill = style.Colors[ImGuiCol_WindowBg].w;
  {
    ui::Ui_prefs loaded;
    std::string  ui_err;
    if (ui::ui_prefs_load(loaded, ui_err))
      ui_prefs = loaded;
  }

  auto save_ui_prefs_ = [&]()
  {
    std::string err;
    ui::ui_prefs_save(ui_prefs, err);
  };

  auto apply_ui_prefs_ = [&]()
  {
    ui::clamp_ui_prefs(ui_prefs);
    ImGuiStyle& st = ImGui::GetStyle();
    st.Alpha           = ui_prefs.ui_alpha;
    st.WindowRounding  = ui_prefs.rounding;
    st.ChildRounding   = ui_prefs.rounding;
    st.FrameRounding   = ui_prefs.rounding;
    st.GrabRounding    = ui_prefs.rounding;
    st.FramePadding    = ImVec2(ui_prefs.frame_pad, ui_prefs.frame_pad * 0.75f);
    st.Colors[ImGuiCol_WindowBg].w = ui_prefs.window_fill;
    st.Colors[ImGuiCol_ChildBg].w  = ui_prefs.window_fill;
    st.Colors[ImGuiCol_PopupBg].w  = ui_prefs.window_fill;
  };

  apply_ui_prefs_();

#ifdef __EMSCRIPTEN__
  emscripten_set_beforeunload_callback(nullptr, session_beforeunload_);
  EMSCRIPTEN_MAINLOOP_BEGIN
#else
  while (!glfwWindowShouldClose(window))
#endif
  {
    glfwPollEvents();
#ifndef __EMSCRIPTEN__
    if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) == 0 && glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == 0)
    {
      glfwGetWindowPos(window, &g_restore_x, &g_restore_y);
      glfwGetWindowSize(window, &g_restore_w, &g_restore_h);
    }
#endif
    if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0)
    {
      ImGui_ImplGlfw_Sleep(10);
      continue;
    }

    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width != g_surface_width || height != g_surface_height)
      resize_surface_(width, height);

    WGPUSurfaceTexture surface_texture;
    wgpuSurfaceGetCurrentTexture(g_surface, &surface_texture);
    if (ImGui_ImplWGPU_IsSurfaceStatusError(surface_texture.status))
    {
      std::fprintf(stderr, "Unrecoverable surface texture status=%#.8x\n", surface_texture.status);
      break;
    }

    if (ImGui_ImplWGPU_IsSurfaceStatusSubOptimal(surface_texture.status))
    {
      if (surface_texture.texture)
        wgpuTextureRelease(surface_texture.texture);
      if (width > 0 && height > 0)
        resize_surface_(width, height);
      continue;
    }

    if (!arrow_keys_pan)
      io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    else
      io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;

    set_fpv_mouse_capture_(window, io, fpv_captured && camera_nav_mode == 1 && !cam_path.replaying());

    ImGui_ImplWGPU_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    apply_ui_prefs_();

#ifdef __EMSCRIPTEN__
    if (g_cam_path_load_ready)
    {
      g_cam_path_load_ready = false;
      std::string err;
      if (cam_path.from_text(g_cam_path_load_text, err))
        cam_path_status = "Loaded " + std::to_string(cam_path.sample_count()) + " samples";
      else
        cam_path_status = err;
    }
    if (g_tile_manifest_load_ready)
    {
      g_tile_manifest_load_ready = false;
      tiles::Tile_manifest man;
      std::string          err;
      if (man.from_text(g_tile_manifest_load_text, err))
      {
        renderer.start_disk_ensure(std::move(man.urls));
        const tiles::Disk_ensure_stats es = renderer.disk_ensure_stats();
        cam_path_status                   = "Ensuring " + std::to_string(es.total) + " tiles in disk cache";
      }
      else
        cam_path_status = err;
    }
#endif

    if (ImGui::BeginMainMenuBar())
    {
      if (ImGui::BeginMenu("View"))
      {
        ImGui::MenuItem("flightsim", nullptr, &show_flightsim);
        ImGui::MenuItem("camera", nullptr, &show_camera);
        ImGui::MenuItem("Stats", nullptr, &show_stats);
        ImGui::MenuItem("cache", nullptr, &show_cache);
        ImGui::MenuItem("histogram", nullptr, &show_hist);
        ImGui::MenuItem("UI", nullptr, &show_ui);
        ImGui::MenuItem("curve R", nullptr, &show_curve[0]);
        ImGui::MenuItem("curve G", nullptr, &show_curve[1]);
        ImGui::MenuItem("curve B", nullptr, &show_curve[2]);
        ImGui::MenuItem("clouds", nullptr, &show_clouds);
        ImGui::MenuItem("osm buildings", nullptr, &show_osm_buildings);
        ImGui::Separator();
        ImGui::MenuItem("ImGui Demo", nullptr, &show_demo);
        ImGui::EndMenu();
      }
      ImGui::EndMainMenuBar();
    }

    const bool fpv_mode = (camera_nav_mode == 1);
    if (!fpv_mode || cam_path.replaying())
    {
      if (fpv_captured)
      {
        fpv_captured  = false;
        fpv_look_skip = false;
        set_fpv_mouse_capture_(window, io, false);
      }
    }

    // FPV: click the view to capture the mouse (Esc releases); look follows mouse.
    if (fpv_mode && !cam_path.replaying())
    {
      if (tilt_dragging)
        camera.end_tilt();
      if (zoom_dragging)
        camera.end_zoom();
      if (arcball_dragging)
        camera.end_arcball();
      if (pad_tilt_active)
        camera.end_tilt();
      arcball_dragging = false;
      tilt_dragging    = false;
      zoom_dragging    = false;
      pad_tilt_active  = false;

      if (ImGui::IsKeyPressed(ImGuiKey_Escape))
      {
        fpv_captured  = false;
        fpv_look_skip = false;
        set_fpv_mouse_capture_(window, io, false);
      }
      else if (!fpv_captured && !io.WantCaptureMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
      {
        fpv_captured  = true;
        fpv_look_skip = true;
        set_fpv_mouse_capture_(window, io, true);
      }

      if (fpv_captured)
      {
        if (fpv_look_skip)
          fpv_look_skip = false;
        else
        {
          constexpr double c_fpv_look_rad_per_pixel = 0.0025;
          const double     dx                       = static_cast<double>(io.MouseDelta.x) * c_fpv_look_rad_per_pixel;
          const double     dy                       = static_cast<double>(-io.MouseDelta.y) * c_fpv_look_rad_per_pixel;
          if (io.KeyCtrl)
          {
            camera.roll_about_radial(dx);
            camera.look_fpv(0.0, dy);
          }
          else
            camera.look_fpv(dx, dy);
        }
      }
    }

    // Orbit: LMB pan (arcball); RMB tilt/spin; scroll or MMB-drag zoom. Mesh pick at press / scroll.
    if (!fpv_mode && !io.WantCaptureMouse && !cam_path.replaying())
    {
      const float vw = io.DisplaySize.x > 1.0f ? io.DisplaySize.x : 1.0f;
      const float vh = io.DisplaySize.y > 1.0f ? io.DisplaySize.y : 1.0f;

      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
      {
        const ImVec2 p = ImGui::GetMousePos();
        glm::dvec3   hit;
        if (pick_surface_(camera, renderer, p.x, p.y, vw, vh, hit))
          camera.begin_arcball_at(hit);
        else
          camera.begin_arcball();
        arcball_dragging = true;
        tilt_dragging    = false;
        zoom_dragging    = false;
        pad_tilt_active  = false;
        camera.end_tilt();
        camera.end_zoom();
        arcball_prev = p;
      }
      if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
      {
        arcball_dragging = false;
        camera.end_arcball();
      }

      if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
      {
        const ImVec2 p = ImGui::GetMousePos();
        glm::dvec3   hit;
        if (pick_surface_(camera, renderer, p.x, p.y, vw, vh, hit) && camera.begin_tilt_at(hit))
        {
          tilt_dragging    = true;
          pad_tilt_active  = false;
          arcball_dragging = false;
          zoom_dragging    = false;
          camera.end_arcball();
          camera.end_zoom();
          tilt_prev = p;
        }
      }
      if (ImGui::IsMouseReleased(ImGuiMouseButton_Right))
      {
        if (tilt_dragging)
        {
          tilt_dragging = false;
          if (!pad_tilt_active)
            camera.end_tilt();
        }
      }

      if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
      {
        const ImVec2 p = ImGui::GetMousePos();
        glm::dvec3   hit;
        if (pick_surface_(camera, renderer, p.x, p.y, vw, vh, hit))
          camera.begin_zoom_at(p.x, p.y, vw, vh, hit);
        else
          camera.begin_zoom(p.x, p.y, vw, vh);
        zoom_dragging    = true;
        arcball_dragging = false;
        tilt_dragging    = false;
        pad_tilt_active  = false;
        camera.end_arcball();
        camera.end_tilt();
      }
      if (ImGui::IsMouseReleased(ImGuiMouseButton_Middle))
      {
        zoom_dragging = false;
        camera.end_zoom();
      }

      if (arcball_dragging && ImGui::IsMouseDown(ImGuiMouseButton_Left))
      {
        const ImVec2 cur = ImGui::GetMousePos();
        if (cur.x != arcball_prev.x || cur.y != arcball_prev.y)
        {
          camera.arcball(arcball_prev.x, arcball_prev.y, cur.x, cur.y, vw, vh);
          arcball_prev = cur;
        }
      }

      if (tilt_dragging && ImGui::IsMouseDown(ImGuiMouseButton_Right))
      {
        const ImVec2 cur = ImGui::GetMousePos();
        if (cur.x != tilt_prev.x || cur.y != tilt_prev.y)
        {
          camera.tilt_drag(cur.x - tilt_prev.x, cur.y - tilt_prev.y, vh, io.KeyShift);
          tilt_prev = cur;
        }
      }

      if (zoom_dragging && ImGui::IsMouseDown(ImGuiMouseButton_Middle))
      {
        const ImVec2 cur = ImGui::GetMousePos();
        camera.zoom_drag(cur.x, cur.y, vh);
      }

      if (io.MouseWheel != 0.0f)
      {
        const ImVec2 p = ImGui::GetMousePos();
        glm::dvec3   hit;
        if (pick_surface_(camera, renderer, p.x, p.y, vw, vh, hit))
          camera.zoom_about(hit, io.MouseWheel);
        else
          camera.zoom(io.MouseWheel, p.x, p.y, vw, vh);
      }
    }
    else
    {
      if (tilt_dragging)
        camera.end_tilt();
      if (zoom_dragging)
        camera.end_zoom();
      if (arcball_dragging)
        camera.end_arcball();
      arcball_dragging = false;
      tilt_dragging    = false;
      zoom_dragging    = false;
    }

    const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    const bool keys_busy  = io.WantTextInput || popup_open;

    GLFWgamepadstate pad{};
    const bool       pad_ok = !keys_busy && !cam_path.replaying() && poll_gamepad_(pad);

    constexpr float c_pad_deadzone = 0.20f;
    float           ls_x           = 0.0f;
    float           ls_y           = 0.0f;
    float           rs_x           = 0.0f;
    float           rs_y           = 0.0f;
    if (pad_ok)
    {
      gamepad_stick_deadzone_(pad.axes[GLFW_GAMEPAD_AXIS_LEFT_X], pad.axes[GLFW_GAMEPAD_AXIS_LEFT_Y], c_pad_deadzone, ls_x,
                              ls_y);
      gamepad_stick_deadzone_(pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_X], pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y], c_pad_deadzone, rs_x,
                              rs_y);
    }

    const float pad_lt = pad_ok ? gamepad_trigger_01_(pad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER], c_pad_deadzone) : 0.0f;
    const float pad_rt = pad_ok ? gamepad_trigger_01_(pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER], c_pad_deadzone) : 0.0f;
    const bool  pad_lb = pad_ok && pad.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] == GLFW_PRESS;

    const bool shift_down =
        glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
    float key_speed = keyboard_speed;
    if (fpv_mode)
    {
      if (shift_down)
        key_speed *= 4.0f;
    }
    else if (shift_down)
      key_speed *= 0.5f;

    // L-stick travel is analog speed; LT multiplies that (1x released, 4x fully pressed).
    const float stick_speed = keyboard_speed * (1.0f + 3.0f * pad_lt);

    // Orbit R-stick: same as RMB tilt/spin. LB or Shift: camera-to-pick roll (dominant stick axis).
    {
      const float vw = io.DisplaySize.x > 1.0f ? io.DisplaySize.x : 1.0f;
      const float vh = io.DisplaySize.y > 1.0f ? io.DisplaySize.y : 1.0f;
      const bool  rs_tilt =
          !fpv_mode && pad_ok && (rs_x != 0.0f || rs_y != 0.0f) && !arcball_dragging && !tilt_dragging && !zoom_dragging;
      if (rs_tilt)
      {
        if (!pad_tilt_active || !camera.tilt_active())
        {
          glm::dvec3 hit;
          if (pick_orbit_tilt_pivot_(camera, renderer, 0.5 * static_cast<double>(vw), 0.5 * static_cast<double>(vh), vw, vh,
                                     hit))
          {
            camera.begin_tilt_at(hit);
            pad_tilt_active = true;
          }
        }

        if (pad_tilt_active)
        {
          const float dt       = key_nav_dt_(io);
          double      px       = static_cast<double>(rs_x) * static_cast<double>(vh) * static_cast<double>(dt) * 0.55;
          double      py       = static_cast<double>(rs_y) * static_cast<double>(vh) * static_cast<double>(dt) * 0.55;
          const bool  eye_pick = pad_lb || shift_down;
          if (eye_pick)
          {
            if (std::abs(px) >= std::abs(py))
              py = 0.0;
            else
              px = 0.0;
          }
          camera.tilt_drag(px, py, vh, eye_pick);
        }
      }
      else if (pad_tilt_active)
      {
        pad_tilt_active = false;
        if (!tilt_dragging)
          camera.end_tilt();
      }
    }

    // Orbit RT: analog zoom in about screen center (more press = faster). Scroll/MMB still zoom out.
    if (!fpv_mode && pad_rt > 0.0f && !zoom_dragging)
    {
      const float vw = io.DisplaySize.x > 1.0f ? io.DisplaySize.x : 1.0f;
      const float vh = io.DisplaySize.y > 1.0f ? io.DisplaySize.y : 1.0f;
      constexpr double c_pad_zoom_notches_per_s = 8.0;
      const double     scroll =
          static_cast<double>(pad_rt) * static_cast<double>(key_nav_dt_(io)) * c_pad_zoom_notches_per_s;
      glm::dvec3 hit;
      if (pick_orbit_tilt_pivot_(camera, renderer, 0.5 * static_cast<double>(vw), 0.5 * static_cast<double>(vh), vw, vh, hit))
        camera.zoom_about(hit, scroll);
      else
        camera.zoom(scroll, 0.5 * static_cast<double>(vw), 0.5 * static_cast<double>(vh), vw, vh);
    }

    // Orbit pan: arrows (optional) and WASD. Opposite LMB (Up/W = grab down, Right/D = grab left).
    {
      const bool other_drag = arcball_dragging || tilt_dragging || zoom_dragging || pad_tilt_active;
      float      kx         = 0.0f;
      float      ky         = 0.0f;
      if (!fpv_mode && !keys_busy && !other_drag && !cam_path.replaying())
      {
        if (arrow_keys_pan)
        {
          if (ImGui::IsKeyDown(ImGuiKey_LeftArrow))
            kx += 1.0f;
          if (ImGui::IsKeyDown(ImGuiKey_RightArrow))
            kx -= 1.0f;
          if (ImGui::IsKeyDown(ImGuiKey_UpArrow))
            ky += 1.0f;
          if (ImGui::IsKeyDown(ImGuiKey_DownArrow))
            ky -= 1.0f;
        }

        if (ImGui::IsKeyDown(ImGuiKey_A))
          kx += 1.0f;
        if (ImGui::IsKeyDown(ImGuiKey_D))
          kx -= 1.0f;
        if (ImGui::IsKeyDown(ImGuiKey_W))
          ky += 1.0f;
        if (ImGui::IsKeyDown(ImGuiKey_S))
          ky -= 1.0f;

        if (pad_ok)
        {
          if (pad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_LEFT] == GLFW_PRESS)
            kx += 1.0f;
          if (pad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_RIGHT] == GLFW_PRESS)
            kx -= 1.0f;
          if (pad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_UP] == GLFW_PRESS)
            ky += 1.0f;
          if (pad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] == GLFW_PRESS)
            ky -= 1.0f;
        }
      }

      if (kx != 0.0f || ky != 0.0f)
      {
        const float  mag       = std::sqrt(kx * kx + ky * ky);
        const float  dt        = key_nav_dt_(io);
        const float  alt_scale = static_cast<float>(key_nav_alt_scale_(camera.range()));
        const double ang       = static_cast<double>(0.4f * key_speed * alt_scale * dt / mag) * camera.fovy_rad();
        camera.orbit_about_origin(static_cast<double>(kx) * ang, static_cast<double>(ky) * ang);
      }

      if (!fpv_mode && !other_drag && (ls_x != 0.0f || ls_y != 0.0f))
      {
        const float  dt        = key_nav_dt_(io);
        const float  alt_scale = static_cast<float>(key_nav_alt_scale_(camera.range()));
        const double base      = static_cast<double>(0.4f * stick_speed * alt_scale * dt) * camera.fovy_rad();
        camera.orbit_about_origin(static_cast<double>(-ls_x) * base, static_cast<double>(-ls_y) * base);
      }
    }

    // WASD (FPV): fly along look / right. Shift multiplies speed (see key_speed).
    if (fpv_mode && !keys_busy && !cam_path.replaying())
    {
      float fwd   = 0.0f;
      float right = 0.0f;
      if (ImGui::IsKeyDown(ImGuiKey_W))
        fwd += 1.0f;
      if (ImGui::IsKeyDown(ImGuiKey_S))
        fwd -= 1.0f;
      if (ImGui::IsKeyDown(ImGuiKey_D))
        right += 1.0f;
      if (ImGui::IsKeyDown(ImGuiKey_A))
        right -= 1.0f;

      if (fwd != 0.0f || right != 0.0f)
      {
        const float  mag  = std::sqrt(fwd * fwd + right * right);
        const double step = 0.4 * camera.range() * static_cast<double>(key_speed) * static_cast<double>(key_nav_dt_(io)) /
                            static_cast<double>(mag);
        camera.translate_fpv(static_cast<double>(fwd) * step, static_cast<double>(right) * step, 0.0);
      }

      if (ls_x != 0.0f || ls_y != 0.0f)
      {
        const double step = 0.4 * camera.range() * static_cast<double>(stick_speed) * static_cast<double>(key_nav_dt_(io));
        camera.translate_fpv(static_cast<double>(-ls_y) * step, static_cast<double>(ls_x) * step, 0.0);
      }

      if (rs_x != 0.0f || rs_y != 0.0f)
      {
        constexpr double c_fpv_pad_look_rad_s = 2.2;
        const double     dt                   = static_cast<double>(key_nav_dt_(io));
        const double     yaw                  = static_cast<double>(rs_x) * c_fpv_pad_look_rad_s * dt;
        const double     pitch                = static_cast<double>(-rs_y) * c_fpv_pad_look_rad_s * dt;
        if (pad_lb)
        {
          camera.roll_about_radial(yaw);
          camera.look_fpv(0.0, pitch);
        }
        else
          camera.look_fpv(yaw, pitch);
      }
    }

    // Z/X: roll about Earth-center -> camera (Z = CW, X = CCW looking at Earth).
    // Angular rate is FPS * Keyboard speed only (not altitude); roll is a screen twist.
    if (!io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && !cam_path.replaying())
    {
      float roll = 0.0f;
      if (ImGui::IsKeyDown(ImGuiKey_Z))
        roll += 1.0f;
      if (ImGui::IsKeyDown(ImGuiKey_X))
        roll -= 1.0f;
      if (roll != 0.0f)
      {
        const float dt = key_nav_dt_(io);
        camera.roll_about_radial(static_cast<double>(roll) * geo::c_pi * 0.5 * static_cast<double>(key_speed) *
                                 static_cast<double>(dt));
      }
    }

    {
      const double now = glfwGetTime();
      if (cam_path.replaying())
      {
        if (arcball_dragging)
          camera.end_arcball();
        if (tilt_dragging)
          camera.end_tilt();
        if (zoom_dragging)
          camera.end_zoom();
        if (pad_tilt_active)
          camera.end_tilt();
        arcball_dragging = false;
        tilt_dragging    = false;
        zoom_dragging    = false;
        pad_tilt_active  = false;
        cam_path.tick_replay(static_cast<double>(io.DeltaTime), camera);
      }
      else if (cam_path.recording())
        cam_path.tick_record(now, camera);
    }

    renderer.update(camera);

    if (renderer.request_log_enabled() && !cam_path.replaying())
    {
      renderer.end_request_log();
      save_request_log_(renderer, cam_path_status);
    }

    if (show_flightsim)
    {
      ImGui::Begin("flightsim", &show_flightsim);
      ImGui::Text("Streaming World Imagery + Terrain3D elevation");
      {
        const char* nav_items[] = {"Orbit", "FPV"};
        ImGui::Combo("Camera mode", &camera_nav_mode, nav_items, 2);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Orbit: pick-and-drag pan/tilt/zoom; WASD/arrows pan. FPV: click the view to look with the mouse "
                            "(Esc releases), WASD to fly, Shift faster, Ctrl+mouse rolls about camera-to-Earth.");
      }

      {
        const auto& catalog     = renderer.basemap_catalog();
        int         basemap_idx = renderer.basemap_index();
        if (ImGui::BeginCombo("Basemap", basemap_idx >= 0 && basemap_idx < static_cast<int>(catalog.size())
                                             ? catalog[basemap_idx].name.c_str()
                                             : "(none)"))
        {
          for (int i = 0; i < static_cast<int>(catalog.size()); ++i)
          {
            const bool selected = (i == basemap_idx);
            if (ImGui::Selectable(catalog[i].name.c_str(), selected))
              renderer.set_basemap(i);
            if (selected)
              ImGui::SetItemDefaultFocus();
          }
          ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Switching reloads imagery tiles from the new source.");
      }

      {
        float lod_mul = renderer.lod_multiplier();
        if (ImGui::SliderFloat("LoD multiplier", &lod_mul, 0.25f, 4.0f, "%.2f"))
          renderer.set_lod_multiplier(lod_mul);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Higher = sharper (more tiles). 1.0 aims for ~1 screen pixel per texel.");
      }

      {
        bool apply_elev = renderer.apply_elevation();
        if (ImGui::Checkbox("Apply elevation", &apply_elev))
          renderer.set_apply_elevation(apply_elev);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("When off, tile meshes sit on the WGS84 sphere (no Terrain3D heights).");
      }

      {
        float elev_lod = renderer.elevation_lod_multiplier();
        if (!renderer.apply_elevation())
          ImGui::BeginDisabled();
        if (ImGui::SliderFloat("Elevation LoD multiplier", &elev_lod, 0.25f, 4.0f, "%.2f"))
          renderer.set_elevation_lod_multiplier(elev_lod);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("Elevation zoom and mesh tessellation relative to imagery tiles. 1.0 = same z / 16 quads per edge "
                            "(capped at 16). Lower = coarser DEM and fewer triangles.");
        if (!renderer.apply_elevation())
          ImGui::EndDisabled();
      }

      {
        float sun = renderer.sun_offset_deg();
        if (ImGui::SliderFloat("Sun offset", &sun, 0.0f, 360.0f, "%.0f deg"))
          renderer.set_sun_offset_deg(sun);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip(
              "Sun azimuth offset from the camera longitude (0 = sun behind the camera). Lights terrain from smooth "
              "vertex normals.");
      }

      {
        bool sky = renderer.sky_enabled();
        if (ImGui::Checkbox("Skybox", &sky))
          renderer.set_sky_enabled(sky);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("NASA star cubemap. Fades in from 80 km to the Karman line (100 km).");

        bool atm = renderer.atm_enabled();
        if (ImGui::Checkbox("Atmosphere", &atm))
          renderer.set_atm_enabled(atm);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip(
              "Raymarched Karman shell (Earth radius + 100 km). Inside: scattering sky. Outside: blue limb halo.");

        if (!sky)
          ImGui::BeginDisabled();
        ImGui::Text("Stars %.0f%%  (80-100 km Karman)", 100.0f * globe::Globe_renderer::sky_space_factor(camera.range()));
        if (!sky)
          ImGui::EndDisabled();

        ImGui::Text("%s Karman shell", globe::Globe_renderer::camera_inside_atmosphere(camera.range()) ? "Inside" : "Outside");
      }

      ImGui::Separator();
      ImGui::Text("Debug");
      {
        bool draw_obbs = renderer.debug_draw_obbs();
        if (ImGui::Checkbox("Draw tile OBBs", &draw_obbs))
          renderer.set_debug_draw_obbs(draw_obbs);

        bool draw_axes = renderer.debug_draw_axes();
        if (ImGui::Checkbox("Draw axes", &draw_axes))
          renderer.set_debug_draw_axes(draw_axes);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Orange: camera-to-Earth (FPV Ctrl roll). Blue: Earth north-south (ECEF +Z).");

        if (draw_obbs)
        {
          bool obb_depth = renderer.debug_obb_depth_test();
          if (ImGui::Checkbox("OBB depth test", &obb_depth))
            renderer.set_debug_obb_depth_test(obb_depth);
        }

        bool wireframe = renderer.debug_wireframe();
        if (ImGui::Checkbox("Wireframe tiles", &wireframe))
          renderer.set_debug_wireframe(wireframe);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Draw tile meshes as a grid instead of filled triangles.");

        bool lock_tiles = renderer.lock_tile_set();
        if (ImGui::Checkbox("Lock tile set", &lock_tiles))
          renderer.set_lock_tile_set(lock_tiles);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip(
              "Freeze the current tile set. Draws a faint Earth sphere and the camera frustum (yellow) at lock time.");
      }

      if (const tiles::Basemap_def* basemap = renderer.current_basemap())
      {
        if (basemap->attribution_url.empty())
          ImGui::TextWrapped("Imagery: %s", basemap->attribution.c_str());
        else
          ImGui::TextWrapped("Imagery: %s, %s", basemap->attribution.c_str(), basemap->attribution_url.c_str());
#ifdef __EMSCRIPTEN__
        // Browsers forbid scripts from setting a custom User-Agent (unlike the native WinHTTP path),
        // so requests here can't self-identify per OSM's tile usage policy; combined with a
        // localhost Referer this commonly trips their automatic 403 block. Not fixable in-app
        // without violating that policy - pick another basemap for WASM/browser use instead.
        if (basemap->id == "osm")
          ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.2f, 1.0f),
                             "Note: browsers can't send a custom User-Agent, so OpenStreetMap's tile "
                             "servers may 403-block this basemap here. Try another basemap in a browser.");
#endif
      }
      ImGui::End();
    }

    if (show_osm_buildings)
    {
      ImGui::SetNextWindowSize(ImVec2(360, 420), ImGuiCond_FirstUseEver);
      ImGui::Begin("osm buildings", &show_osm_buildings);

      if (!renderer.osm_buildings_loaded())
        ImGui::TextWrapped("OSM building pack not loaded (data/osm_buildings/meshes.bin missing).");
      else
      {
        bool osm_on = renderer.osm_buildings_enabled();
        if (ImGui::Checkbox("Show OSM buildings", &osm_on))
          renderer.set_osm_buildings_enabled(osm_on);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip(
              "Experimental: curated OpenStreetMap Simple 3D Buildings footprints extruded on the globe.");

        ImGui::Separator();
        ImGui::Text("Fly to landmark");
        const auto& landmarks = renderer.osm_landmarks();
        for (const globe::Osm_landmark& lm : landmarks)
        {
          if (ImGui::Button(lm.name.c_str(), ImVec2(-1, 0)))
          {
            glm::dvec3 eye, target, up;
            globe::Osm_buildings::fly_to_pose(lm, eye, target, up);
            camera.set_pose(eye, target, up);
            if (!renderer.osm_buildings_enabled())
              renderer.set_osm_buildings_enabled(true);
          }
          if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s (%s)\nlat %.4f lon %.4f", lm.osm.c_str(), lm.id.c_str(), lm.lat_deg, lm.lon_deg);
        }

        ImGui::Separator();
        ImGui::TextWrapped("Map data (c) OpenStreetMap contributors, ODbL. https://www.openstreetmap.org/copyright");
      }

      ImGui::End();
    }

    if (show_clouds)
    {
      ImGui::SetNextWindowSize(ImVec2(340, 420), ImGuiCond_FirstUseEver);
      ImGui::Begin("clouds", &show_clouds);

      bool clouds = renderer.clouds_enabled();
      if (ImGui::Checkbox("Clouds", &clouds))
        renderer.set_clouds_enabled(clouds);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip(
            "Raymarched spherical shell (default 1-8 km). Beer-Lambert lighting, 2D coverage noise. Off by default "
            "(GPU cost).");

      if (!clouds)
        ImGui::BeginDisabled();

      float base_km = renderer.cloud_base_m() * 0.001f;
      float top_km  = renderer.cloud_top_m() * 0.001f;
      if (ImGui::SliderFloat("Base", &base_km, 0.2f, 20.0f, "%.1f km"))
        renderer.set_cloud_base_m(base_km * 1000.0f);
      if (ImGui::SliderFloat("Top", &top_km, 0.4f, 25.0f, "%.1f km"))
        renderer.set_cloud_top_m(top_km * 1000.0f);

      float cover = renderer.cloud_coverage();
      if (ImGui::SliderFloat("Coverage", &cover, 0.0f, 0.95f, "%.2f"))
        renderer.set_cloud_coverage(cover);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Density threshold. Lower = more overcast.");

      float dens = renderer.cloud_density();
      if (ImGui::SliderFloat("Density", &dens, 0.0f, 4.0f, "%.2f"))
        renderer.set_cloud_density(dens);

      int vsteps = renderer.cloud_view_steps();
      if (ImGui::SliderInt("View steps", &vsteps, 4, globe::c_cloud_max_view_steps))
        renderer.set_cloud_view_steps(vsteps);
      int lsteps = renderer.cloud_light_steps();
      if (ImGui::SliderInt("Light steps", &lsteps, 1, globe::c_cloud_max_light_steps))
        renderer.set_cloud_light_steps(lsteps);

      float wind = renderer.cloud_wind();
      if (ImGui::SliderFloat("Wind", &wind, 0.0f, 2.0f, "%.2f"))
        renderer.set_cloud_wind(wind);
      float scale = renderer.cloud_scale();
      if (ImGui::SliderFloat("Scale", &scale, 1.0f, 32.0f, "%.1f"))
        renderer.set_cloud_scale(scale);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("How many times the coverage texture wraps around the equator.");

      if (!clouds)
        ImGui::EndDisabled();

      ImGui::Separator();
      ImGui::TextWrapped("Credits: Henyey & Greenstein (phase); Andrew Schneider / Guerrilla (Nubis, Horizon Zero Dawn); "
                         "Sebastien Hillaire (Frostbite sky/clouds); Sebastian Lague (Coding Adventure: Clouds). "
                         "Spherical shell, not a Unity AABB. See src/doc/clouds.md.");
      ImGui::End();
    }

    if (show_camera)
    {
      ImGui::SetNextWindowSize(ImVec2(380, 360), ImGuiCond_FirstUseEver);
      ImGui::Begin("camera", &show_camera);
      ImGui::Text("Eye lat %.4f  lon %.4f", camera.eye_lat() * geo::c_rad_to_deg, camera.eye_lon() * geo::c_rad_to_deg);
      ImGui::Text("Alt %.0f m  tilt %.1f deg", camera.range(), camera.tilt_deg());
      ImGui::Text("Near/Far %.2f m / %.1f km", renderer.stats().near_m, renderer.stats().far_m / 1000.0);
      ImGui::Separator();
      ImGui::Checkbox("Arrow keys pan", &arrow_keys_pan);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("When on, Up/Down/Left/Right pan about Earth center (same sense as opposite LMB drag). WASD always "
                          "pans in Orbit.");
      ImGui::SliderFloat("Keyboard speed", &keyboard_speed, 0.25f, 4.0f, "%.2f");
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Orbit: WASD/arrow pan and Z/X roll (default 0.65; Shift = half). Pan scales with altitude; Z/X is "
                          "FPS * this (90 deg/s at 1.0). FPV: WASD fly; Shift = 4x. L-stick analog; LT multiplies stick 1-4x. "
                          "Orbit RT analog zoom in.");
#ifndef __EMSCRIPTEN__
      {
        bool shown = false;
        for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; ++id)
        {
          if (glfwJoystickIsGamepad(id) == GLFW_TRUE)
          {
            const char* name = glfwGetJoystickName(id);
            ImGui::Text("Pad: %s%s%s", name != nullptr ? name : "(gamepad)", pad_lb ? "  LB" : "",
                        pad_rt > 0.0f ? "  RT" : "");
            shown = true;
            break;
          }
        }
        if (!shown)
        {
          if (glfwJoystickPresent(GLFW_JOYSTICK_1) == GLFW_TRUE)
          {
            const char* name = glfwGetJoystickName(GLFW_JOYSTICK_1);
            ImGui::Text("Pad: %s (not mapped)", name != nullptr ? name : "(unknown)");
          }
          else
            ImGui::TextUnformatted("Pad: none");
        }
      }
#endif
      if (camera_nav_mode == 1)
        ImGui::TextWrapped(
            "FPV: click view to look  Esc release  WASD fly  L-stick analog  LT x1-4  R-stick look  LB roll  Ctrl/Z/X roll");
      else
        ImGui::TextWrapped("LMB arcball  RMB/R-stick tilt  LB+R-stick camera-to-pick  RT zoom in  WASD/L-stick pan  Z/X roll");
      ImGui::Separator();
      ImGui::Text("Path");
      {
        float interval = static_cast<float>(cam_path.interval_s());
        if (ImGui::SliderFloat("Sample interval", &interval, static_cast<float>(camera::c_min_camera_path_interval_s),
                               static_cast<float>(camera::c_max_camera_path_interval_s), "%.2f s"))
          cam_path.set_interval_s(static_cast<double>(interval));
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Seconds between recorded camera poses (default 0.20). Replay interpolates between them.");

        if (cam_path.recording())
        {
          if (ImGui::Button("Stop record"))
            cam_path.stop_record();
        }
        else if (ImGui::Button("Record"))
          cam_path.start_record(glfwGetTime(), camera);
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Capture eye/target/up on this interval. Starts a new take.");

        ImGui::SameLine();
        if (cam_path.replaying())
        {
          if (ImGui::Button("Stop replay"))
            cam_path.stop_replay();
        }
        else
        {
          if (cam_path.sample_count() < 1)
            ImGui::BeginDisabled();
          if (ImGui::Button("Replay"))
          {
            cam_path.start_replay();
            renderer.begin_request_log();
          }
          if (cam_path.sample_count() < 1)
            ImGui::EndDisabled();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("Play back the last recording. Requests are logged to camera_path_tiles.txt when it ends.");

        ImGui::SameLine();
        if (cam_path.sample_count() < 1)
          ImGui::BeginDisabled();
        if (ImGui::Button("Save"))
        {
          std::string err;
          if (cam_path.save_file(cam_path.default_file_path(), err))
          {
            cam_path_status = "Saved " + std::to_string(cam_path.sample_count()) + " samples";
#ifdef __EMSCRIPTEN__
            std::string text;
            cam_path.to_text(text);
            flightsim_camera_path_download("camera_path.txt", text.c_str());
            cam_path_status += " (download)";
#endif
          }
          else
            cam_path_status = err;
        }
        if (cam_path.sample_count() < 1)
          ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
#ifdef __EMSCRIPTEN__
          ImGui::SetTooltip("Download camera_path.txt.");
#else
          ImGui::SetTooltip("Write %%LOCALAPPDATA%%\\flightsim\\camera_path.txt");
#endif
        }

        ImGui::SameLine();
        if (ImGui::Button("Load"))
        {
#ifdef __EMSCRIPTEN__
          flightsim_camera_path_pick_file();
          cam_path_status = "Pick a camera_path.txt file";
#else
          std::string err;
          if (cam_path.load_file(cam_path.default_file_path(), err))
            cam_path_status = "Loaded " + std::to_string(cam_path.sample_count()) + " samples";
          else
            cam_path_status = err;
#endif
        }
        if (ImGui::IsItemHovered())
        {
#ifdef __EMSCRIPTEN__
          ImGui::SetTooltip("Open a previously saved camera_path.txt.");
#else
          ImGui::SetTooltip("Read %%LOCALAPPDATA%%\\flightsim\\camera_path.txt");
#endif
        }

        ImGui::SameLine();
        if (ImGui::Button("Load tiles"))
        {
#ifdef __EMSCRIPTEN__
          flightsim_tile_manifest_pick_file();
          cam_path_status = "Pick a camera_path_tiles.txt file";
#else
          tiles::Tile_manifest man;
          std::string          err;
          if (man.load_file(man.default_file_path(), err))
          {
            renderer.start_disk_ensure(std::move(man.urls));
            const tiles::Disk_ensure_stats es = renderer.disk_ensure_stats();
            cam_path_status                   = "Ensuring " + std::to_string(es.total) + " tiles in disk cache";
          }
          else
            cam_path_status = err;
#endif
        }
        if (ImGui::IsItemHovered())
        {
#ifdef __EMSCRIPTEN__
          ImGui::SetTooltip("Pick a tile log and fetch missing bodies into Cache Storage.");
#else
          ImGui::SetTooltip(
              "Read %%LOCALAPPDATA%%\\flightsim\\camera_path_tiles.txt and fetch missing bodies into the SQLite cache.");
#endif
        }

        ImGui::SameLine();
        if (cam_path.sample_count() < 1)
          ImGui::BeginDisabled();
        if (ImGui::Button("Clear"))
        {
          cam_path.clear();
          cam_path_status = "Cleared";
        }
        if (cam_path.sample_count() < 1)
          ImGui::EndDisabled();

        if (cam_path.recording())
          ImGui::Text("Recording  %d samples  %.1f s", cam_path.sample_count(), cam_path.duration_s());
        else if (cam_path.replaying())
          ImGui::Text("Replaying  %.1f / %.1f s  (%d samples)", cam_path.play_t(), cam_path.duration_s(),
                      cam_path.sample_count());
        else
          ImGui::Text("%d samples  %.1f s", cam_path.sample_count(), cam_path.duration_s());

        if (renderer.request_log_enabled())
          ImGui::Text("Logging tiles  %d unique", static_cast<int>(renderer.request_log().size()));

        {
          const tiles::Disk_ensure_stats es = renderer.disk_ensure_stats();
          if (es.active)
            ImGui::Text("Disk ensure  %d / %d  (%d failed)", es.done + es.failed, es.total, es.failed);
          else if (es.total > 0)
            ImGui::Text("Disk ensure done  %d ok  %d failed", es.done, es.failed);
        }

        if (!cam_path_status.empty())
          ImGui::TextWrapped("%s", cam_path_status.c_str());
      }
      ImGui::End();
    }

    if (show_stats)
    {
      ImGui::SetNextWindowSize(ImVec2(420, 160), ImGuiCond_FirstUseEver);
      ImGui::Begin("Stats", &show_stats);
      ImGui::Text("Average %.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);
      ImGui::Text("Zoom level %d  (working set z=%d..%d)", renderer.stats().lod_level_max, renderer.stats().lod_level_min,
                  renderer.stats().lod_level_max);
      ImGui::Text("Tiles drawn %d  ready %d/%d  loading %d  cull H/F %d/%d", renderer.stats().tiles_drawn,
                  renderer.stats().tiles_ready, renderer.stats().tiles_visible, renderer.stats().tiles_loading,
                  renderer.stats().culled_horizon, renderer.stats().culled_frustum);
      ImGui::Text("GPU tiles %d  mesh res %d..%d quads/edge", renderer.stats().gpu_tiles, renderer.stats().mesh_res_min,
                  renderer.stats().mesh_res_max);
      ImGui::End();
    }

    if (show_hist)
    {
      ImGui::SetNextWindowSize(ImVec2(320, 240), ImGuiCond_FirstUseEver);
      ImGui::Begin("histogram", &show_hist);
      ImGui::Checkbox("Log", &hist_log);
      ImGui::SameLine();
      if (ImGui::Checkbox("Pretty", &ui_prefs.hist_pretty))
        save_ui_prefs_();

      ImGui::SameLine();
      if (ImGui::Checkbox("Viewport", &ui_prefs.hist_overlay))
        save_ui_prefs_();
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Draw the histogram on the 3D view.");

      if (ui_prefs.hist_pretty || ui_prefs.hist_overlay)
      {
        ImGui::SliderFloat("Alpha", &ui_prefs.hist_alpha, ui::c_ui_hist_alpha_min, 1.0f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
          save_ui_prefs_();
      }

      ImGui::SliderFloat("Smooth", &ui_prefs.hist_smooth, 0.0f, hist::c_hist_smooth_max, "%.1f");
      if (ImGui::IsItemDeactivatedAfterEdit())
        save_ui_prefs_();

      if (ImGui::Button("Fit"))
      {
        fit_pending = true;
        viewport_hist.request_bins_copy();
      }
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Set black/white points from the occupied histogram range.");

      if (WGPUTextureView plot = viewport_hist.plot_view())
      {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        if (avail.x > 1.0f && avail.y > 1.0f)
        {
          const ImTextureRef tex(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(plot)));
          if (ui_prefs.hist_pretty || ui_prefs.hist_overlay)
            ImGui::ImageWithBg(tex, avail, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), ImVec4(0.0f, 0.0f, 0.0f, 0.0f),
                               ImVec4(1.0f, 1.0f, 1.0f, ui_prefs.hist_alpha));
          else
            ImGui::Image(tex, avail);
        }
      }
      ImGui::End();
    }

    if (show_ui)
    {
      ImGui::SetNextWindowSize(ImVec2(280, 200), ImGuiCond_FirstUseEver);
      ImGui::Begin("UI", &show_ui);
      ImGui::SliderFloat("Alpha", &ui_prefs.ui_alpha, ui::c_ui_alpha_min, ui::c_ui_alpha_max, "%.2f");
      if (ImGui::IsItemDeactivatedAfterEdit())
        save_ui_prefs_();

      ImGui::SliderFloat("Window fill", &ui_prefs.window_fill, ui::c_ui_fill_min, ui::c_ui_fill_max, "%.2f");
      if (ImGui::IsItemDeactivatedAfterEdit())
        save_ui_prefs_();

      ImGui::SliderFloat("Rounding", &ui_prefs.rounding, 0.0f, ui::c_ui_rounding_max, "%.1f");
      if (ImGui::IsItemDeactivatedAfterEdit())
        save_ui_prefs_();

      ImGui::SliderFloat("Frame pad", &ui_prefs.frame_pad, 0.0f, ui::c_ui_frame_pad_max, "%.1f");
      if (ImGui::IsItemDeactivatedAfterEdit())
        save_ui_prefs_();

      ImGui::End();
    }

    const char* curve_titles[hist::c_hist_channels] = {"curve R", "curve G", "curve B"};
    bool        lut_dirty                           = false;
    for (int ci = 0; ci < hist::c_hist_channels; ++ci)
    {
      if (show_curve[ci])
      {
        ImGui::SetNextWindowSize(ImVec2(280, 320), ImGuiCond_FirstUseEver);
        ImGui::Begin(curve_titles[ci], &show_curve[ci]);
        if (draw_curve_editor_(rgb_curves, ci, curves_drag_idx[ci]))
          lut_dirty = true;

        ImGui::End();
      }
    }

    if (lut_dirty)
    {
      std::uint8_t lut[hist::c_hist_bins][4];
      rgb_curves.bake(lut);
      viewport_hist.upload_lut(lut);
    }

    if (show_cache)
    {
      ImGui::SetNextWindowSize(ImVec2(460, 420), ImGuiCond_FirstUseEver);
      ImGui::Begin("cache", &show_cache);
      if (ImGui::BeginTable("cache_stats", 2,
                            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
      {
        ImGui::TableSetupColumn("Property", ImGuiTableColumnFlags_WidthFixed, 200.0f);
        ImGui::TableSetupColumn("Value");
        ImGui::TableHeadersRow();

        const globe::Globe_stats& st = renderer.stats();
        char                      buf[96];

        if (!hide_ram)
        {
          std::snprintf(buf, sizeof(buf), "%d / %d", st.cache_entries, st.cache_capacity);
          imgui_prop_row_("RAM", buf, "Tiles in the RAM working set vs capacity.");
          std::snprintf(buf, sizeof(buf), "%d", st.cache_ready);
          imgui_prop_row_("Ready", buf, nullptr);
          std::snprintf(buf, sizeof(buf), "%d", st.cache_loading);
          imgui_prop_row_("Loading", buf, nullptr);
          std::snprintf(buf, sizeof(buf), "%d", st.cache_failed);
          imgui_prop_row_("Failed", buf, nullptr);
          std::snprintf(buf, sizeof(buf), "%.1f MB", st.cache_ready_bytes / (1024.0 * 1024.0));
          imgui_prop_row_("Size", buf, "Decoded Ready tile bytes in RAM.");
        }

        const char* hit_tip = "This frame. RAM hit: Ready in memory. RAM miss: started a disk or HTTP fetch. "
                              "Disk hit/miss: SQLite / Cache Storage lookup (only when Disk cache is on).";
        if (!hide_ram)
        {
          std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss",
                        static_cast<unsigned long long>(st.cache_imagery_frame.ram_hits),
                        static_cast<unsigned long long>(st.cache_imagery_frame.ram_misses));
          imgui_prop_row_("Rasters RAM", buf, hit_tip);
        }

        std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss",
                      static_cast<unsigned long long>(st.cache_imagery_frame.disk_hits),
                      static_cast<unsigned long long>(st.cache_imagery_frame.disk_misses));
        imgui_prop_row_("Rasters disk", buf, hit_tip);

        if (!hide_ram)
        {
          std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss",
                        static_cast<unsigned long long>(st.cache_elevation_frame.ram_hits),
                        static_cast<unsigned long long>(st.cache_elevation_frame.ram_misses));
          imgui_prop_row_("Elevation RAM", buf, hit_tip);
        }

        std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss",
                      static_cast<unsigned long long>(st.cache_elevation_frame.disk_hits),
                      static_cast<unsigned long long>(st.cache_elevation_frame.disk_misses));
        imgui_prop_row_("Elevation disk", buf, hit_tip);

        if (renderer.tally_totals_enabled())
        {
          const char* tot_tip = "Totals since Total was checked. RAM counts once per Ready tile per frame.";
          if (!hide_ram)
          {
            std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss", static_cast<unsigned long long>(st.cache_imagery.ram_hits),
                          static_cast<unsigned long long>(st.cache_imagery.ram_misses));
            imgui_prop_row_("Rasters RAM (total)", buf, tot_tip);
          }

          std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss", static_cast<unsigned long long>(st.cache_imagery.disk_hits),
                        static_cast<unsigned long long>(st.cache_imagery.disk_misses));
          imgui_prop_row_("Rasters disk (total)", buf, tot_tip);

          if (!hide_ram)
          {
            std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss",
                          static_cast<unsigned long long>(st.cache_elevation.ram_hits),
                          static_cast<unsigned long long>(st.cache_elevation.ram_misses));
            imgui_prop_row_("Elevation RAM (total)", buf, tot_tip);
          }

          std::snprintf(buf, sizeof(buf), "%llu hit / %llu miss", static_cast<unsigned long long>(st.cache_elevation.disk_hits),
                        static_cast<unsigned long long>(st.cache_elevation.disk_misses));
          imgui_prop_row_("Elevation disk (total)", buf, tot_tip);
        }

        ImGui::EndTable();
      }

      {
        bool totals = renderer.tally_totals_enabled();
        if (ImGui::Checkbox("Total", &totals))
        {
          renderer.set_tally_totals_enabled(totals);
          save_cache_prefs_();
        }
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("When on, accumulate RAM and disk hit/miss from the moment the box is checked. "
                            "Unchecking stops tracking and clears the totals.");

        ImGui::SameLine();
        if (ImGui::Checkbox("Hide RAM", &hide_ram))
          save_cache_prefs_();
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Hide RAM working-set and RAM hit/miss rows. Disk stats stay visible.");

        ImGui::SameLine();
        if (ImGui::Button("Clear hits"))
          renderer.clear_tally();
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Zero RAM and disk hit/miss counters (this frame and Total).");
      }

      {
        bool disk = renderer.disk_cache_enabled();
        if (ImGui::Checkbox("Disk cache", &disk))
        {
          renderer.set_disk_cache_enabled(disk);
          save_cache_prefs_();
        }
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("When off, tiles load from RAM or the network only (no SQLite / Cache Storage reads or writes). "
                            "Existing disk files are kept.");
        ImGui::SameLine();
#if defined(__EMSCRIPTEN__)
        ImGui::Text("Cache Storage  (%d writes this session)", renderer.stats().store_entries);
#else
        ImGui::Text("%d tiles  (%.1f MB SQLite)", renderer.stats().store_entries,
                    renderer.stats().store_bytes / (1024.0 * 1024.0));
#endif
      }

      {
        double gb = tiles::tile_store_bytes_to_gb(renderer.disk_cache_max_bytes());
#if defined(__EMSCRIPTEN__)
        ImGui::BeginDisabled();
#endif
        ImGui::InputDouble("Disk cache size", &gb, 0.1, 1.0, "%.2f GB");
        if (ImGui::IsItemDeactivatedAfterEdit() || (ImGui::IsItemEdited() && !ImGui::IsItemActive()))
        {
          renderer.set_disk_cache_max_bytes(tiles::tile_store_gb_to_bytes(gb));
          save_cache_prefs_();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("SQLite LRU cap in GB (1024^3 bytes). Default 2. Range 0.05-64. Lowering drops oldest tiles. "
                            "WASM uses the browser origin quota.");
#if defined(__EMSCRIPTEN__)
        ImGui::EndDisabled();
#endif
      }

      {
        int workers = static_cast<int>(renderer.max_concurrent_downloads());
        if (ImGui::SliderInt("Worker threads", &workers, static_cast<int>(tiles::c_min_concurrent_tile_downloads),
                             static_cast<int>(tiles::c_max_concurrent_tile_downloads)))
          renderer.set_max_concurrent_downloads(static_cast<unsigned>(workers));
        if (ImGui::IsItemDeactivatedAfterEdit())
          save_cache_prefs_();
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Simultaneous tile downloads (native threads / WASM Web Workers).");
      }

      {
        int uploads = renderer.max_gpu_uploads_per_frame();
        if (ImGui::SliderInt("GPU uploads / frame", &uploads, globe::c_min_gpu_uploads_per_frame,
                             globe::c_max_gpu_uploads_per_frame))
          renderer.set_max_gpu_uploads_per_frame(uploads);
        if (ImGui::IsItemDeactivatedAfterEdit())
          save_cache_prefs_();
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Max GPU buffer/texture writes per frame (new tiles, mesh apply, normal stitch). Lower keeps FPS "
                            "steadier; higher fills holes faster.");
      }

      if (ImGui::Button("Clear tiles"))
        renderer.clear_tiles();
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Evict all GPU tiles and the RAM imagery cache; they reload from disk (if enabled) or the network.");
      ImGui::SameLine();
      if (ImGui::Button("Clear cache"))
        renderer.clear_cache();
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Evict GPU/RAM tiles and delete the persistent disk cache; tiles reload from the network.");

      ImGui::End();
    }

    if (show_demo)
      ImGui::ShowDemoWindow(&show_demo);

    ImGui::Render();

    WGPUTextureViewDescriptor view_desc = {};
    view_desc.format                    = g_surface_config.format;
    view_desc.dimension                 = WGPUTextureViewDimension_2D;
    view_desc.mipLevelCount             = WGPU_MIP_LEVEL_COUNT_UNDEFINED;
    view_desc.arrayLayerCount           = WGPU_ARRAY_LAYER_COUNT_UNDEFINED;
    view_desc.aspect                    = WGPUTextureAspect_All;
    WGPUTextureView texture_view        = wgpuTextureCreateView(surface_texture.texture, &view_desc);

    renderer.ensure_depth(width, height);

    const bool scene_on = (show_hist || !rgb_curves.is_identity()) && viewport_hist.ensure_scene(width, height);

    const glm::vec4               cc                = renderer.get_clear_color();
    WGPURenderPassColorAttachment color_attachments = {};
    color_attachments.depthSlice                    = WGPU_DEPTH_SLICE_UNDEFINED;
    color_attachments.loadOp                        = WGPULoadOp_Clear;
    color_attachments.storeOp                       = WGPUStoreOp_Store;
    color_attachments.clearValue                    = {cc.r * cc.a, cc.g * cc.a, cc.b * cc.a, cc.a};
    color_attachments.view                          = scene_on ? viewport_hist.scene_view() : texture_view;

    WGPURenderPassDepthStencilAttachment depth_attachment = {};
    depth_attachment.view                                 = renderer.depth_view();
    depth_attachment.depthLoadOp                          = WGPULoadOp_Clear;
    depth_attachment.depthStoreOp                         = WGPUStoreOp_Store;
    depth_attachment.depthClearValue                      = 1.0f;
    depth_attachment.depthReadOnly                        = false;
    depth_attachment.stencilLoadOp                        = WGPULoadOp_Undefined;
    depth_attachment.stencilStoreOp                       = WGPUStoreOp_Undefined;
    depth_attachment.stencilReadOnly                      = true;

    WGPURenderPassDescriptor render_pass_desc = {};
    render_pass_desc.colorAttachmentCount     = 1;
    render_pass_desc.colorAttachments         = &color_attachments;
    render_pass_desc.depthStencilAttachment   = renderer.depth_view() ? &depth_attachment : nullptr;

    WGPUCommandEncoderDescriptor enc_desc = {};
    WGPUCommandEncoder           encoder  = wgpuDeviceCreateCommandEncoder(g_device, &enc_desc);
    WGPURenderPassEncoder        pass     = wgpuCommandEncoderBeginRenderPass(encoder, &render_pass_desc);

    const float aspect    = height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f;
    const bool  clouds_on = renderer.clouds_enabled();

    renderer.draw(pass, camera, aspect);

    if (clouds_on)
    {
      wgpuRenderPassEncoderEnd(pass);
      wgpuRenderPassEncoderRelease(pass);

      color_attachments.loadOp  = WGPULoadOp_Load;
      color_attachments.storeOp = WGPUStoreOp_Store;

      WGPURenderPassDescriptor cloud_pass_desc = {};
      cloud_pass_desc.colorAttachmentCount     = 1;
      cloud_pass_desc.colorAttachments         = &color_attachments;

      pass = wgpuCommandEncoderBeginRenderPass(encoder, &cloud_pass_desc);
      renderer.draw_clouds(pass, camera, aspect, glfwGetTime());
      wgpuRenderPassEncoderEnd(pass);
      wgpuRenderPassEncoderRelease(pass);

      if (!scene_on)
      {
        depth_attachment.depthLoadOp  = WGPULoadOp_Load;
        depth_attachment.depthStoreOp = WGPUStoreOp_Store;

        WGPURenderPassDescriptor ui_pass_desc = {};
        ui_pass_desc.colorAttachmentCount     = 1;
        ui_pass_desc.colorAttachments         = &color_attachments;
        ui_pass_desc.depthStencilAttachment   = renderer.depth_view() ? &depth_attachment : nullptr;
        pass                                  = wgpuCommandEncoderBeginRenderPass(encoder, &ui_pass_desc);
      }
    }

    if (scene_on)
    {
      if (!clouds_on)
      {
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
      }

      if (show_hist)
      {
        if (fit_pending)
          viewport_hist.request_bins_copy();

        hist::Plot_opts hopts;
        hopts.log_scale = hist_log;
        hopts.pretty    = ui_prefs.hist_pretty;
        hopts.overlay   = ui_prefs.hist_overlay;
        hopts.smooth    = ui_prefs.hist_smooth;
        hopts.alpha     = ui_prefs.hist_alpha;
        viewport_hist.encode(encoder, hopts);
      }

      color_attachments.view       = texture_view;
      color_attachments.loadOp     = WGPULoadOp_Clear;
      color_attachments.storeOp    = WGPUStoreOp_Store;
      color_attachments.clearValue = {0.0, 0.0, 0.0, 1.0};

      depth_attachment.depthLoadOp  = WGPULoadOp_Load;
      depth_attachment.depthStoreOp = WGPUStoreOp_Store;

      WGPURenderPassDescriptor present_desc = {};
      present_desc.colorAttachmentCount     = 1;
      present_desc.colorAttachments         = &color_attachments;
      present_desc.depthStencilAttachment   = renderer.depth_view() ? &depth_attachment : nullptr;
      pass                                  = wgpuCommandEncoderBeginRenderPass(encoder, &present_desc);
      viewport_hist.blit(pass);
      viewport_hist.overlay(pass);
    }

    ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), pass);
    wgpuRenderPassEncoderEnd(pass);

    WGPUCommandBufferDescriptor cmd_buffer_desc = {};
    WGPUCommandBuffer           cmd_buffer      = wgpuCommandEncoderFinish(encoder, &cmd_buffer_desc);
    wgpuQueueSubmit(g_queue, 1, &cmd_buffer);
    viewport_hist.poll_readback(g_instance);
    if (fit_pending)
    {
      std::uint32_t bins[hist::c_hist_max_slot];
      if (viewport_hist.take_bins(bins))
      {
        hist::fit_curves_from_bins(rgb_curves, bins, ui_prefs.hist_smooth);
        std::uint8_t lut[hist::c_hist_bins][4];
        rgb_curves.bake(lut);
        viewport_hist.upload_lut(lut);
        fit_pending = false;
      }
    }

#ifndef __EMSCRIPTEN__
    wgpuSurfacePresent(g_surface);
#if defined(IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
    wgpuDeviceTick(g_device);
#endif
#endif

    wgpuTextureViewRelease(texture_view);
    wgpuRenderPassEncoderRelease(pass);
    wgpuCommandEncoderRelease(encoder);
    wgpuCommandBufferRelease(cmd_buffer);
    if (surface_texture.texture)
      wgpuTextureRelease(surface_texture.texture);
  }
#ifdef __EMSCRIPTEN__
  EMSCRIPTEN_MAINLOOP_END;
#endif

  save_session_prefs_();
  save_cache_prefs_();
  save_ui_prefs_();
  g_session_cam    = nullptr;
  g_session_window = nullptr;
  viewport_hist.shutdown();
  renderer.shutdown();
  ImGui_ImplWGPU_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();

  wgpuSurfaceUnconfigure(g_surface);
  wgpuSurfaceRelease(g_surface);
  wgpuQueueRelease(g_queue);
  wgpuDeviceRelease(g_device);
  wgpuInstanceRelease(g_instance);

  glfwDestroyWindow(window);
  glfwTerminate();
  return 0;
}

#ifndef __EMSCRIPTEN__
#if defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#define GLFW_HAS_X11_OR_WAYLAND 1
#else
#define GLFW_HAS_X11_OR_WAYLAND 0
#endif
#ifdef _WIN32
#undef APIENTRY
#ifndef GLFW_EXPOSE_NATIVE_WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#elif defined(__APPLE__)
#ifndef GLFW_EXPOSE_NATIVE_COCOA
#define GLFW_EXPOSE_NATIVE_COCOA
#endif
#elif GLFW_HAS_X11_OR_WAYLAND
#ifndef GLFW_EXPOSE_NATIVE_X11
#define GLFW_EXPOSE_NATIVE_X11
#endif
#ifndef GLFW_EXPOSE_NATIVE_WAYLAND
#if defined(__has_include) && __has_include(<wayland-client.h>)
#define GLFW_EXPOSE_NATIVE_WAYLAND
#endif
#endif
#endif
#include <GLFW/glfw3native.h>
#endif

namespace
{
void glfw_error_callback_(int error, const char* description)
{
  std::fprintf(stderr, "GLFW Error %d: %s\n", error, description);
}

void clamp_session_window_(ui::Session_prefs& p)
{
  ui::clamp_session_prefs(p);
  int           count = 0;
  GLFWmonitor** mons  = glfwGetMonitors(&count);
  if (mons == nullptr || count < 1)
    return;

  bool hit = false;
  for (int i = 0; i < count; ++i)
  {
    int mx = 0, my = 0, mw = 0, mh = 0;
    glfwGetMonitorWorkarea(mons[i], &mx, &my, &mw, &mh);
    if (p.window_x + p.window_w > mx && p.window_x < mx + mw && p.window_y + p.window_h > my && p.window_y < my + mh)
      hit = true;
  }
  if (!hit)
  {
    int mx = 0, my = 0, mw = 0, mh = 0;
    glfwGetMonitorWorkarea(glfwGetPrimaryMonitor(), &mx, &my, &mw, &mh);
    p.window_x = mx + 40;
    p.window_y = my + 40;
    if (p.window_w > mw)
      p.window_w = mw;
    if (p.window_h > mh)
      p.window_h = mh;
  }
}

void fill_session_prefs_(ui::Session_prefs& p)
{
  p = ui::Session_prefs{};
#ifndef __EMSCRIPTEN__
  if (g_session_window != nullptr)
  {
    p.window_x   = g_restore_x;
    p.window_y   = g_restore_y;
    p.window_w   = g_restore_w;
    p.window_h   = g_restore_h;
    p.maximized  = glfwGetWindowAttrib(g_session_window, GLFW_MAXIMIZED) != 0;
    p.has_window = true;
    if (glfwGetWindowAttrib(g_session_window, GLFW_ICONIFIED) == 0 && !p.maximized)
    {
      glfwGetWindowPos(g_session_window, &p.window_x, &p.window_y);
      glfwGetWindowSize(g_session_window, &p.window_w, &p.window_h);
    }
  }
#endif
  if (g_session_cam != nullptr)
  {
    p.eye      = g_session_cam->eye_ecef();
    p.target   = g_session_cam->target_ecef();
    p.up       = g_session_cam->up_ecef();
    p.has_pose = true;
  }
}

void save_session_prefs_()
{
  ui::Session_prefs p;
  fill_session_prefs_(p);
  std::string err;
  ui::session_prefs_save(p, err);
}

#ifdef __EMSCRIPTEN__
const char* session_beforeunload_(int, const void*, void*)
{
  save_session_prefs_();
  return nullptr;
}
#endif

void save_request_log_(globe::Globe_renderer& renderer, std::string& status)
{
  tiles::Tile_manifest man;
  man.urls = renderer.request_log();
  std::string err;
  if (man.save_file(man.default_file_path(), err))
  {
    status = "Logged " + std::to_string(man.urls.size()) + " tile URLs";
#ifdef __EMSCRIPTEN__
    std::string text;
    man.to_text(text);
    flightsim_camera_path_download("camera_path_tiles.txt", text.c_str());
    status += " (download)";
#endif
  }
  else
    status = err;
}

void imgui_prop_row_(const char* name, const char* value, const char* tip)
{
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  ImGui::TextUnformatted(name);
  if (tip != nullptr && ImGui::IsItemHovered())
    ImGui::SetTooltip("%s", tip);

  ImGui::TableNextColumn();
  ImGui::TextUnformatted(value);
}

bool draw_curve_editor_(hist::Rgb_curves& curves, int channel, int& drag_idx)
{
  if (channel < 0 || channel >= hist::c_hist_channels)
    return false;

  bool dirty = false;
  if (ImGui::Button("Reset"))
  {
    curves.reset_channel(channel);
    drag_idx = -1;
    dirty    = true;
  }

  const ImVec2 avail = ImGui::GetContentRegionAvail();
  float        side  = avail.x;
  if (avail.y < side)
    side = avail.y;

  if (side < 128.0f)
    side = 128.0f;

  const ImVec2 plot_sz(side, side);
  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  char         plot_id[24];
  std::snprintf(plot_id, sizeof(plot_id), "curve_plot_%d", channel);
  ImGui::InvisibleButton(plot_id, plot_sz);

  ImDrawList*  dl = ImGui::GetWindowDrawList();
  const ImVec2 p1(p0.x + plot_sz.x, p0.y + plot_sz.y);
  dl->AddRectFilled(p0, p1, IM_COL32(18, 18, 18, 255));
  dl->AddRect(p0, p1, IM_COL32(70, 70, 70, 255));
  for (int g = 1; g < 4; ++g)
  {
    const float t = static_cast<float>(g) * 0.25f;
    const float x = p0.x + t * plot_sz.x;
    const float y = p0.y + t * plot_sz.y;
    dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y), IM_COL32(40, 40, 40, 255));
    dl->AddLine(ImVec2(p0.x, y), ImVec2(p1.x, y), IM_COL32(40, 40, 40, 255));
  }

  auto to_screen = [p0, plot_sz](float x, float y)
  { return ImVec2(p0.x + x * plot_sz.x, p0.y + (1.0f - y) * plot_sz.y); };

  auto from_screen = [p0, plot_sz](ImVec2 p)
  { return ImVec2((p.x - p0.x) / plot_sz.x, 1.0f - (p.y - p0.y) / plot_sz.y); };

  const ImU32 cols[hist::c_hist_channels] = {IM_COL32(255, 70, 70, 255), IM_COL32(70, 220, 70, 255),
                                             IM_COL32(80, 150, 255, 255)};
  const ImU32 col                         = cols[channel];

  const float               hit_r   = 10.0f;
  int                       hit_idx = -1;
  float                     hit_d2  = hit_r * hit_r;
  const ImVec2              mouse   = ImGui::GetIO().MousePos;
  const hist::Curve_channel& ch     = curves.ch[channel];
  for (int i = 0; i < static_cast<int>(ch.pts.size()); ++i)
  {
    const ImVec2 s  = to_screen(ch.pts[static_cast<std::size_t>(i)].x, ch.pts[static_cast<std::size_t>(i)].y);
    const float  dx = mouse.x - s.x;
    const float  dy = mouse.y - s.y;
    const float  d2 = dx * dx + dy * dy;
    if (d2 <= hit_d2)
    {
      hit_d2  = d2;
      hit_idx = i;
    }
  }

  if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hit_idx >= 0)
  {
    if (curves.delete_point(channel, hit_idx))
    {
      drag_idx = -1;
      dirty    = true;
    }
  }

  if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
  {
    if (hit_idx >= 0)
      drag_idx = hit_idx;
    else
    {
      const ImVec2 uv    = from_screen(mouse);
      const int    added = curves.add_point(channel, uv.x, uv.y);
      if (added >= 0)
      {
        drag_idx = added;
        dirty    = true;
      }
    }
  }

  if (drag_idx >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsItemActive())
  {
    const ImVec2 uv = from_screen(mouse);
    curves.move_point(channel, drag_idx, uv.x, uv.y);
    dirty = true;
  }

  if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    drag_idx = -1;

  if (ch.pts.size() >= 2)
  {
    for (std::size_t i = 0; i + 1 < ch.pts.size(); ++i)
    {
      const ImVec2 a = to_screen(ch.pts[i].x, ch.pts[i].y);
      const ImVec2 b = to_screen(ch.pts[i + 1].x, ch.pts[i + 1].y);
      dl->AddLine(a, b, col, 2.5f);
    }

    for (const hist::Curve_point& pt : ch.pts)
      dl->AddCircleFilled(to_screen(pt.x, pt.y), 5.0f, col);
  }

  return dirty;
}

bool pick_surface_(camera::Globe_camera& cam, globe::Globe_renderer& renderer, double x, double y, double vw, double vh,
                   glm::dvec3& hit)
{
  glm::dvec3 origin, dir;
  if (!cam.world_ray(x, y, vw, vh, origin, dir))
    return false;

  if (renderer.pick_terrain(origin, dir, hit))
    return true;
  return camera::Globe_camera::pick_sea_level(origin, dir, hit);
}

bool pick_orbit_tilt_pivot_(camera::Globe_camera& cam, globe::Globe_renderer& renderer, double x, double y, double vw,
                            double vh, glm::dvec3& hit)
{
  if (pick_surface_(cam, renderer, x, y, vw, vh, hit))
    return true;

  glm::dvec3 origin, dir;
  if (!cam.world_ray(x, y, vw, vh, origin, dir))
    return false;

  const double t       = glm::dot(-origin, dir);
  glm::dvec3   closest = origin + dir * (t > 0.0 ? t : 0.0);
  const double len     = glm::length(closest);
  if (len < 1.0)
    closest = origin;

  hit = glm::normalize(closest) * geo::c_earth_radius;
  return true;
}

// Smoothed 1/FPS so keyboard motion is constant across frame-rate changes.
float key_nav_dt_(const ImGuiIO& io)
{
  if (io.Framerate <= 1.0f)
  {
    if (io.DeltaTime <= 0.0f)
      return 1.0f / 60.0f;
    else
      return io.DeltaTime;
  }
  else
    return 1.0f / io.Framerate;
}

void set_fpv_mouse_capture_(GLFWwindow* window, ImGuiIO& io, bool captured)
{
  if (captured)
  {
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
  }
  else
  {
    io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
  }
}

void gamepad_stick_deadzone_(float x, float y, float dz, float& ox, float& oy)
{
  const float mag = std::sqrt(x * x + y * y);
  if (mag > dz)
  {
    ox = x;
    oy = y;
  }
  else
  {
    ox = 0.0f;
    oy = 0.0f;
  }
}

float gamepad_trigger_01_(float axis, float dz)
{
  const float t = (axis + 1.0f) * 0.5f;
  if (t > dz)
    return (t - dz) / (1.0f - dz);

  return 0.0f;
}

bool poll_gamepad_(GLFWgamepadstate& out)
{
#ifdef __EMSCRIPTEN__
  (void)out;
  return false;
#else
  for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; ++id)
  {
    if (glfwGetGamepadState(id, &out) == GLFW_TRUE)
      return true;
  }
  return false;
#endif
}

// Linear in altitude; 1.0 at 1000 km. Floor/ceil keep close-up and deep-space usable.
double key_nav_alt_scale_(double range_m)
{
  constexpr double c_ref_alt_m = 1.0e6;
  const double     s           = range_m / c_ref_alt_m;
  if (s < 0.04)
    return 0.04;

  if (s > 8.0)
    return 8.0;

  return s;
}

void resize_surface_(int width, int height)
{
  g_surface_config.width = g_surface_width = width;
  g_surface_config.height = g_surface_height = height;
  wgpuSurfaceConfigure(g_surface, &g_surface_config);
}

// data/basemaps.json defines the selectable imagery sources (see basemap_config.h). If it
// cannot be found/parsed, fall back to a minimal built-in catalog so the app still runs.
std::vector<tiles::Basemap_def> load_basemaps_or_default_()
{
  std::vector<std::filesystem::path> candidates;
#ifdef __EMSCRIPTEN__
  candidates.emplace_back("/basemaps.json"); // --preload-file, mounted at the virtual FS root
#else
  candidates.emplace_back("basemaps.json");
  candidates.emplace_back("data/basemaps.json");
#if defined(_WIN32)
  {
    wchar_t module_path[MAX_PATH] = {};
    DWORD   n                     = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (n > 0 && n < MAX_PATH)
      candidates.emplace_back(std::filesystem::path(module_path).parent_path() / "basemaps.json");
  }
#endif
#ifdef EMGUI_DATA_DIR
  candidates.emplace_back(std::filesystem::path(EMGUI_DATA_DIR) / "basemaps.json");
#endif
  candidates.emplace_back("../data/basemaps.json");
  candidates.emplace_back("../../data/basemaps.json");
#endif

  for (const auto& candidate : candidates)
  {
    std::vector<tiles::Basemap_def> catalog;
    std::string                     error;
    if (tiles::load_basemap_config(candidate.string(), catalog, error))
    {
      std::fprintf(stderr, "Loaded basemap catalog: %s (%zu entries)\n", candidate.string().c_str(), catalog.size());
      return catalog;
    }
  }

  std::fprintf(stderr, "basemaps.json not found/invalid; using built-in default catalog\n");
  return {
      {"esri_world_imagery", "Esri World Imagery",
       "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}",
       "Esri, Maxar, Earthstar Geographics, GIS User Community", "https://www.esri.com/", 22},
      {"osm", "OpenStreetMap", "https://tile.openstreetmap.org/{z}/{x}/{y}.png", "(c) OpenStreetMap contributors",
       "https://www.openstreetmap.org/", 19},
  };
}

#if defined(IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
WGPUAdapter request_adapter_(wgpu::Instance& instance)
{
  wgpu::Adapter               acquired_adapter;
  wgpu::RequestAdapterOptions adapter_options;
  auto on_request_adapter = [&](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView message)
  {
    if (status != wgpu::RequestAdapterStatus::Success)
    {
      std::printf("Failed to get an adapter: %s\n", message.data);
      return;
    }
    acquired_adapter = std::move(adapter);
  };

  wgpu::Future wait_adapter_func{
      instance.RequestAdapter(&adapter_options, wgpu::CallbackMode::WaitAnyOnly, on_request_adapter)};
  const wgpu::WaitStatus wait_status_adapter = instance.WaitAny(wait_adapter_func, UINT64_MAX);
  if (acquired_adapter == nullptr || wait_status_adapter != wgpu::WaitStatus::Success)
  {
    std::fprintf(stderr, "WebGPU RequestAdapter failed (wait_status=%d)\n", (int)wait_status_adapter);
    return nullptr;
  }
  return acquired_adapter.MoveToCHandle();
}

WGPUDevice request_device_(wgpu::Instance& instance, wgpu::Adapter& adapter)
{
  wgpu::DeviceDescriptor device_desc;
  device_desc.SetDeviceLostCallback(
      wgpu::CallbackMode::AllowSpontaneous,
      [](const wgpu::Device&, wgpu::DeviceLostReason type, wgpu::StringView msg)
      {
        std::fprintf(stderr, "%s error: %s\n", ImGui_ImplWGPU_GetDeviceLostReasonName((WGPUDeviceLostReason)type), msg.data);
      });
  device_desc.SetUncapturedErrorCallback(
      [](const wgpu::Device&, wgpu::ErrorType type, wgpu::StringView msg)
      { std::fprintf(stderr, "%s error: %s\n", ImGui_ImplWGPU_GetErrorTypeName((WGPUErrorType)type), msg.data); });

  wgpu::Device acquired_device;
  auto         on_request_device = [&](wgpu::RequestDeviceStatus status, wgpu::Device local_device, wgpu::StringView message)
  {
    if (status != wgpu::RequestDeviceStatus::Success)
    {
      std::printf("Failed to get a device: %s\n", message.data);
      return;
    }
    acquired_device = std::move(local_device);
  };

  wgpu::Future wait_device_func{adapter.RequestDevice(&device_desc, wgpu::CallbackMode::WaitAnyOnly, on_request_device)};
  const wgpu::WaitStatus wait_status_device = instance.WaitAny(wait_device_func, UINT64_MAX);
  if (acquired_device == nullptr || wait_status_device != wgpu::WaitStatus::Success)
  {
    std::fprintf(stderr, "WebGPU RequestDevice failed (wait_status=%d)\n", (int)wait_status_device);
    return nullptr;
  }
  return acquired_device.MoveToCHandle();
}
#elif defined(IMGUI_IMPL_WEBGPU_BACKEND_WGPU)
void handle_request_adapter_(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void* userdata1,
                             void* /*userdata2*/)
{
  if (status == WGPURequestAdapterStatus_Success)
    *static_cast<WGPUAdapter*>(userdata1) = adapter;
  else
    std::printf("Request_adapter status=%#.8x message=%.*s\n", status, (int)message.length, message.data);
}

void handle_request_device_(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void* userdata1,
                             void* /*userdata2*/)
{
  if (status == WGPURequestDeviceStatus_Success)
    *static_cast<WGPUDevice*>(userdata1) = device;
  else
    std::printf("Request_device status=%#.8x message=%.*s\n", status, (int)message.length, message.data);
}

void handle_uncaptured_error_(WGPUDevice const*, WGPUErrorType type, WGPUStringView message, void*, void*)
{
  std::fprintf(stderr, "WebGPU error %#.8x: %.*s\n", (unsigned)type, (int)message.length, message.data);
}

// wgpu-native v24: WaitAny is unimplemented; drive async ops via ProcessEvents.
WGPUAdapter request_adapter_(WGPUInstance& instance)
{
  WGPURequestAdapterOptions      adapter_options = {};
  WGPUAdapter                    local_adapter   = nullptr;
  WGPURequestAdapterCallbackInfo adapter_cb      = {};
  adapter_cb.mode                                = WGPUCallbackMode_AllowProcessEvents;
  adapter_cb.callback                            = handle_request_adapter_;
  adapter_cb.userdata1                           = &local_adapter;

  wgpuInstanceRequestAdapter(instance, &adapter_options, adapter_cb);
  while (!local_adapter)
    wgpuInstanceProcessEvents(instance);
  return local_adapter;
}

WGPUDevice request_device_(WGPUInstance& instance, WGPUAdapter& adapter)
{
  WGPUDevice                    local_device = nullptr;
  WGPUDeviceDescriptor          device_desc  = {};
  device_desc.uncapturedErrorCallbackInfo.callback = handle_uncaptured_error_;
  WGPURequestDeviceCallbackInfo device_cb    = {};
  device_cb.mode                             = WGPUCallbackMode_AllowProcessEvents;
  device_cb.callback                         = handle_request_device_;
  device_cb.userdata1                        = &local_device;
  wgpuAdapterRequestDevice(adapter, &device_desc, device_cb);
  while (!local_device)
    wgpuInstanceProcessEvents(instance);
  return local_device;
}
#endif

bool init_wgpu_(GLFWwindow* window)
{
  WGPUTextureFormat preferred_fmt = WGPUTextureFormat_Undefined;

#if defined(IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
  // Dawn / emdawnwebgpu (webgpu-headers with InstanceCapabilities).
  wgpu::InstanceDescriptor instance_desc        = {};
  instance_desc.capabilities.timedWaitAnyEnable = true;
  wgpu::Instance instance                       = wgpu::CreateInstance(&instance_desc);

  wgpu::Adapter adapter = request_adapter_(instance);
  if (!adapter)
    return false;

  ImGui_ImplWGPU_DebugPrintAdapterInfo(adapter.Get());
  g_device = request_device_(instance, adapter);
  if (!g_device)
    return false;

#ifdef __EMSCRIPTEN__
  wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector canvas_desc = {};
  canvas_desc.selector                                        = "#canvas";
  wgpu::SurfaceDescriptor surface_desc                        = {};
  surface_desc.nextInChain                                    = &canvas_desc;
  g_surface                                                   = instance.CreateSurface(&surface_desc).MoveToCHandle();
#else
  g_surface = create_wgpu_surface_(instance.Get(), window);
#endif
  if (!g_surface)
    return false;

  g_instance = instance.MoveToCHandle();

  WGPUSurfaceCapabilities surface_capabilities = {};
  wgpuSurfaceGetCapabilities(g_surface, adapter.Get(), &surface_capabilities);
  preferred_fmt = surface_capabilities.formats[0];

#elif defined(IMGUI_IMPL_WEBGPU_BACKEND_WGPU)
  (void)window;
  // Default instance (wgpu-native: no timed WaitAny).
  g_instance = wgpuCreateInstance(nullptr);

  wgpuSetLogCallback([](WGPULogLevel level, WGPUStringView msg, void*)
                     { std::fprintf(stderr, "%s: %.*s\n", ImGui_ImplWGPU_GetLogLevelName(level), (int)msg.length, msg.data); },
                     nullptr);
  wgpuSetLogLevel(WGPULogLevel_Warn);

  WGPUAdapter adapter = request_adapter_(g_instance);
  ImGui_ImplWGPU_DebugPrintAdapterInfo(adapter);
  g_device = request_device_(g_instance, adapter);

  g_surface = create_wgpu_surface_(g_instance, window);
  if (!g_surface)
    return false;

  WGPUSurfaceCapabilities surface_capabilities = {};
  wgpuSurfaceGetCapabilities(g_surface, adapter, &surface_capabilities);
  preferred_fmt = surface_capabilities.formats[0];
#endif

  g_surface_config.presentMode = WGPUPresentMode_Fifo;
  g_surface_config.alphaMode   = WGPUCompositeAlphaMode_Auto;
  g_surface_config.usage       = WGPUTextureUsage_RenderAttachment;
  g_surface_config.width       = static_cast<uint32_t>(g_surface_width);
  g_surface_config.height      = static_cast<uint32_t>(g_surface_height);
  g_surface_config.device      = g_device;
  g_surface_config.format      = preferred_fmt;

  wgpuSurfaceConfigure(g_surface, &g_surface_config);
  g_queue = wgpuDeviceGetQueue(g_device);
  return true;
}

#ifndef __EMSCRIPTEN__
WGPUSurface create_wgpu_surface_(const WGPUInstance& instance, GLFWwindow* window)
{
  ImGui_ImplWGPU_CreateSurfaceInfo create_info = {};
  create_info.Instance                         = instance;
#if defined(GLFW_EXPOSE_NATIVE_COCOA)
  create_info.System    = "cocoa";
  create_info.RawWindow = (void*)glfwGetCocoaWindow(window);
  return ImGui_ImplWGPU_CreateWGPUSurfaceHelper(&create_info);
#elif defined(GLFW_EXPOSE_NATIVE_WAYLAND)
  if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND)
  {
    create_info.System     = "wayland";
    create_info.RawDisplay = (void*)glfwGetWaylandDisplay();
    create_info.RawSurface = (void*)glfwGetWaylandWindow(window);
    return ImGui_ImplWGPU_CreateWGPUSurfaceHelper(&create_info);
  }
#elif defined(GLFW_EXPOSE_NATIVE_X11)
  if (glfwGetPlatform() == GLFW_PLATFORM_X11)
  {
    create_info.System     = "x11";
    create_info.RawWindow  = (void*)glfwGetX11Window(window);
    create_info.RawDisplay = (void*)glfwGetX11Display();
    return ImGui_ImplWGPU_CreateWGPUSurfaceHelper(&create_info);
  }
#elif defined(GLFW_EXPOSE_NATIVE_WIN32)
  create_info.System      = "win32";
  create_info.RawWindow   = (void*)glfwGetWin32Window(window);
  create_info.RawInstance = (void*)::GetModuleHandle(nullptr);
  return ImGui_ImplWGPU_CreateWGPUSurfaceHelper(&create_info);
#else
#error "Unsupported WebGPU native platform!"
#endif
  return nullptr;
}
#endif
} // namespace

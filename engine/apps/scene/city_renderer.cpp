#include "city_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <span>
#include <vector>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {

gpu::PipelineDesc mesh_pipeline_desc(const gpu::ShaderBlob* shader, DrawTarget target) {
  gpu::PipelineDesc pd;
  pd.shader = shader ? shader : target == DrawTarget::HdrPbr ? &shaders::pbr : &shaders::mesh;
  if (target != DrawTarget::Ldr) pd.color_format = gpu::Format::RGBA16Float;
  if (target == DrawTarget::HdrPbr) {
    pd.textures = 3;  // binding 1 환경, binding 3 DFG LUT, binding 4 그림자 아틀라스
    pd.frame_uniform_size = sizeof(FrameLightBlock);  // binding 8 광원·그림자 단계
  }
  pd.vertex.stride = sizeof(CityVertex);
  pd.vertex.attribute_count = 3;
  pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x3, offsetof(CityVertex, px)};
  pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x3, offsetof(CityVertex, nx)};
  pd.vertex.attributes[2] = {2, gpu::VertexFormat::Float32x3, offsetof(CityVertex, r)};
  pd.cull = gpu::CullMode::Back;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.uniform_size = sizeof(MeshUniforms);
  return pd;
}

namespace {
constexpr double kDeg = 3.14159265358979323846 / 180.0;

// 정점들을 감싸는 구 (상자 가운데와 가장 먼 점)
void bounds(std::span<const CityVertex> v, DVec3& center, double& radius) {
  if (v.empty()) {
    center = {};
    radius = 0;
    return;
  }
  double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
  for (const CityVertex& p : v) {
    const double c[3] = {p.px, p.py, p.pz};
    for (int i = 0; i < 3; ++i) {
      lo[i] = std::min(lo[i], c[i]);
      hi[i] = std::max(hi[i], c[i]);
    }
  }
  center = {(lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5, (lo[2] + hi[2]) * 0.5};
  double r2 = 0;
  for (const CityVertex& p : v) {
    const double dx = p.px - center.x, dy = p.py - center.y, dz = p.pz - center.z;
    r2 = std::max(r2, dx * dx + dy * dy + dz * dz);
  }
  radius = std::sqrt(r2);
}
}  // namespace

bool CityRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader,
                              std::string* error) {
  // 앞의 파이프라인은 장치가 끝날 때 함께 지운다
  if (name == "pbr") {
    const gpu::PipelineHandle p = device.create_pipeline(mesh_pipeline_desc(&shader, DrawTarget::HdrPbr));
    if (!p.id) {
      if (error) *error = device.last_error();
      return false;
    }
    hdr_pbr_ = p;
    return true;
  }
  const gpu::PipelineHandle a = device.create_pipeline(mesh_pipeline_desc(&shader, DrawTarget::Ldr));
  const gpu::PipelineHandle b = a.id ? device.create_pipeline(mesh_pipeline_desc(&shader, DrawTarget::HdrClassic)) : a;
  if (!a.id || !b.id) {
    if (error) *error = device.last_error();
    return false;
  }
  pipeline_ = a;
  hdr_classic_ = b;
  return true;
}

Camera OrbitCamera::camera() const {
  const double cp = std::cos(pitch * kDeg), sp = std::sin(pitch * kDeg);
  const double cy = std::cos(yaw * kDeg), sy = std::sin(yaw * kDeg);
  Camera cam;
  cam.target = kCityBase + target;
  cam.eye = cam.target + DVec3{distance * cp * sy, distance * sp, distance * cp * cy};
  cam.fov_y = fov_deg * kPi / 180.0f;
  cam.near_plane = std::max(0.1f, float(distance * 0.003));
  return cam;
}

void OrbitCamera::orbit(double dx_px, double dy_px) {
  yaw = std::fmod(yaw - dx_px * 0.3 + 360.0, 360.0);
  pitch = std::clamp(pitch + dy_px * 0.3, 2.0, 89.0);
}

void OrbitCamera::zoom(double wheel_steps) {
  distance = std::clamp(distance * std::pow(0.9, wheel_steps), 5.0, 3000.0);
}

void OrbitCamera::pan(double dx_px, double dy_px, double viewport_height_px) {
  // 화면 한 픽셀이 목표점 거리에서 몇 미터인지로 땅 위(수평)에서 옮긴다.
  const double meters_per_px =
      2.0 * distance * std::tan(fov_deg * kDeg * 0.5) / std::max(1.0, viewport_height_px);
  const double cy = std::cos(yaw * kDeg), sy = std::sin(yaw * kDeg);
  // 화면 오른쪽 = (cos yaw, 0, -sin yaw), 화면 위(땅에 눕힘) = 카메라에서 목표로 = (-sin yaw, 0, -cos yaw)
  target.x += (-dx_px * cy + dy_px * -sy) * meters_per_px;
  target.z += (dx_px * sy + dy_px * -cy) * meters_per_px;
}

bool CityRenderer::init(gpu::Device& device, std::string* error) {
  mesh_ = build_city_mesh(error);
  if (mesh_.triangles.empty()) return false;
  pipeline_ = device.create_pipeline(mesh_pipeline_desc());
  hdr_classic_ = device.create_pipeline(mesh_pipeline_desc(nullptr, DrawTarget::HdrClassic));
  hdr_pbr_ = device.create_pipeline(mesh_pipeline_desc(nullptr, DrawTarget::HdrPbr));
  vertices_ = device.create_buffer({mesh_.triangles.size() * sizeof(CityVertex), gpu::BufferUsage::Vertex},
                                   gpu::as_bytes(std::span<const CityVertex>(mesh_.triangles)));
  uniforms_ = device.create_buffer({gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  bounds(mesh_.triangles, mesh_center_, mesh_radius_);
  if (!pipeline_.id || !hdr_classic_.id || !hdr_pbr_.id || !vertices_.id || !uniforms_.id) {
    if (error) *error = device.last_error();
    return false;
  }
  return true;
}

void CityRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, uint32_t width,
                        uint32_t height, const Camera& cam, const CityDrawOptions& options,
                        std::span<const gpu::Draw> extra) {
  const float aspect = float(width) / float(std::max<uint32_t>(height, 1));
  MeshUniforms u{cam.view_proj(aspect), cam.model_relative(kCityBase), options.light.sun_dir, {1, 1, 1, 0.6f},
                 {float(options.mode), 0, 0, 0}};
  u.sun_color = options.light.sun_color;
  device.write_buffer(uniforms_, 0, gpu::as_bytes(u));
  const gpu::PipelineHandle pipeline = options.target == DrawTarget::HdrPbr       ? hdr_pbr_
                                       : options.target == DrawTarget::HdrClassic ? hdr_classic_
                                                                                  : pipeline_;
  const bool pbr = options.target == DrawTarget::HdrPbr;
  auto bind = [&](gpu::Draw& d) {
    d.pipeline = pipeline;
    if (pbr) {
      d.texture = options.light.env;
      d.more[0] = options.light.dfg;
      d.more[1] = options.light.shadow;
      d.frame_uniforms = options.light.frame;
    }
  };
  std::vector<gpu::Draw> draws;
  if (options.city && synced_) {
    for (auto& [key, c] : cells_) {
      if (!c.count) continue;
      gpu::Draw d;
      bind(d);
      d.vertices = c.vertices;
      d.count = c.count;
      d.uniforms = uniforms_;
      d.clip = options.clip;
      d.clip_rect = options.clip_rect;
      draws.push_back(d);
    }
  } else if (options.city) {
    gpu::Draw d;
    bind(d);
    d.vertices = vertices_;
    d.count = uint32_t(mesh_.triangles.size());
    d.uniforms = uniforms_;
    d.clip = options.clip;
    d.clip_rect = options.clip_rect;
    draws.push_back(d);
  }
  draws.insert(draws.end(), extra.begin(), extra.end());
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = options.load;
  pass.label = "prism.city/cells";
  for (int i = 0; i < 4; ++i) pass.clear[i] = kSkyClear[i];
  device.render(pass, draws);
}

size_t CityRenderer::sync(gpu::Device& device, const std::map<city::CellKey, city::PreviewCell>& cells,
                          const std::function<bool(const city::CellKey&)>& keep) {
  size_t uploaded = 0;
  // 사라진 칸과 내린 칸
  for (auto it = cells_.begin(); it != cells_.end();) {
    if (!cells.count(it->first) || (keep && !keep(it->first))) {
      if (it->second.vertices.id) device.destroy_buffer(it->second.vertices);
      it = cells_.erase(it);
    } else {
      ++it;
    }
  }
  // 바뀌었거나 새로 생긴 칸
  for (const auto& [key, cell] : cells) {
    if (keep && !keep(key)) continue;
    GpuCell& g = cells_[key];
    if (g.ready && g.hash == cell.hash) continue;
    if (g.vertices.id) device.destroy_buffer(g.vertices);
    g = GpuCell{};
    g.hash = cell.hash;
    g.ready = true;
    if (!cell.triangles.empty()) {
      g.vertices = device.create_buffer({cell.triangles.size() * sizeof(CityVertex), gpu::BufferUsage::Vertex},
                                        gpu::as_bytes(std::span<const CityVertex>(cell.triangles)));
      g.count = g.vertices.id ? uint32_t(cell.triangles.size()) : 0;
      bounds(std::span<const CityVertex>(cell.triangles), g.center, g.radius);
    }
    ++uploaded;
  }
  synced_ = true;
  return uploaded;
}

void CityRenderer::shadow_casters(const Camera& camera, std::vector<ShadowCaster>& out) const {
  const Mat4 model = camera.model_relative(kCityBase);
  auto add = [&](gpu::BufferHandle vb, uint32_t count, DVec3 c, double r) {
    if (!vb.id || !count) return;
    ShadowCaster sc;
    sc.vertices = vb;
    sc.count = count;
    sc.stride = sizeof(CityVertex);
    sc.model = model;
    sc.center = to_float(kCityBase + c - camera.eye);
    sc.radius = float(r);
    out.push_back(sc);
  };
  if (!synced_) {
    add(vertices_, uint32_t(mesh_.triangles.size()), mesh_center_, mesh_radius_);
    return;
  }
  for (const auto& [key, c] : cells_) add(c.vertices, c.count, c.center, c.radius);
}

size_t CityRenderer::triangle_count() const {
  if (!synced_) return mesh_.triangles.size() / 3;
  size_t n = 0;
  for (const auto& [k, c] : cells_) n += c.count / 3;
  return n;
}

bool RenderTargets::ensure(gpu::Device& device, uint32_t w, uint32_t h) {
  if (w == width && h == height && color.id) return true;
  if (color.id) device.destroy_texture(color);
  if (depth.id) device.destroy_texture(depth);
  color = device.create_texture({w, h, gpu::Format::RGBA8Unorm});
  depth = device.create_texture({w, h, gpu::Format::Depth32Float});
  width = w;
  height = h;
  return color.id && depth.id;
}

int covered_percent(std::span<const uint8_t> rgba) {
  auto expect = [](float v) { return int(v * 255.0f + 0.5f); };
  size_t covered = 0;
  const size_t total = rgba.size() / 4;
  for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
    bool sky = true;
    for (size_t c = 0; c < 3; ++c)
      if (std::abs(int(rgba[i + c]) - expect(kSkyClear[c])) > 2) sky = false;
    if (!sky) ++covered;
  }
  return total ? int(covered * 100 / total) : 0;
}

}  // namespace prism::scene

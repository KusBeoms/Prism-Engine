#include "city_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <cstring>
#include <span>
#include <vector>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {

namespace {
constexpr uint32_t kSlots = 6;  // 유니폼 칸: 보통 + LOD 색 셋 + 컬링 색 둘
// LOD 보기 색 (노드 쪽 lod_color와 같다): 0 초록, 1 노랑, 2 주황
const Vec4 kLodColors[3] = {{0.25f, 0.8f, 0.3f, 0.6f}, {0.95f, 0.85f, 0.2f, 0.6f}, {0.95f, 0.5f, 0.15f, 0.6f}};
}  // namespace

gpu::PipelineDesc mesh_pipeline_desc(const gpu::ShaderBlob* shader, DrawTarget target) {
  gpu::PipelineDesc pd;
  pd.shader = shader ? shader : target == DrawTarget::HdrPbr ? &shaders::pbr : &shaders::mesh;
  if (target != DrawTarget::Ldr) pd.color_format = gpu::Format::RGBA16Float;
  if (target == DrawTarget::HdrPbr) {
    pd.textures = 9;  // binding 1 환경, 3 DFG LUT, 4 그림자 아틀라스, 5 프로브, 6 앞 장면(화면 반사), 7 평면 반사, 12 구름 그림자, 13 비 가림, 14 광선 그림 아틀라스
    pd.frame_uniform_size = sizeof(FrameLightBlock);  // binding 8 광원·그림자 단계
    pd.storage = true;  // binding 9~11 레이트레이싱 BVH (C6)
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
gpu::PipelineHandle snow_pipeline(gpu::Device& device, const gpu::ShaderBlob* shader) {
  gpu::PipelineDesc pd = mesh_pipeline_desc(shader, DrawTarget::HdrPbr);
  pd.fragment_entry = "fs_snow";
  return device.create_pipeline(pd);
}

// 광선도 자르는 면도 없는 화면용 (fs_main과 같은 그림). shader가 없으면 광선 코드를 뺀 판으로 만든다
gpu::PipelineHandle opaque_pipeline(gpu::Device& device, const gpu::ShaderBlob* shader) {
  gpu::PipelineDesc pd = mesh_pipeline_desc(shader ? shader : &shaders::pbr_raster, DrawTarget::HdrPbr);
  pd.fragment_entry = "fs_opaque";
  return device.create_pipeline(pd);
}

constexpr double kDeg = 3.14159265358979323846 / 180.0;

// 레이트레이싱 BVH (C6): 정점 셋이 삼각형 하나, 바탕색은 세 정점색의 평균 (선형)
std::shared_ptr<const gfx::RtMesh> city_rt_mesh(std::span<const CityVertex> v) {
  std::vector<gfx::RtTriangle> tris;
  tris.reserve(v.size() / 3);
  for (size_t i = 0; i + 2 < v.size(); i += 3) {
    gfx::RtTriangle t;
    for (size_t k = 0; k < 3; ++k) t.v[k] = {v[i + k].px, v[i + k].py, v[i + k].pz};
    t.albedo = gfx::rt_pack_color((v[i].r + v[i + 1].r + v[i + 2].r) / 3, (v[i].g + v[i + 1].g + v[i + 2].g) / 3,
                                  (v[i].b + v[i + 1].b + v[i + 2].b) / 3);
    t.material = gfx::rt_pack_material(0.8f, 0.0f);  // 도시 칸의 PBR 재질 (MeshUniforms 기본)과 같다
    tris.push_back(t);
  }
  return gfx::build_rt_mesh(tris);
}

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
    opaque_pbr_ = opaque_pipeline(device, &shader);  // 고친 셰이더에 fs_opaque가 없으면 fs_main으로 그린다
    snow_pbr_ = snow_pipeline(device, &shader);
    if (!snow_pbr_.id) snow_pbr_ = p;  // 고친 셰이더에 fs_snow가 없으면 눈 깊이 없이 그린다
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
  opaque_pbr_ = opaque_pipeline(device, nullptr);
  vertices_ = device.create_buffer({mesh_.triangles.size() * sizeof(CityVertex), gpu::BufferUsage::Vertex},
                                   gpu::as_bytes(std::span<const CityVertex>(mesh_.triangles)));
  uniforms_ = device.create_buffer({kSlots * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  bounds(mesh_.triangles, mesh_center_, mesh_radius_);
  if (!pipeline_.id || !hdr_classic_.id || !hdr_pbr_.id || !vertices_.id || !uniforms_.id) {
    if (error) *error = device.last_error();
    return false;
  }
  return true;
}

void CityRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, uint32_t width,
                        uint32_t height, const Camera& cam, const CityDrawOptions& options,
                        std::span<const gpu::Draw> extra, std::span<const gpu::Draw> before) {
  const float aspect = float(width) / float(std::max<uint32_t>(height, 1));
  MeshUniforms u{cam.view_proj(aspect), cam.model_relative(kCityBase), options.light.sun_dir, {1, 1, 1, 0.6f},
                 {float(options.mode), 0, 0, 0}};
  u.sun_color = options.light.sun_color;
  // 칸 0은 보통, 1..3은 LOD 보기 색 (빛 없이, 색만)
  std::vector<uint8_t> staging(kSlots * gpu::kUniformAlign, 0);
  std::memcpy(staging.data(), &u, sizeof(u));
  for (uint32_t i = 1; i < kSlots; ++i) {
    MeshUniforms t = u;
    t.tint = i <= 3 ? kLodColors[i - 1] : i == 4 ? kCullFrustumColor : kCullOccludedColor;
    t.params = {1, 1, 0, 0};
    std::memcpy(staging.data() + i * gpu::kUniformAlign, &t, sizeof(t));
  }
  device.write_buffer(uniforms_, 0, std::span<const uint8_t>(staging));
  auto slot = [&](int lod) { return options.lod.colors ? uint32_t(1 + std::clamp(lod, 0, 2)) * gpu::kUniformAlign : 0u; };
  hlod_drawn_ = cells_skipped_ = 0;
  culled_ = {};
  // 컬링: 빼면 -1, 보기면 색 칸, 아니면 그대로
  auto cull = [&](DVec3 center, double radius, uint32_t normal) -> int64_t {
    if (!options.cull.culler) return normal;
    ++culled_.tested;
    const gfx::Culler::Result r = options.cull.culler->test(kCityBase + center, radius);
    if (r == gfx::Culler::Result::Visible) return normal;
    if (r == gfx::Culler::Result::Frustum) ++culled_.frustum;
    else ++culled_.occluded;
    if (!options.cull.show) return -1;
    return int64_t(r == gfx::Culler::Result::Frustum ? 4 : 5) * gpu::kUniformAlign;
  };
  const bool snow = options.target == DrawTarget::HdrPbr && options.light.snow_relief;
  if (snow && !snow_pbr_.id) {
    snow_pbr_ = snow_pipeline(device, nullptr);
    if (!snow_pbr_.id) snow_pbr_ = hdr_pbr_;
  }
  const bool plain = !options.light.rays && !options.light.clip && opaque_pbr_.id;
  const gpu::PipelineHandle pipeline = snow                                       ? snow_pbr_
                                       : options.target == DrawTarget::HdrPbr && plain ? opaque_pbr_
                                       : options.target == DrawTarget::HdrPbr     ? hdr_pbr_
                                       : options.target == DrawTarget::HdrClassic ? hdr_classic_
                                                                                  : pipeline_;
  const bool pbr = options.target == DrawTarget::HdrPbr;
  auto bind = [&](gpu::Draw& d) {
    d.pipeline = pipeline;
    if (pbr) {
      d.texture = options.light.env;
      d.more[0] = options.light.dfg;
      d.more[1] = options.light.shadow;
      d.more[2] = options.light.probes;
      d.more[3] = options.light.prev_scene;
      d.more[4] = options.light.planar;
      d.more[5] = options.light.clouds;
      d.more[6] = options.light.rain;
      d.more[7] = options.light.atlas;
      options.light.bind(d);
    }
  };
  std::vector<gpu::Draw> draws(before.begin(), before.end());
  if (options.city && synced_) {
    for (auto& [key, c] : cells_) {
      if (!c.count) continue;
      const int lod = options.lod.city_cell ? options.lod.city_cell(key) : 0;
      if (lod < 0) {
        ++cells_skipped_;
        continue;
      }
      const int64_t off = cull(c.center, c.radius, slot(lod));
      if (off < 0) continue;
      gpu::Draw d;
      bind(d);
      d.vertices = c.vertices;
      d.count = c.count;
      d.uniforms = uniforms_;
      d.uniform_offset = uint32_t(off);
      d.clip = options.clip;
      d.clip_rect = options.clip_rect;
      draws.push_back(d);
    }
  }
  // 멀리 셀은 합친 메시로 (도시 칸과 그 셀 노드를 대신한다)
  if (options.city && options.lod.hlod) {
    for (auto& [key, h] : hlod_) {
      const int level = options.lod.hlod(key.first, key.second);
      if (level < 1 || level > 2 || !h.count[level - 1]) continue;
      const int64_t off = cull(h.center, h.radius, slot(level));
      if (off < 0) continue;
      gpu::Draw d;
      bind(d);
      d.vertices = h.lod[level - 1];
      d.count = h.count[level - 1];
      d.uniforms = uniforms_;
      d.uniform_offset = uint32_t(off);
      d.clip = options.clip;
      d.clip_rect = options.clip_rect;
      draws.push_back(d);
      ++hlod_drawn_;
    }
  }
  if (options.city && synced_) {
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
  pass.keep_depth = options.keep_depth;
  pass.label = options.label;
  for (int i = 0; i < 3; ++i) pass.clear[i] = kSkyClear[i];
  pass.clear[3] = options.clear_alpha;
  device.render(pass, draws);
}

size_t CityRenderer::sync_hlod(gpu::Device& device, const std::map<std::pair<int64_t, int64_t>, HlodSource>& cells) {
  size_t uploaded = 0;
  auto drop = [&](GpuHlod& g) {
    for (gpu::BufferHandle& b : g.lod)
      if (b.id) device.destroy_buffer(b);
    g = GpuHlod{};
  };
  for (auto it = hlod_.begin(); it != hlod_.end();) {
    if (!cells.count(it->first)) {
      drop(it->second);
      it = hlod_.erase(it);
    } else {
      ++it;
    }
  }
  for (const auto& [key, src] : cells) {
    GpuHlod& g = hlod_[key];
    if (g.serial == src.serial && g.serial) continue;
    drop(g);
    g.serial = src.serial;
    const std::vector<CityVertex>* lists[2] = {src.lod1, src.lod2};
    for (int i = 0; i < 2; ++i) {
      if (!lists[i] || lists[i]->empty()) continue;
      g.lod[i] = device.create_buffer({lists[i]->size() * sizeof(CityVertex), gpu::BufferUsage::Vertex},
                                      gpu::as_bytes(std::span<const CityVertex>(*lists[i])));
      g.count[i] = g.lod[i].id ? uint32_t(lists[i]->size()) : 0;
    }
    if (src.lod1 && !src.lod1->empty()) bounds(std::span<const CityVertex>(*src.lod1), g.center, g.radius);
    else if (src.lod2 && !src.lod2->empty()) bounds(std::span<const CityVertex>(*src.lod2), g.center, g.radius);
    ++uploaded;
  }
  return uploaded;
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

void CityRenderer::rt_instances(const Camera& camera, const std::map<city::CellKey, city::PreviewCell>* cells,
                                std::vector<gfx::RtInstance>& out) {
  const DVec3 o = kCityBase - camera.eye;
  auto add = [&](const std::shared_ptr<const gfx::RtMesh>& m) {
    if (!m) return;
    gfx::RtInstance in;
    in.mesh = m;
    in.m = {1, 0, 0, float(o.x), 0, 1, 0, float(o.y), 0, 0, 1, float(o.z)};
    out.push_back(in);
  };
  if (!synced_) {
    if (!rt_mesh_ && !mesh_.triangles.empty()) rt_mesh_ = city_rt_mesh(std::span<const CityVertex>(mesh_.triangles));
    add(rt_mesh_);
    return;
  }
  for (auto& [key, c] : cells_) {
    if (!c.rt && c.count && cells) {
      const auto it = cells->find(key);
      if (it != cells->end() && it->second.hash == c.hash) c.rt = city_rt_mesh(std::span<const CityVertex>(it->second.triangles));
    }
    add(c.rt);
  }
}

size_t CityRenderer::triangle_count() const {
  if (!synced_) return mesh_.triangles.size() / 3;
  size_t n = 0;
  for (const auto& [k, c] : cells_) n += c.count / 3;
  return n;
}

uint64_t CityRenderer::city_bytes() const {
  uint64_t n = 0;
  if (vertices_.id) n += mesh_.triangles.size();
  for (const auto& [k, c] : cells_)
    if (c.vertices.id) n += c.count;
  return n * sizeof(CityVertex);
}

uint64_t CityRenderer::hlod_bytes() const {
  uint64_t n = 0;
  for (const auto& [k, h] : hlod_) n += uint64_t(h.count[0]) + h.count[1];
  return n * sizeof(CityVertex);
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

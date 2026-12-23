#include "water.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "prism/gfx/culling.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct BodyBlock {
  Mat4 model;
  Vec4 grid, ring, color, look, flow;
};
static_assert(sizeof(BodyBlock) <= gpu::kUniformAlign);

struct WaterFrameBlock {
  Mat4 view_proj;
  Vec4 sun_dir, sun_color, env, screen, eye;
  Vec4 waves[kMaxWaterBodies * gfx::kWaterWaves * 2];
  Vec4 shadow, splits, texel;
  Mat4 cascades[4];
  Vec4 cloud0, cloud1, rain0, rain1;
};
static_assert(sizeof(WaterFrameBlock) <= gpu::kMaxFrameUniform);

constexpr double kFold = 1024.0;
float fold(double v) { return float(v - kFold * std::floor(v / kFold)); }

double len3(const std::array<double, 3>& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

// 곡선 강 정점 (셰이더 StripIn)
struct StripVertex {
  float pos[3];
  float coord[3];
  float back[3];
};
constexpr int kChunkRows = 64;

Vec4 vec4_of(const float (&f)[4]) { return {f[0], f[1], f[2], f[3]}; }

// 바다 고리: 첫 간격 r0, 고리마다 g배. r0·(g^N − 1)/(g − 1) = far가 되는 g를 반 나누기로
double ring_growth(double r0, int rings, double far) {
  double lo = 1.0001, hi = 2.0;
  for (int i = 0; i < 60; ++i) {
    const double g = 0.5 * (lo + hi);
    const double r = r0 * (std::pow(g, rings) - 1) / (g - 1);
    (r > far ? hi : lo) = g;
  }
  return 0.5 * (lo + hi);
}

}  // namespace

bool WaterRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign * kMaxWaterBodies, gpu::BufferUsage::Uniform});
  frame_ = device.create_buffer({sizeof(WaterFrameBlock), gpu::BufferUsage::Uniform});
  if (!uniforms_.id || !frame_.id) {
    if (error) *error = "물 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, shaders::water, error);
}

void WaterRenderer::shutdown(gpu::Device& device) {
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  if (frame_.id) device.destroy_buffer(frame_);
  uniforms_ = frame_ = {};
  for (auto& [id, m] : strips_) {
    device.destroy_buffer(m.vertices);
    device.destroy_buffer(m.indices);
  }
  strips_.clear();
  rt_.clear();
}

bool WaterRenderer::set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.uniform_size = sizeof(BodyBlock);
  pd.textures = 5;
  pd.frame_uniform_size = sizeof(WaterFrameBlock);
  pd.cull = gpu::CullMode::None;
  const gpu::PipelineHandle surface = device.create_pipeline(pd);
  if (!surface.id) {
    if (error) *error = "물 파이프라인: " + device.last_error();
    return false;  // 앞의 것을 그대로 쓴다
  }
  gpu::PipelineDesc sd = pd;
  sd.vertex_entry = "vs_strip";
  sd.vertex.stride = sizeof(StripVertex);
  sd.vertex.attribute_count = 3;
  for (uint32_t i = 0; i < 3; ++i) sd.vertex.attributes[i] = {i, gpu::VertexFormat::Float32x3, i * 12};
  const gpu::PipelineHandle strip = device.create_pipeline(sd);
  if (!strip.id) {
    if (error) *error = "곡선 강 파이프라인: " + device.last_error();
    return false;
  }
  pd.vertex_entry = "vs_full";
  pd.fragment_entry = "fs_under";
  pd.depth_format = gpu::Format::Undefined;
  pd.depth_write = false;
  const gpu::PipelineHandle under = device.create_pipeline(pd);
  if (!under.id) {
    if (error) *error = "물 밑 파이프라인: " + device.last_error();
    return false;
  }
  surface_ = surface;
  strip_ = strip;
  under_ = under;
  return true;
}

bool WaterRenderer::underwater(const WaterFrameInput& in, const Camera& cam) const {
  for (const WaterBodyInput& b : in.bodies) {
    if (b.params.kind != gfx::WaterKind::Ocean) continue;
    const gfx::WaterWaves waves = gfx::water_waves(b.params, in.wind_speed, in.wind_direction, in.seed);
    return cam.eye.y < b.position[1] + gfx::water_height(waves, cam.eye.x, cam.eye.z, in.time);
  }
  return false;
}

WaterRenderer::StripMesh* WaterRenderer::strip_mesh(gpu::Device& device, const WaterBodyInput& b) {
  StripMesh& m = strips_[b.id];
  m.used = true;
  if (m.strip == b.strip && m.vertices.id) return &m;
  const gfx::WaterStrip& s = *b.strip;
  const auto& o = s.rows.front().p;  // 정점은 첫 줄 기준 (먼 곳에서도 float로 떨리지 않게)
  const int rows = int(s.rows.size()), nx = std::clamp(int(std::ceil(s.width / 0.75)), 2, std::max(8, 262144 / rows));
  std::vector<StripVertex> v;
  v.reserve(size_t(rows) * size_t(nx + 1));
  for (const gfx::WaterStripRow& r : s.rows) {
    const double end = s.closed ? 1e6 : std::min(r.along, s.length - r.along);
    for (int i = 0; i <= nx; ++i) {
      const double x = std::clamp((double(i) / nx - 0.5) * s.width, -r.left, r.reach);
      v.push_back({{float(r.p[0] - o[0] + r.right[0] * x), float(r.p[1] - o[1]), float(r.p[2] - o[2] + r.right[1] * x)},
                   {float(x), float(-r.along), float(std::min(end, s.width / 2 - std::abs(x)))},
                   {float(-r.flow[0]), float(-r.flow[1]), float(-r.flow[2])}});
    }
  }
  std::vector<uint32_t> idx;
  idx.reserve(size_t(rows - 1) * size_t(nx) * 8);
  m.chunks.clear();
  for (int r0 = 0; r0 + 1 < rows; r0 += kChunkRows) {
    const int r1 = std::min(r0 + kChunkRows, rows - 1);
    Chunk c;
    for (size_t k = 0; k < 3; ++k) c.center[k] = 0.5 * (s.rows[size_t(r0)].p[k] + s.rows[size_t(r1)].p[k]);
    for (int r = r0; r <= r1; ++r) {
      const auto& p = s.rows[size_t(r)].p;
      c.radius = std::max(c.radius, std::hypot(p[0] - c.center[0], p[1] - c.center[1], p[2] - c.center[2]));
    }
    c.radius += s.width / 2 + 2;  // 폭과 파도
    m.chunks.push_back(c);
  }
  // 같은 LOD의 토막끼리 이어 둔다 (이어진 토막은 한 번에 그린다)
  for (int l = 0; l < kStripLods; ++l)
    for (size_t k = 0; k < m.chunks.size(); ++k) {
      m.chunks[k].first[l] = uint32_t(idx.size());
      m.chunks[k].count[l] =
          uint32_t(gfx::water_strip_indices(int(k) * kChunkRows, std::min(int(k + 1) * kChunkRows, rows - 1), nx, 1 << l, idx));
    }
  if (m.vertices.id) device.destroy_buffer(m.vertices);
  if (m.indices.id) device.destroy_buffer(m.indices);
  m.vertices = device.create_buffer({v.size() * sizeof(StripVertex), gpu::BufferUsage::Vertex},
                                    gpu::as_bytes(std::span<const StripVertex>(v)));
  m.indices = device.create_buffer({idx.size() * sizeof(uint32_t), gpu::BufferUsage::Index},
                                   gpu::as_bytes(std::span<const uint32_t>(idx)));
  m.strip = b.strip;
  m.spacing = std::max(s.width / nx, s.length / (rows - 1));
  return m.vertices.id && m.indices.id ? &m : nullptr;
}

void WaterRenderer::rt_instances(const WaterFrameInput& in, const Camera& cam, std::vector<gfx::RtInstance>& out) {
  for (auto& [id, r] : rt_) r.used = false;
  int count = 0;
  for (const WaterBodyInput& b : in.bodies) {
    if (count++ >= kMaxWaterBodies) break;
    const gfx::WaterParams& p = b.params;
    const bool ocean = p.kind == gfx::WaterKind::Ocean;
    RtBody& r = rt_[b.id];
    r.used = true;
    // 물결 기울기는 16단계로 (바람이 조금 바뀔 때마다 BVH를 다시 짓지 않게)
    const double slope = gfx::water_slope(gfx::water_waves(p, in.wind_speed, in.wind_direction, in.seed));
    const std::array<float, 8> look{float(p.color[0]), float(p.color[1]), float(p.color[2]), float(p.clarity), float(p.roughness),
                                    float(std::min(1.0, std::ceil(slope * 16) / 16)), float(int(p.kind)), 0};
    if (!r.mesh || r.look != look || r.strip != b.strip) {
      gfx::RtTriangle t;
      t.albedo = gfx::rt_pack_color(look[0], look[1], look[2]);
      t.material = gfx::rt_pack_material(look[4], 0) | (uint32_t(std::lround(look[5] * 255)) << 16);
      t.water = look[3];
      std::vector<gfx::RtTriangle> tris;
      auto quad = [&](std::array<float, 3> a, std::array<float, 3> c, std::array<float, 3> d, std::array<float, 3> e) {
        t.v[0] = a, t.v[1] = c, t.v[2] = d;  // 위에서 보아 반시계 (a 왼쪽 뒤, c 왼쪽 앞, d 오른쪽 앞, e 오른쪽 뒤)
        tris.push_back(t);
        t.v[1] = d, t.v[2] = e;
        tris.push_back(t);
      };
      if (ocean) {
        // 카메라 둘레 네모 고리: 가까운 세모는 작게 (큰 세모의 float 오차를 줄인다)
        float inner = 0;
        for (float o : {32.0f, 256.0f, 2048.0f, 20000.0f}) {
          const float q[4] = {-o, -inner, inner, o};
          for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
              if (q[i] == q[i + 1] || q[j] == q[j + 1] || (inner > 0 && i == 1 && j == 1)) continue;
              quad({q[i], 0, q[j]}, {q[i], 0, q[j + 1]}, {q[i + 1], 0, q[j + 1]}, {q[i + 1], 0, q[j]});
            }
          inner = o;
        }
      } else if (b.strip) {
        const gfx::WaterStrip& s = *b.strip;
        const auto& o = s.rows.front().p;
        auto at = [&](size_t i, double side) {
          const gfx::WaterStripRow& w = s.rows[i];
          const double x = side < 0 ? -w.left : w.reach;
          return std::array<float, 3>{float(w.p[0] - o[0] + w.right[0] * x), float(w.p[1] - o[1]), float(w.p[2] - o[2] + w.right[1] * x)};
        };
        for (size_t i = 0; i + 1 < s.rows.size(); ++i) quad(at(i + 1, -1), at(i, -1), at(i, 1), at(i + 1, 1));
      } else {
        quad({-0.5f, 0, -0.5f}, {-0.5f, 0, 0.5f}, {0.5f, 0, 0.5f}, {0.5f, 0, -0.5f});
      }
      r.mesh = gfx::build_rt_mesh(tris);
      r.look = look;
      r.strip = b.strip;
    }
    gfx::RtInstance inst;
    inst.mesh = r.mesh;
    if (ocean) {
      inst.m[7] = float(b.position[1] - cam.eye.y);
    } else if (b.strip) {
      const auto& o = b.strip->rows.front().p;
      inst.m[3] = float(o[0] + b.strip_origin[0] - cam.eye.x);
      inst.m[7] = float(o[1] + b.strip_origin[1] - cam.eye.y);
      inst.m[11] = float(o[2] + b.strip_origin[2] - cam.eye.z);
    } else {
      const double eye[3] = {cam.eye.x, cam.eye.y, cam.eye.z};
      for (size_t k = 0; k < 3; ++k) {
        inst.m[k * 4] = float(b.axis_x[k]);
        inst.m[k * 4 + 1] = float(b.axis_y[k]);
        inst.m[k * 4 + 2] = float(b.axis_z[k]);
        inst.m[k * 4 + 3] = float(b.position[k] - eye[k]);
      }
    }
    out.push_back(std::move(inst));
  }
  std::erase_if(rt_, [](const auto& e) { return !e.second.used; });
}

WaterStats WaterRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth,
                               gpu::TextureHandle scene_copy, gpu::TextureHandle env, uint32_t w, uint32_t h,
                               const Camera& cam, const Mat4& view_proj, const WaterFrameInput& in, const WaterLook& look) {
  WaterStats st;
  for (auto& [id, m] : strips_) m.used = false;
  if (!surface_.id || in.bodies.empty()) return st;
  WaterFrameBlock fb{};
  fb.view_proj = view_proj;
  fb.sun_dir = {look.sun_dir.x, look.sun_dir.y, look.sun_dir.z, float(std::clamp(look.ssr_steps, 0, 48))};
  fb.sun_color = {look.sun_color.x, look.sun_color.y, look.sun_color.z, float(std::fmod(in.time, 3600.0))};
  fb.env = {look.env.x, look.env.y, look.env.z, float(std::clamp(look.rain, 0.0, 1.0))};
  fb.eye = {fold(cam.eye.x), fold(cam.eye.z), float(cam.eye.y), float(in.wind_speed)};
  if (look.light) {
    const FrameLightBlock& l = *look.light;
    fb.shadow = vec4_of(l.info);
    if (l.sky[3] < 0.5f) fb.shadow.y = 0;  // 그림자 단계를 가로등 같은 방향 광원이 쓰고 있다
    fb.splits = vec4_of(l.splits);
    fb.texel = vec4_of(l.texel);
    std::copy(std::begin(l.cascades), std::end(l.cascades), std::begin(fb.cascades));
    fb.cloud0 = vec4_of(l.cloud0);
    fb.cloud1 = vec4_of(l.cloud1);
    fb.rain0 = vec4_of(l.rain0);
    fb.rain1 = vec4_of(l.rain1);
  }
  gfx::Culler culler;
  culler.begin(cam, h ? float(w) / float(h) : 1.0f, false);
  const int rings = std::clamp(look.rings, 16, 512);
  std::vector<gpu::Draw> draws;
  const WaterBodyInput* ocean = nullptr;
  int ocean_slot = -1;
  int slots = 0;
  for (const WaterBodyInput& b : in.bodies) {
    if (slots >= kMaxWaterBodies) break;
    const int slot = slots;
    const gfx::WaterWaves waves = gfx::water_waves(b.params, in.wind_speed, in.wind_direction, in.seed);
    for (int i = 0; i < gfx::kWaterWaves; ++i) {
      const gfx::WaterWave& wv = waves.w[size_t(i)];
      const size_t k = size_t(slot * gfx::kWaterWaves + i) * 2;
      fb.waves[k] = {float(wv.dir_x), float(wv.dir_z), float(wv.k), float(wv.amp)};
      fb.waves[k + 1] = {float(wv.q), float(gfx::water_phase(wv, cam.eye.x, cam.eye.z, in.time)), 0, 0};
    }
    BodyBlock bb{};
    const gfx::WaterParams& p = b.params;
    bb.color = {float(p.color[0]), float(p.color[1]), float(p.color[2]), float(p.clarity)};
    bb.look = {float(p.roughness), float(p.foam), float(p.flow_speed), 2.0f};
    gpu::Draw d;
    d.pipeline = surface_;
    d.uniforms = uniforms_;
    d.uniform_offset = uint32_t(slot) * gpu::kUniformAlign;
    d.texture = scene_copy;
    d.more[0] = env;
    d.more[1] = look.shadow;
    d.more[2] = look.clouds;
    d.more[3] = look.rain_cover;
    d.frame_uniforms = frame_;
    const double wa = in.wind_direction * 3.14159265358979 / 180.0;
    if (p.kind == gfx::WaterKind::Ocean) {
      ocean = &b;
      ocean_slot = int(draws.size());
      const double above = std::max(0.0, std::abs(cam.eye.y - b.position[1]));
      const double r0 = std::max(0.2, above * 0.012);
      const int segs = rings + rings / 2;
      const double far = std::max(20000.0, above * 40.0);
      bb.grid = {0, float(rings), float(segs), float(slot)};
      bb.ring = {float(r0), float(ring_growth(r0, rings, far)), float(far), float(b.position[1] - cam.eye.y)};
      // 잔물결은 바람을 따라 흐른다
      const double drift = 0.2 + 0.05 * in.wind_speed;
      bb.flow = {0, 0, fold(cam.eye.x - std::sin(wa) * drift * in.time), fold(cam.eye.z - std::cos(wa) * drift * in.time)};
      d.count = uint32_t(rings * segs * 6);
    } else if (b.strip) {
      const StripMesh* m = strip_mesh(device, b);
      if (!m) continue;
      const auto& o = b.strip->rows.front().p;
      bb.model = Mat4::identity();
      bb.model.m[12] = float(o[0] + b.strip_origin[0] - cam.eye.x);
      bb.model.m[13] = float(o[1] + b.strip_origin[1] - cam.eye.y);
      bb.model.m[14] = float(o[2] + b.strip_origin[2] - cam.eye.z);
      bb.grid = {float(int(p.kind)), 0, 0, float(slot)};
      bb.ring = {float(m->spacing), 0, 0, 0};
      bb.look.w = float(std::min(2.0, b.strip->width * 0.2));
      bb.flow = {float(b.strip->width), float(b.strip->length), 0, fold(p.flow_speed * in.time)};
      device.write_buffer(uniforms_, uint64_t(slot) * gpu::kUniformAlign, gpu::as_bytes(bb));
      ++slots;
      ++st.bodies;
      d.pipeline = strip_;
      d.vertices = m->vertices;
      d.indices = m->indices;
      for (const Chunk& c : m->chunks) {
        const std::array<double, 3> at{c.center[0] + b.strip_origin[0], c.center[1] + b.strip_origin[1], c.center[2] + b.strip_origin[2]};
        if (!culler.frustum_visible({at[0], at[1], at[2]}, c.radius)) continue;
        // LOD: 격자 간격이 거리의 1.2%를 넘지 않는 데까지 성기게
        const double near = std::hypot(at[0] - cam.eye.x, at[1] - cam.eye.y, at[2] - cam.eye.z) - c.radius;
        const int lod = near > 0 ? std::clamp(int(std::floor(std::log2(std::max(1.0, near * 0.012 / m->spacing)))), 0, kStripLods - 1) : 0;
        ++st.strip_lods[size_t(lod)];
        st.vertices += c.count[lod];
        // 이어진 토막은 한 번에 그린다
        if (!draws.empty() && draws.back().indices.id == d.indices.id && draws.back().first_index + draws.back().count == c.first[lod]) {
          draws.back().count += c.count[lod];
        } else {
          d.first_index = c.first[lod];
          d.count = c.count[lod];
          draws.push_back(d);
        }
      }
      continue;
    } else {
      const double sx = len3(b.axis_x), sz = len3(b.axis_z);
      if (sx < 1e-3 || sz < 1e-3) continue;
      const int nx = std::clamp(int(std::ceil(sx / 0.75)), 2, rings), nz = std::clamp(int(std::ceil(sz / 0.75)), 2, rings);
      const Vec3 o{float(b.position[0] - cam.eye.x), float(b.position[1] - cam.eye.y), float(b.position[2] - cam.eye.z)};
      Mat4 m = Mat4::identity();
      for (int r = 0; r < 3; ++r) {
        m.m[size_t(0 * 4 + r)] = float(b.axis_x[size_t(r)]);
        m.m[size_t(1 * 4 + r)] = float(b.axis_y[size_t(r)]);
        m.m[size_t(2 * 4 + r)] = float(b.axis_z[size_t(r)]);
      }
      m.m[12] = o.x;
      m.m[13] = o.y;
      m.m[14] = o.z;
      bb.model = m;
      bb.grid = {float(int(p.kind)), float(nx), float(nz), float(slot)};
      // 판 무늬 좌표: 로컬 m. 흐름은 로컬 -Z 쪽이라 무늬가 −Z로 흐르게 +Z로 민다. 고인 물은 바람 쪽으로 천천히
      const double drift = p.flow_speed > 0 ? p.flow_speed : 0.15 + 0.03 * in.wind_speed;
      bb.flow = {float(sx), float(sz), p.flow_speed > 0 ? 0.0f : fold(-std::sin(wa) * drift * in.time),
                 fold(p.flow_speed > 0 ? drift * in.time : -std::cos(wa) * drift * in.time)};
      d.count = uint32_t(nx * nz * 6);
    }
    device.write_buffer(uniforms_, uint64_t(slot) * gpu::kUniformAlign, gpu::as_bytes(bb));
    draws.push_back(d);
    st.vertices += d.count;
    ++slots;
    ++st.bodies;
  }
  std::erase_if(strips_, [&](auto& e) {
    if (e.second.used) return false;
    if (e.second.vertices.id) device.destroy_buffer(e.second.vertices);
    if (e.second.indices.id) device.destroy_buffer(e.second.indices);
    return true;
  });
  if (draws.empty()) return st;
  // 카메라가 바다 밑인지 (파도 포함)
  double cam_depth = 0;
  if (ocean) {
    const gfx::WaterWaves waves = gfx::water_waves(ocean->params, in.wind_speed, in.wind_direction, in.seed);
    cam_depth = ocean->position[1] + gfx::water_height(waves, cam.eye.x, cam.eye.z, in.time) - cam.eye.y;
    st.underwater = cam_depth > 0;
  }
  fb.screen = {float(w), float(h), st.underwater ? 1.0f : 0.0f, float(std::max(0.0, cam_depth))};
  device.write_buffer(frame_, 0, gpu::as_bytes(fb));
  if (st.underwater && look.underwater && under_.id) {
    gpu::Draw d = draws[size_t(ocean_slot)];
    d.pipeline = under_;
    d.count = 3;
    gpu::PassDesc pass;
    pass.color = color;
    pass.load = true;
    pass.label = "prism.render/underwater";
    device.render(pass, std::span<const gpu::Draw>(&d, 1));
  }
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.render/water";
  device.render(pass, draws);
  return st;
}

}  // namespace prism::scene

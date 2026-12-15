#include "scene.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "city_view.hpp"
#include "image.hpp"
#include "prism/kit/samples.hpp"
#include "prism/math.hpp"
#include "prism/shaders/prism_shaders.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {
namespace {

struct Vertex {
  Vec3 position, normal, color;
};
static_assert(sizeof(Vertex) == 36);

// shaders/mesh.wgsl의 Uniforms와 같은 배치(160바이트)
struct Uniforms {
  Mat4 view_proj;
  Mat4 model;
  Vec4 sun_dir;
  Vec4 tint;
};
static_assert(sizeof(Uniforms) == 160 && sizeof(Uniforms) <= gpu::kUniformAlign);

struct Mesh {
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
};

// 면 하나(사각형). a→b→c→d가 바깥(normal 쪽)에서 볼 때 반시계가 되게 준다.
void quad(Mesh& m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 normal, Vec3 color) {
  auto base = uint32_t(m.vertices.size());
  for (Vec3 p : {a, b, c, d}) m.vertices.push_back({p, normal, color});
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(base + i);
}

// 가운데가 원점인 상자. 면은 바깥에서 볼 때 반시계(뒷면 컬링으로 안쪽 면이 빠진다).
Mesh make_box(Vec3 h, Vec3 color) {
  Mesh m;
  quad(m, {-h.x, -h.y, h.z}, {h.x, -h.y, h.z}, {h.x, h.y, h.z}, {-h.x, h.y, h.z}, {0, 0, 1}, color);       // +z
  quad(m, {h.x, -h.y, -h.z}, {-h.x, -h.y, -h.z}, {-h.x, h.y, -h.z}, {h.x, h.y, -h.z}, {0, 0, -1}, color);  // -z
  quad(m, {h.x, -h.y, h.z}, {h.x, -h.y, -h.z}, {h.x, h.y, -h.z}, {h.x, h.y, h.z}, {1, 0, 0}, color);       // +x
  quad(m, {-h.x, -h.y, -h.z}, {-h.x, -h.y, h.z}, {-h.x, h.y, h.z}, {-h.x, h.y, -h.z}, {-1, 0, 0}, color);  // -x
  quad(m, {-h.x, h.y, h.z}, {h.x, h.y, h.z}, {h.x, h.y, -h.z}, {-h.x, h.y, -h.z}, {0, 1, 0}, color);       // +y
  quad(m, {-h.x, -h.y, -h.z}, {h.x, -h.y, -h.z}, {h.x, -h.y, h.z}, {-h.x, -h.y, h.z}, {0, -1, 0}, color);  // -y
  return m;
}

// 위를 보는 땅 사각형(y = 0)
Mesh make_ground(float half, Vec3 color) {
  Mesh m;
  quad(m, {-half, 0, half}, {half, 0, half}, {half, 0, -half}, {-half, 0, -half}, {0, 1, 0}, color);
  return m;
}

// 장면 배치. 위치는 base에서 잰 미터.
const DVec3 kBase{4'000'000.0, 0.0, -4'000'000.0};
constexpr float kSkyClear[4] = {0.45f, 0.60f, 0.85f, 1.0f};

struct Object {
  Mesh mesh;
  DVec3 offset;
  float yaw = 0;
};

Camera make_camera() {
  Camera cam;
  cam.eye = kBase + DVec3{0, 1.5, 10};
  cam.target = kBase + DVec3{0, 1.5, 0};
  cam.fov_y = 60.0f * kPi / 180.0f;
  cam.near_plane = 0.1f;
  return cam;
}

// 그리는 순서가 곧 깊이 검사다: 가까운 빨간 상자를 먼저, 그 뒤를 가리는 파란 벽을 나중에 그린다.
// 깊이가 안 되면 파란 벽이 빨간 상자를 덮는다.
std::vector<Object> make_objects() {
  std::vector<Object> objects;
  objects.push_back({make_box({1, 1, 1}, {0.9f, 0.12f, 0.10f}), {-0.5, 1, 3}, 0});           // 빨강, 가까움
  objects.push_back({make_box({3, 2, 0.5f}, {0.10f, 0.20f, 0.95f}), {0, 2, -4}, 0});         // 파랑, 먼 벽
  objects.push_back({make_box({0.75f, 0.75f, 0.75f}, {0.9f, 0.8f, 0.1f}), {-4.5, 0.75, 1}, 0.5f});  // 노랑, 돌림
  objects.push_back({make_ground(50, {0.30f, 0.55f, 0.25f}), {0, 0, 0}, 0});                 // 땅
  return objects;
}

gpu::PipelineDesc mesh_pipeline() {
  gpu::PipelineDesc pd;
  pd.shader = &shaders::mesh;
  pd.vertex.stride = sizeof(Vertex);
  pd.vertex.attribute_count = 3;
  pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x3, offsetof(Vertex, position)};
  pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x3, offsetof(Vertex, normal)};
  pd.vertex.attributes[2] = {2, gpu::VertexFormat::Float32x3, offsetof(Vertex, color)};
  pd.cull = gpu::CullMode::Back;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.uniform_size = sizeof(Uniforms);
  return pd;
}

// 바이트로 본 Uniforms 블록 여러 개(256바이트 간격)
struct UniformBlocks {
  std::vector<uint8_t> bytes;
  uint32_t add(const Uniforms& u) {
    auto offset = uint32_t(bytes.size());
    bytes.resize(bytes.size() + gpu::kUniformAlign, 0);
    std::memcpy(bytes.data() + offset, &u, sizeof u);
    return offset;
  }
};

const Vec4 kSun{0.4082f, 0.8165f, 0.4082f, 0.9f};  // 오른쪽 위 앞에서 오는 해, 세기 0.9

Mat4 model_of(const Camera& cam, const Object& o) {
  return cam.model_relative(kBase + o.offset, Mat4::rotation_y(o.yaw));
}

// 감김 검사용 두 삼각형(NDC, 행렬 없이). 왼쪽은 반시계(앞면), 오른쪽은 시계(뒷면).
Mesh make_probe() {
  Mesh m;
  Vec3 n{0, 0, 1}, white{1, 1, 1};
  for (Vec3 p : {Vec3{-0.9f, -0.5f, 0.5f}, Vec3{-0.1f, -0.5f, 0.5f}, Vec3{-0.5f, 0.5f, 0.5f}}) m.vertices.push_back({p, n, white});
  for (Vec3 p : {Vec3{0.1f, -0.5f, 0.5f}, Vec3{0.5f, 0.5f, 0.5f}, Vec3{0.9f, -0.5f, 0.5f}}) m.vertices.push_back({p, n, white});
  m.indices = {0, 1, 2, 3, 4, 5};
  return m;
}

gpu::BufferHandle upload(gpu::Device& device, uint32_t usage, std::span<const uint8_t> bytes) {
  return device.create_buffer({bytes.size(), usage}, bytes);
}

// 키트 Geo(위치·법선·색이 따로 든 비인덱스 삼각형)를 이 셰이더의 정점 배치로 묶는다.
std::vector<Vertex> interleave(const kit::Geo& g) {
  std::vector<Vertex> out(g.count());
  for (size_t i = 0; i < out.size(); ++i) {
    out[i].position = {g.position[i * 3], g.position[i * 3 + 1], g.position[i * 3 + 2]};
    out[i].normal = {g.normal[i * 3], g.normal[i * 3 + 1], g.normal[i * 3 + 2]};
    out[i].color = {g.color[i * 3], g.color[i * 3 + 1], g.color[i * 3 + 2]};
  }
  return out;
}

// 시험장도 원점에서 멀리(kBase) 둔다. 카메라는 kit::kShots의 "비스듬한 위".
const kit::Shot& ground_shot() { return kit::kShots[5]; }

Camera ground_camera() {
  const kit::Shot& s = ground_shot();
  Camera cam;
  cam.eye = kBase + DVec3{s.position[0], s.position[1], s.position[2]};
  cam.target = kBase + DVec3{s.target[0], s.target[1], s.target[2]};
  cam.fov_y = 55.0f * kPi / 180.0f;
  cam.near_plane = 0.5f;
  return cam;
}

Vec4 ground_sun() {
  auto d = kit::proving_ground_sun(kit::TimeOfDay::Day);
  double len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  return {float(d[0] / len), float(d[1] / len), float(d[2] / len), 0.9f};
}

// 도시: 남동쪽 높은 곳에서 표본 도시(400 m 네모) 전체를 내려다본다.
Camera city_camera() {
  Camera cam;
  cam.eye = kBase + DVec3{175, 165, 215};
  cam.target = kBase + DVec3{-15, 0, -10};
  cam.fov_y = 55.0f * kPi / 180.0f;
  cam.near_plane = 1.0f;
  return cam;
}

const Vec4 kCitySun{0.45f, 0.80f, 0.40f, 0.9f};

}  // namespace

Targets draw(gpu::Device& device) {
  Targets out;
  gpu::TextureHandle color = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  gpu::TextureHandle probe = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  gpu::TextureHandle depth = device.create_texture({kWidth, kHeight, gpu::Format::Depth32Float});
  gpu::PipelineHandle pipeline = device.create_pipeline(mesh_pipeline());
  if (!color.id || !probe.id || !depth.id || !pipeline.id) return out;

  const Camera cam = make_camera();
  const Mat4 view_proj = cam.view_proj(float(kWidth) / float(kHeight));
  std::vector<Object> objects = make_objects();
  UniformBlocks blocks;
  std::vector<gpu::Draw> draws;
  for (const Object& o : objects) {
    gpu::Draw d;
    d.pipeline = pipeline;
    d.vertices = upload(device, gpu::BufferUsage::Vertex, gpu::as_bytes(std::span<const Vertex>(o.mesh.vertices)));
    d.indices = upload(device, gpu::BufferUsage::Index, gpu::as_bytes(std::span<const uint32_t>(o.mesh.indices)));
    d.count = uint32_t(o.mesh.indices.size());
    d.uniform_offset = blocks.add({view_proj, model_of(cam, o), kSun, {1, 1, 1, 0.6f}});
    if (!d.vertices.id || !d.indices.id) return out;
    draws.push_back(d);
  }
  Mesh probe_mesh = make_probe();
  gpu::Draw probe_draw;
  probe_draw.pipeline = pipeline;
  probe_draw.vertices = upload(device, gpu::BufferUsage::Vertex, gpu::as_bytes(std::span<const Vertex>(probe_mesh.vertices)));
  probe_draw.indices = upload(device, gpu::BufferUsage::Index, gpu::as_bytes(std::span<const uint32_t>(probe_mesh.indices)));
  probe_draw.count = uint32_t(probe_mesh.indices.size());
  probe_draw.uniform_offset = blocks.add({Mat4::identity(), Mat4::identity(), {0, 0, 1, 1}, {1, 1, 1, 0}});

  gpu::BufferHandle uniforms = upload(device, gpu::BufferUsage::Uniform, blocks.bytes);
  if (!uniforms.id || !probe_draw.vertices.id || !probe_draw.indices.id) return out;
  for (gpu::Draw& d : draws) d.uniforms = uniforms;
  probe_draw.uniforms = uniforms;

  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  for (int i = 0; i < 4; ++i) pass.clear[i] = kSkyClear[i];
  device.render(pass, draws);

  gpu::PassDesc probe_pass;
  probe_pass.color = probe;
  probe_pass.depth = depth;
  device.render(probe_pass, std::span(&probe_draw, 1));

  // 시험장: 조명 받는 면(solid, props)과 조명 없이 밝게 보일 면(glow: 해 0, 하늘빛 크게)
  gpu::TextureHandle ground = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  if (!ground.id) return out;
  const kit::ProvingGround pg = kit::build_proving_ground(1);
  const Camera gcam = ground_camera();
  const Mat4 gvp = gcam.view_proj(float(kWidth) / float(kHeight));
  const Mat4 gmodel = gcam.model_relative(kBase);
  UniformBlocks gblocks;
  const uint32_t lit = gblocks.add({gvp, gmodel, ground_sun(), {1, 1, 1, 0.6f}});
  const uint32_t glow = gblocks.add({gvp, gmodel, {0, 1, 0, 0}, {1, 1, 1, 1.5f}});
  gpu::BufferHandle guniforms = upload(device, gpu::BufferUsage::Uniform, gblocks.bytes);
  if (!guniforms.id) return out;
  std::vector<gpu::Draw> gdraws;
  for (auto [geo, offset] : {std::pair{&pg.solid, lit}, std::pair{&pg.props, lit}, std::pair{&pg.glow, glow}}) {
    if (geo->count() == 0) continue;
    std::vector<Vertex> verts = interleave(*geo);
    gpu::Draw d;
    d.pipeline = pipeline;
    d.vertices = upload(device, gpu::BufferUsage::Vertex, gpu::as_bytes(std::span<const Vertex>(verts)));
    d.count = uint32_t(verts.size());
    d.uniforms = guniforms;
    d.uniform_offset = offset;
    if (!d.vertices.id) return out;
    gdraws.push_back(d);
  }
  gpu::PassDesc gpass;
  gpass.color = ground;
  gpass.depth = depth;
  for (int i = 0; i < 4; ++i) gpass.clear[i] = kSkyClear[i];
  device.render(gpass, gdraws);

  // 도시: C++ citygen 결과를 그대로 올린다
  gpu::TextureHandle city = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  if (!city.id) return out;
  std::string city_error;
  const CityMesh cm = build_city_mesh(&city_error);
  if (cm.triangles.empty()) {
    std::fprintf(stderr, "도시 짓기 실패: %s\n", city_error.c_str());
    return out;
  }
  const Camera ccam = city_camera();
  UniformBlocks cblocks;
  const uint32_t clit = cblocks.add({ccam.view_proj(float(kWidth) / float(kHeight)), ccam.model_relative(kBase), kCitySun, {1, 1, 1, 0.6f}});
  gpu::BufferHandle cuniforms = upload(device, gpu::BufferUsage::Uniform, cblocks.bytes);
  static_assert(sizeof(CityVertex) == sizeof(Vertex));
  gpu::Draw cdraw;
  cdraw.pipeline = pipeline;
  cdraw.vertices = upload(device, gpu::BufferUsage::Vertex, gpu::as_bytes(std::span<const CityVertex>(cm.triangles)));
  cdraw.count = uint32_t(cm.triangles.size());
  cdraw.uniforms = cuniforms;
  cdraw.uniform_offset = clit;
  if (!cuniforms.id || !cdraw.vertices.id) return out;
  gpu::PassDesc cpass;
  cpass.color = city;
  cpass.depth = depth;
  for (int i = 0; i < 4; ++i) cpass.clear[i] = kSkyClear[i];
  device.render(cpass, std::span(&cdraw, 1));

  out.main = color;
  out.probe = probe;
  out.ground = ground;
  out.city = city;
  return out;
}

namespace {

// 장면의 월드 점(base 기준 오프셋)이 그림의 어느 픽셀에 오는지 CPU에서 같은 행렬로 계산한다.
std::array<uint32_t, 2> project(DVec3 offset) {
  const Camera cam = make_camera();
  Mat4 vp = cam.view_proj(float(kWidth) / float(kHeight));
  Vec3 rel = to_float(kBase + offset - cam.eye);
  Vec4 clip = vp * Vec4{rel.x, rel.y, rel.z, 1};
  return image::to_pixel(clip.x / clip.w, clip.y / clip.w, kWidth, kHeight);
}

}  // namespace

std::string check_main(std::span<const uint8_t> rgba) {
  if (rgba.size() != size_t(kWidth) * kHeight * 4) return "픽셀 수가 맞지 않음";
  // 하늘(지운 색)
  auto sky = image::at(rgba, kWidth, kWidth / 2, 2);
  auto expect = [](float v) { return int(v * 255.0f + 0.5f); };
  for (int c = 0; c < 3; ++c)
    if (std::abs(int(sky[size_t(c)]) - expect(kSkyClear[c])) > 2) return image::describe("위쪽이 하늘색이 아님", sky);
  struct Probe { DVec3 at; int channel; const char* what; };
  for (Probe p : {Probe{{-0.5, 1, 4}, 0, "빨간 상자 앞면이 빨강이 아님(깊이 검사 실패일 수 있음)"},
                  Probe{{2.2, 3, -3.5}, 2, "파란 벽이 파랑이 아님"},
                  Probe{{3, 0, 6}, 1, "땅이 초록이 아님"}}) {
    auto [x, y] = project(p.at);
    auto c = image::at(rgba, kWidth, x, y);
    if (!image::dominant(c, p.channel)) return image::describe(p.what, c);
  }
  // 노란 상자: 빨강과 초록이 둘 다 세고 파랑은 약하다.
  {
    auto [x, y] = project({-4.5, 0.75, 1});
    auto c = image::at(rgba, kWidth, x, y);
    if (c[0] < 64 || c[1] < 64 || c[2] * 2 > c[1]) return image::describe("돌린 노란 상자가 노랑이 아님", c);
  }
  return {};
}

std::string check_probe(std::span<const uint8_t> rgba) {
  if (rgba.size() != size_t(kWidth) * kHeight * 4) return "픽셀 수가 맞지 않음";
  auto [lx, ly] = image::to_pixel(-0.5f, -0.2f, kWidth, kHeight);
  auto [rx, ry] = image::to_pixel(0.5f, -0.2f, kWidth, kHeight);
  auto front = image::at(rgba, kWidth, lx, ly);
  auto back = image::at(rgba, kWidth, rx, ry);
  if (front[0] < 128 || front[1] < 128 || front[2] < 128)
    return image::describe("앞면(반시계) 삼각형이 컬링됨: 감김 방향이 백엔드와 안 맞음", front);
  if (back[0] > 8 || back[1] > 8 || back[2] > 8)
    return image::describe("뒷면(시계) 삼각형이 그려짐: 컬링이 안 됨", back);
  return {};
}

std::string check_ground(std::span<const uint8_t> rgba) {
  if (rgba.size() != size_t(kWidth) * kHeight * 4) return "픽셀 수가 맞지 않음";
  // 하늘이 아닌 픽셀 비율과 색 가짓수(채널마다 32단계로 묶어 센다). 빈 그림이나 한 색 덩어리를 잡는다.
  auto expect = [](float v) { return int(v * 255.0f + 0.5f); };
  size_t covered = 0;
  std::vector<bool> seen(32 * 32 * 32, false);
  size_t kinds = 0;
  for (size_t i = 0; i < rgba.size(); i += 4) {
    bool sky = true;
    for (int c = 0; c < 3; ++c)
      if (std::abs(int(rgba[i + size_t(c)]) - expect(kSkyClear[c])) > 2) sky = false;
    if (sky) continue;
    ++covered;
    size_t key = size_t(rgba[i] >> 3) * 1024 + size_t(rgba[i + 1] >> 3) * 32 + size_t(rgba[i + 2] >> 3);
    if (!seen[key]) {
      seen[key] = true;
      ++kinds;
    }
  }
  const size_t total = size_t(kWidth) * kHeight;
  if (covered * 10 < total * 5)
    return "시험장이 그림의 절반도 덮지 않음(" + std::to_string(covered * 100 / total) + "%)";
  if (kinds < 40) return "시험장 색이 너무 단조로움(" + std::to_string(kinds) + "가지)";
  return {};
}

std::string check_city(std::span<const uint8_t> rgba) {
  if (rgba.size() != size_t(kWidth) * kHeight * 4) return "픽셀 수가 맞지 않음";
  // 땅(초록이 센 픽셀), 도로(어둡고 잿빛), 건물·보도(밝고 채도 낮은 픽셀)가 모두 넉넉히 있어야 한다.
  auto expect = [](float v) { return int(v * 255.0f + 0.5f); };
  size_t covered = 0, green = 0, dark = 0, light = 0;
  for (size_t i = 0; i < rgba.size(); i += 4) {
    const int r = rgba[i], g = rgba[i + 1], b = rgba[i + 2];
    if (std::abs(r - expect(kSkyClear[0])) <= 2 && std::abs(g - expect(kSkyClear[1])) <= 2 && std::abs(b - expect(kSkyClear[2])) <= 2) continue;
    ++covered;
    const int hi = std::max({r, g, b}), lo = std::min({r, g, b});
    if (g > r + 12 && g > b + 12) ++green;
    else if (hi < 90 && hi - lo < 24) ++dark;
    else if (lo > 95 && hi - lo < 60) ++light;
  }
  const size_t total = size_t(kWidth) * kHeight;
  auto pct = [&](size_t n) { return std::to_string(n * 100 / total) + "%"; };
  if (covered * 10 < total * 6) return "도시가 그림의 60%도 덮지 않음(" + pct(covered) + ")";
  if (green * 100 < total * 15) return "땅(초록)이 너무 적음(" + pct(green) + ")";
  if (dark * 100 < total * 4) return "도로(어두운 회색)가 너무 적음(" + pct(dark) + ")";
  if (light * 100 < total * 4) return "건물·보도(밝은 색)가 너무 적음(" + pct(light) + ")";
  return {};
}

}  // namespace prism::scene

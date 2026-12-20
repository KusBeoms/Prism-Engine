// GPU 입자의 CPU 쪽 (자연현상 2단계): 미리 설정, 시뮬레이션 블록, 셰이더와 같은 식의 한 걸음.
#include "prism/gfx/particles.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace prism::gfx {
namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr float kTau = 6.28318530718f;

struct Preset {
  std::string_view name;
  void (*fill)(ParticleParams&);
};

// 미리 설정: 값은 기본값에서 바꾼 것만
const Preset kPresets[] = {
    {"smoke",
     [](ParticleParams& p) {
       p.rate = 12, p.lifetime = 6, p.speed = 1.2, p.spread = 15, p.size_start = 0.4, p.size_end = 3.0;
       p.color_start = {0.55, 0.55, 0.55, 0.55}, p.color_end = {0.45, 0.45, 0.45, 0};
       p.gravity = -0.03, p.drag = 0.4, p.wind = 0.8, p.spin = 20;
     }},
    {"fire",
     [](ParticleParams& p) {
       p.rate = 60, p.lifetime = 0.9, p.lifetime_jitter = 0.4, p.speed = 1.6, p.spread = 12;
       p.shape = EmitShape::Disc, p.shape_size = {0.5, 0.1, 0.5};
       p.size_start = 0.45, p.size_end = 0.1, p.color_start = {1.0, 0.45, 0.1, 0.9}, p.color_end = {0.9, 0.15, 0.02, 0};
       p.emissive = 6, p.gravity = -0.25, p.drag = 1.2, p.wind = 0.4, p.spin = 60, p.blend = ParticleBlend::Add;
       p.lit = false, p.max_particles = 1000;
     }},
    {"sparks",
     [](ParticleParams& p) {
       p.rate = 40, p.lifetime = 1.4, p.speed = 6, p.speed_jitter = 0.5, p.spread = 35;
       p.size_start = 0.05, p.size_end = 0.02, p.size_jitter = 0.3;
       p.color_start = {1.0, 0.7, 0.3, 1}, p.color_end = {1.0, 0.25, 0.05, 0};
       p.emissive = 12, p.gravity = 1, p.drag = 0.15, p.wind = 0.1, p.collide = true, p.bounce = 0.35;
       p.blend = ParticleBlend::Add, p.lit = false;
     }},
    {"dust",
     [](ParticleParams& p) {
       p.rate = 25, p.lifetime = 8, p.speed = 0.3, p.spread = 180, p.shape = EmitShape::Box, p.shape_size = {6, 1.5, 6};
       p.size_start = 0.15, p.size_end = 0.35, p.color_start = {0.75, 0.65, 0.5, 0.25}, p.color_end = {0.75, 0.65, 0.5, 0};
       p.gravity = 0.01, p.drag = 1.5, p.wind = 1, p.spin = 15;
     }},
    {"steam",
     [](ParticleParams& p) {
       p.rate = 20, p.lifetime = 2.5, p.speed = 1.8, p.spread = 10, p.size_start = 0.2, p.size_end = 1.4;
       p.color_start = {0.95, 0.95, 0.95, 0.45}, p.color_end = {1, 1, 1, 0};
       p.gravity = -0.1, p.drag = 0.8, p.wind = 0.7, p.spin = 30;
     }},
    {"fountain",
     [](ParticleParams& p) {
       p.rate = 300, p.lifetime = 2.2, p.speed = 7, p.speed_jitter = 0.1, p.spread = 6, p.size_start = 0.06;
       p.size_end = 0.12, p.color_start = {0.7, 0.85, 1.0, 0.6}, p.color_end = {0.7, 0.85, 1.0, 0.1};
       p.gravity = 1, p.drag = 0.05, p.wind = 0.15, p.collide = true, p.bounce = 0.1, p.max_particles = 1000;
     }},
    {"leaves",
     [](ParticleParams& p) {
       p.rate = 4, p.lifetime = 12, p.speed = 0.5, p.spread = 180, p.shape = EmitShape::Box, p.shape_size = {8, 0.5, 8};
       p.size_start = p.size_end = 0.12, p.color_start = {0.45, 0.35, 0.1, 1}, p.color_end = {0.35, 0.25, 0.08, 1};
       p.gravity = 0.08, p.drag = 1.2, p.wind = 1, p.spin = 120, p.collide = true, p.bounce = 0, p.max_particles = 200;
     }},
    {"embers",
     [](ParticleParams& p) {
       p.rate = 8, p.lifetime = 4, p.speed = 1.2, p.spread = 25, p.shape = EmitShape::Disc, p.shape_size = {0.6, 0.1, 0.6};
       p.size_start = 0.04, p.size_end = 0.02, p.color_start = {1, 0.5, 0.1, 1}, p.color_end = {1, 0.2, 0.05, 0};
       p.emissive = 15, p.gravity = -0.05, p.drag = 0.6, p.wind = 0.9, p.blend = ParticleBlend::Add, p.lit = false;
       p.max_particles = 200;
     }},
};

// ---- 셰이더와 같은 식 (float) ----

float rnd(uint32_t i, uint32_t k, uint32_t seed) {
  const float x = float(particle_hash(i ^ particle_hash(k ^ particle_hash(seed)))) * (1.0f / 4294967296.0f);
  return std::min(x, 0.99999994f);
}

float hash01(int32_t x, int32_t y, int32_t z, uint32_t seed) {
  const uint32_t h = particle_hash(uint32_t(x) ^ particle_hash(uint32_t(y) ^ particle_hash(uint32_t(z) ^ particle_hash(seed))));
  return float(h) * (1.0f / 4294967296.0f);
}

float mixf(float a, float b, float t) { return a * (1 - t) + b * t; }

float vnoise(float x, float y, float z, uint32_t seed) {
  const float fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
  const int32_t ix = int32_t(fx), iy = int32_t(fy), iz = int32_t(fz);
  float tx = x - fx, ty = y - fy, tz = z - fz;
  tx = tx * tx * (3 - 2 * tx);
  ty = ty * ty * (3 - 2 * ty);
  tz = tz * tz * (3 - 2 * tz);
  auto c = [&](int i, int j, int k) { return hash01(ix + i, iy + j, iz + k, seed); };
  const float a = mixf(mixf(c(0, 0, 0), c(1, 0, 0), tx), mixf(c(0, 1, 0), c(1, 1, 0), tx), ty);
  const float b = mixf(mixf(c(0, 0, 1), c(1, 0, 1), tx), mixf(c(0, 1, 1), c(1, 1, 1), tx), ty);
  return mixf(a, b, tz) * 2 - 1;
}

struct F3 {
  float x, y, z;
};
F3 operator+(F3 a, F3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
F3 operator-(F3 a, F3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
F3 operator*(F3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
F3 cross(F3 a, F3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
F3 normalize(F3 a) {
  const float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
  return l > 0 ? a * (1 / l) : a;
}
F3 xyz(const float* v) { return {v[0], v[1], v[2]}; }

uint32_t wind_seed(const ParticleSimBlock& b) {
  uint32_t s;
  std::memcpy(&s, &b.wind2[3], 4);
  return s;
}

F3 wind_at(const ParticleSimBlock& b, F3 pw) {
  const float dx = b.wind[0], dz = b.wind[2], speed = b.wind[1], g = b.wind[3], t = b.wind2[0];
  const uint32_t seed = wind_seed(b);
  const float along = pw.x * dx + pw.z * dz - speed * t;
  const float across = -pw.x * dz + pw.z * dx;
  const float k = 1.0f / 30.0f;
  const float n1 = vnoise(along * k, across * k, pw.y * k, seed) * 0.65f +
                   vnoise(along * k * 2.3f, across * k * 2.3f, pw.y * k * 2.3f, seed + 1) * 0.35f;
  const float n2 = vnoise(along * k * 0.7f + 17.3f, across * k * 0.7f, t * 0.05f, seed + 2);
  const float s = speed * std::max(0.0f, 1 + g * n1);
  const float turn = g * 0.35f * n2;
  const float c = std::cos(turn), sn = std::sin(turn);
  return {(dx * c + dz * sn) * s, g * speed * 0.08f * n2, (-dx * sn + dz * c) * s};
}

void integrate(const ParticleSimBlock& b, GpuParticle& q, float h) {
  const F3 pw = xyz(b.anchor) + xyz(q.p);
  const F3 air = wind_at(b, pw) * b.force[2];
  F3 v = xyz(q.v) + F3{0, -b.force[0], 0} * h;
  const float k = 1 - std::exp(-b.force[1] * h);
  v = v + (air - v) * k;
  F3 p = xyz(q.p) + v * h;
  if (b.wind2[2] > 0.5f && p.y < b.wind2[1]) {
    p.y = b.wind2[1];
    v.y = std::fabs(v.y) * b.force[3];
    v.x *= 0.8f;
    v.z *= 0.8f;
  }
  q.p[0] = p.x, q.p[1] = p.y, q.p[2] = p.z;
  q.v[0] = v.x, q.v[1] = v.y, q.v[2] = v.z;
}

void spawn(const ParticleSimBlock& b, uint32_t i, uint32_t rel, GpuParticle& q) {
  const uint32_t seed = b.spawn[3];
  float r[8];
  for (uint32_t k = 0; k < 8; ++k) r[k] = rnd(i, k, seed);
  const F3 half = {b.shape[1], b.shape[2], b.shape[3]};
  F3 local{0, 0, 0};
  const int shape = int(b.shape[0] + 0.5f);
  if (shape == 1) {
    const float z = r[0] * 2 - 1, a = r[1] * kTau, rr = std::cbrt(r[2]);
    const float sxy = std::sqrt(std::max(0.0f, 1 - z * z));
    local = {sxy * std::cos(a) * rr * half.x, z * rr * half.y, sxy * std::sin(a) * rr * half.z};
  } else if (shape == 2) {
    local = {(r[0] * 2 - 1) * half.x, (r[1] * 2 - 1) * half.y, (r[2] * 2 - 1) * half.z};
  } else if (shape == 3) {
    const float a = r[1] * kTau, rr = std::sqrt(r[2]);
    local = {std::cos(a) * rr * half.x, 0, std::sin(a) * rr * half.z};
  }
  const F3 pos = xyz(b.origin) + xyz(b.axis_x) * local.x + xyz(b.axis_y) * local.y + xyz(b.axis_z) * local.z;
  const F3 d = xyz(b.dir);
  const float cos_t = 1 - (1 - b.dir[3]) * r[3];
  const float sin_t = std::sqrt(std::max(0.0f, 1 - cos_t * cos_t));
  const float phi = r[4] * kTau;
  const F3 up = std::fabs(d.y) < 0.99f ? F3{0, 1, 0} : F3{1, 0, 0};
  const F3 t = normalize(cross(up, d));
  const F3 bt = cross(d, t);
  const F3 vdir = d * cos_t + (t * std::cos(phi) + bt * std::sin(phi)) * sin_t;
  const float speed = b.life[2] * (1 + b.life[3] * (r[5] * 2 - 1));
  const float life = std::max(0.05f, b.life[0] * (1 + b.life[1] * (r[6] * 2 - 1)));
  const float age = b.origin[3] * (float(rel) + 0.5f) / float(std::max(1u, b.spawn[1]));
  q.p[0] = pos.x, q.p[1] = pos.y, q.p[2] = pos.z, q.p[3] = age;
  const F3 v = vdir * speed;
  q.v[0] = v.x, q.v[1] = v.y, q.v[2] = v.z, q.v[3] = life;
  q.r[0] = r[7] * 2 - 1;
  q.r[1] = rnd(i, 8, seed) * kTau;
  q.r[2] = rnd(i, 9, seed) < 0.5f ? -1.0f : 1.0f;
  q.r[3] = 0;
  integrate(b, q, age);
}

void set3(float* out, const std::array<double, 3>& v, float w) {
  out[0] = float(v[0]), out[1] = float(v[1]), out[2] = float(v[2]), out[3] = w;
}

}  // namespace

uint32_t particle_hash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}

std::vector<std::string_view> particle_preset_names() {
  std::vector<std::string_view> out;
  for (const Preset& p : kPresets) out.push_back(p.name);
  return out;
}

bool particle_preset(std::string_view name, ParticleParams& out) {
  for (const Preset& p : kPresets)
    if (p.name == name) {
      out = {};
      p.fill(out);
      return true;
    }
  return false;
}

uint32_t spawn_count(double rate, double dt, double& carry) {
  const double want = std::max(0.0, rate) * std::max(0.0, dt) + carry;
  const double n = std::floor(want + 1e-9);  // 1/60을 60번 더한 9.999..도 10으로
  carry = std::max(0.0, want - n);
  return uint32_t(std::min(n, double(kMaxParticlesPerEmitter)));
}

ParticleSimBlock particle_sim_block(const ParticleParams& p, const EmitterFrame& f, const std::array<double, 3>& anchor,
                                    const WeatherState& w, double time, float dt, uint32_t cursor, uint32_t count,
                                    uint32_t capacity, uint32_t seed, uint32_t wind_seed) {
  ParticleSimBlock b{};
  const std::array<double, 3> o{f.position[0] - anchor[0], f.position[1] - anchor[1], f.position[2] - anchor[2]};
  set3(b.origin, o, dt);
  set3(b.axis_x, f.axis_x, 0);
  set3(b.axis_y, f.axis_y, 0);
  set3(b.axis_z, f.axis_z, 0);
  // 나오는 쪽: 노드 축으로 돌린다 (크기는 빼고)
  std::array<double, 3> d{0, 0, 0};
  for (int a = 0; a < 3; ++a) {
    const std::array<double, 3>& ax = a == 0 ? f.axis_x : a == 1 ? f.axis_y : f.axis_z;
    const double len = std::sqrt(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
    if (len <= 0) continue;
    for (int c = 0; c < 3; ++c) d[size_t(c)] += ax[size_t(c)] / len * p.direction[size_t(a)];
  }
  double dl = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  if (dl < 1e-9) d = {0, 1, 0}, dl = 1;
  set3(b.dir, {d[0] / dl, d[1] / dl, d[2] / dl}, float(std::cos(std::clamp(p.spread, 0.0, 180.0) * kDeg)));
  b.life[0] = float(std::max(0.05, p.lifetime));
  b.life[1] = float(std::clamp(p.lifetime_jitter, 0.0, 1.0));
  b.life[2] = float(p.speed);
  b.life[3] = float(std::clamp(p.speed_jitter, 0.0, 1.0));
  b.force[0] = float(p.gravity * 9.81);
  b.force[1] = float(std::max(0.0, p.drag));
  b.force[2] = float(std::clamp(p.wind, 0.0, 1.0));
  b.force[3] = float(std::clamp(p.bounce, 0.0, 1.0));
  b.shape[0] = float(int(p.shape));
  for (int c = 0; c < 3; ++c) b.shape[c + 1] = float(std::max(0.0, p.shape_size[size_t(c)]) * 0.5);
  const double az = w.wind_direction * kDeg;
  b.wind[0] = float(std::sin(az));
  b.wind[1] = float(std::max(0.0, w.wind_speed));
  b.wind[2] = float(std::cos(az));
  b.wind[3] = float(std::clamp(w.gust, 0.0, 1.0));
  b.wind2[0] = float(time);
  b.wind2[1] = float(-anchor[1]);  // 땅 (월드 y = 0)
  b.wind2[2] = p.collide ? 1.0f : 0.0f;
  std::memcpy(&b.wind2[3], &wind_seed, 4);  // 바람 씨앗 (EnvironmentSettings::seed)
  set3(b.anchor, anchor, 0);
  b.spawn[0] = cursor;
  b.spawn[1] = count;
  b.spawn[2] = capacity;
  b.spawn[3] = seed;
  return b;
}

void particle_step(const ParticleSimBlock& b, uint32_t i, GpuParticle& q) {
  const uint32_t cap = b.spawn[2];
  if (i >= cap || cap == 0) return;
  const float dt = b.origin[3];
  const uint32_t rel = (i + cap - (b.spawn[0] % cap)) % cap;
  if (rel < b.spawn[1]) {
    spawn(b, i, rel, q);
  } else if (q.p[3] >= 0) {
    q.p[3] += dt;
    if (q.p[3] >= q.v[3]) {
      q.p[3] = -1;
    } else {
      integrate(b, q, dt);
    }
  }
}

}  // namespace prism::gfx

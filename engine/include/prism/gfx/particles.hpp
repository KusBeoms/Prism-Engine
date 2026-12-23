// GPU 입자 (자연현상 2단계): 방출기 값, 미리 설정, GPU 입자 배치와 시뮬레이션 식의 CPU 판.
//
// 입자는 GPU 저장 버퍼에서 계산 셰이더(shaders/particles.wgsl의 cs_main)가 움직이고, 정점 셰이더가 같은 버퍼를 읽어
// 카메라를 보는 네모로 그린다. CPU 판(particle_step)은 셰이더와 같은 식·같은 해시라서 시험이 GPU 결과와 견준다.
// 바람은 environment.hpp의 wind_at과 같은 잡음(32비트 해시)을 쓴다.
//
// 좌표: 입자 자리는 풀(pool)의 닻(anchor, 월드 double)에서 잰 float 오프셋이다. 그릴 때는 (닻 - 눈)을 더해
// 카메라 상대로 낸다. 방출기가 닻에서 1 km 넘게 가면 풀을 비우고 닻을 옮긴다 (먼 곳 떨림 방지).
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "prism/gfx/environment.hpp"

namespace prism::gfx {

enum class EmitShape { Point, Sphere, Box, Disc };
inline constexpr std::array<std::string_view, 4> kEmitShapeNames{"point", "sphere", "box", "disc"};
enum class ParticleBlend { Alpha, Add };
inline constexpr std::array<std::string_view, 2> kParticleBlendNames{"alpha", "add"};

inline constexpr int kMaxParticlesPerEmitter = 65536;

struct ParticleParams {
  double rate = 20;                       // 1초에 나오는 수
  double lifetime = 3;                    // 초
  double lifetime_jitter = 0.3;           // 0..1 (수명이 이 비율만큼 들쭉날쭉)
  double speed = 1.5;                     // 처음 빠르기 (m/s)
  double speed_jitter = 0.3;              // 0..1
  double spread = 25;                     // 방향 둘레 원뿔 반각 (도, 180이면 사방)
  std::array<double, 3> direction{0, 1, 0};  // 노드 좌표의 나오는 쪽
  EmitShape shape = EmitShape::Point;
  std::array<double, 3> shape_size{0.2, 0.2, 0.2};  // 구 지름·상자·원판 크기 (m, 노드 좌표)
  double size_start = 0.3, size_end = 1.2;  // 네모 한 변 (m)
  double size_jitter = 0.2;               // 0..1
  std::array<double, 4> color_start{0.8, 0.8, 0.8, 0.6};  // 선형 RGB + 불투명도
  std::array<double, 4> color_end{0.6, 0.6, 0.6, 0};
  double emissive = 0;                    // 스스로 내는 빛 (색 × 이 값, 불·불꽃)
  double gravity = 0;                     // 중력 배수 (1이면 9.81 m/s² 아래, 음수면 뜬다)
  double drag = 0.3;                      // 공기 저항 (1/s, 바람 속도로 끌려간다)
  double wind = 0.5;                      // 바람을 따르는 정도 0..1
  double spin = 0;                        // 돌기 (도/s, 방향은 입자마다 무작위)
  bool collide = false;                   // 장면(건물·지형·메시, 없으면 월드 y = 0)에 부딪히면 튄다
  double bounce = 0.3;                    // 튀는 비율 0..1
  ParticleBlend blend = ParticleBlend::Alpha;
  bool lit = true;                        // 해와 하늘빛을 받는다 (거짓이면 색 그대로)
  int max_particles = 2000;               // 풀 크기 (1..65536)
  bool operator==(const ParticleParams&) const = default;
};

std::vector<std::string_view> particle_preset_names();
// 이름을 모르면 false
bool particle_preset(std::string_view name, ParticleParams& out);

// 이 걸음에 낼 수: 비율 × dt에 지난 나머지를 더하고 나머지를 carry에 둔다
uint32_t spawn_count(double rate, double dt, double& carry);

// ---- GPU 배치 (셰이더의 Particle·Sim과 같다) ----

struct GpuParticle {
  float p[4];  // xyz 닻 기준 자리 (m), w 나이 (초, 음수면 죽음)
  float v[4];  // xyz 속도 (m/s), w 수명 (초)
  float r[4];  // x 크기 무작위, y 처음 각도 (라디안), z 도는 쪽(±1), w 0
};
static_assert(sizeof(GpuParticle) == 48);

struct ParticleSimBlock {
  float origin[4];   // xyz 방출기 자리 (닻 기준), w dt
  float axis_x[4];   // 노드 축 (크기 포함, 모양 자리에)
  float axis_y[4];
  float axis_z[4];
  float dir[4];      // xyz 나오는 쪽 (월드, 단위), w cos(퍼짐)
  float life[4];     // 수명, 수명 들쭉, 빠르기, 빠르기 들쭉
  float force[4];    // x 아래 가속 (m/s²), y 저항, z 바람 따르기, w 튐
  float shape[4];    // x 모양 번호, yzw 반 크기
  float wind[4];     // x,z 바람 쪽 sin·cos, y 세기, w 돌풍
  float wind2[4];    // x 시각 (초), y 땅 높이 (닻 기준), z 부딪힘(1), w 0
  float anchor[4];   // xyz 닻 (월드, 바람 잡음 자리에), w 0
  uint32_t spawn[4]; // x 이어 낼 자리(cursor), y 낼 수, z 풀 크기, w 씨앗
  // 장면에 부딪히기 (그리기 쪽이 채운다. 0이면 월드 y = 0 땅만)
  float view_proj[16];  // 카메라 상대 (투영 × 보기)
  float eye[4];      // xyz 닻 - 눈, w 화면 거리(장면 알파)를 쓴다 (1)
  float ground[4];   // xy 위에서 본 지도의 칸 맞춤 밀기 (m), z 1/지도 한 변 (0이면 지도 없음), w 깊이 0의 높이 (눈 기준)
  float ground2[4];  // x 깊이 1까지의 높이 (m), yzw 0
};
static_assert(sizeof(ParticleSimBlock) == 304);

// 시뮬레이션 블록 만들기 (월드 → 닻 기준). node는 방출기 노드의 월드 변형 (열 우선 3×3 + 자리)
struct EmitterFrame {
  std::array<double, 3> position{0, 0, 0};
  std::array<double, 3> axis_x{1, 0, 0}, axis_y{0, 1, 0}, axis_z{0, 0, 1};
};
ParticleSimBlock particle_sim_block(const ParticleParams& p, const EmitterFrame& f, const std::array<double, 3>& anchor,
                                    const WeatherState& wind, double time, float dt, uint32_t cursor, uint32_t count,
                                    uint32_t capacity, uint32_t seed, uint32_t wind_seed = 1);

// 셰이더 cs_main의 CPU 판: 입자 i 하나를 한 걸음 (시험용, GPU와 같은 식)
void particle_step(const ParticleSimBlock& b, uint32_t i, GpuParticle& q);
// 32비트 해시 (셰이더 hash_u32와 같다)
uint32_t particle_hash(uint32_t x);

}  // namespace prism::gfx

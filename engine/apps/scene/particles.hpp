// GPU 입자 그리기 (자연현상 2단계): 방출기마다 저장 버퍼 풀 하나를 두고, 프레임마다 계산 셰이더로 움직인 뒤
// 같은 버퍼를 정점 셰이더가 읽어 카메라를 보는 네모로 HDR 장면에 그린다.
//   계산  prism.fx/particles   방출기마다 Dispatch 하나 (64개 묶음)
//   그리기 prism.fx/particles  장면 깊이로 가리되 깊이는 쓰지 않는다. 알파 섞기는 Over, 더하기는 Add
// 프레임에 보이지 않은 방출기의 풀은 버린다. CPU는 입자 자리를 모른다 (만들고 비우는 것만 정한다).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "prism/gfx/environment.hpp"
#include "prism/gfx/particles.hpp"
#include "prism/gfx/rain_cover.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

struct ParticleEmitterInput {
  uint64_t id = 0;                // 방출기 열쇠 (에디터 노드 id)
  gfx::ParticleParams params;
  gfx::EmitterFrame frame;        // 노드 월드 자리·축 (camera.eye와 같은 공간)
  bool emitting = true;           // 거짓이면 새로 내지 않는다 (산 입자는 마저 산다)
  uint64_t restart = 0;           // 바뀌면 풀을 비운다
  uint32_t burst = 0;             // 이번 프레임에 한꺼번에 더 낼 수
};

struct ParticleFrameInput {
  std::vector<ParticleEmitterInput> emitters;
  gfx::WeatherState weather;      // 바람 (wind_direction·wind_speed·gust)
  uint32_t wind_seed = 1;
  double time = 0;                // 장면 초 (바람 잡음)
};

struct ParticleStats {
  int emitters = 0;
  uint64_t capacity = 0;          // 풀 칸 합
  uint64_t bytes = 0;             // GPU 버퍼 크기 합
  uint64_t spawned = 0;           // 이번 프레임에 낸 수
  int colliding = 0;              // 장면에 부딪히는 방출기 수
  int smoke_shadows = 0;          // 그림자를 드리운 연기 방출기 수
};

// 입자가 부딪히는 장면. 둘 다 비면 월드 y = 0 땅에만 부딪힌다
struct ParticleScene {
  gpu::TextureHandle color;       // 불투명까지 그린 장면 (알파 = 눈에서 거리)
  Mat4 view_proj;                 // 그 그림을 그린 카메라 상대 행렬
  DVec3 eye{};
  gpu::TextureHandle ground_map;  // 똑바로 위에서 본 깊이 지도 (화면 밖·가려진 곳)
  const gfx::RainCover* ground = nullptr;
};

class ParticleRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  // name: particles 또는 smoke_shadow
  bool set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error);
  // 풀을 맞추고 계산 셰이더로 dt만큼 움직인다
  void simulate(gpu::Device& device, const ParticleFrameInput& in, float dt, const ParticleScene& scene = {});
  // color(HDR)·depth에 그린다. view_proj는 카메라 상대, ambient는 하늘빛 평균 휘도
  void draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
            const Mat4& view_proj, const Vec4& sun_dir, const Vec4& sun_color, const Vec3& ambient,
            gpu::TextureHandle cloud_map, const float (&cloud0)[4], const float (&cloud1)[4],  // 구름 그림자 (FrameLightBlock)
            double nearest = 0, double farthest = 1e300);  // 방출기 자리가 눈에서 [nearest, farthest)인 것만 (반투명과 차례를 맞출 때)
  // 눈에서 [nearest, farthest)에 그릴 방출기가 있는가
  bool any_between(const DVec3& eye, double nearest, double farthest) const;
  // 연기 그림자 (패스 prism.fx/smoke_shadow): 앞 프레임에 움직인 연기를 해 쪽으로 눌러 그린 지도. 구름 지도(없으면 빈 것)를 r에 옮긴다.
  // k는 해 xz / 해 y, strength 0..1. 그릴 연기가 없으면 빈 것을 준다. off·extent는 지도 자리
  gpu::TextureHandle render_smoke_shadow(gpu::Device& device, const DVec3& eye, const std::array<double, 2>& k, double strength,
                                         gpu::TextureHandle clouds, uint32_t clouds_size, std::array<double, 2>& off, double& extent);
  const ParticleStats& stats() const { return stats_; }
  // 시험용: 방출기의 풀 버퍼와 크기 (없으면 0)
  gpu::BufferHandle pool_buffer(uint64_t id) const;
  uint32_t pool_capacity(uint64_t id) const;
  bool empty() const { return pools_.empty(); }

private:
  struct Pool {
    gpu::BufferHandle buffer;
    uint32_t capacity = 0;
    std::array<double, 3> anchor{0, 0, 0};
    uint32_t cursor = 0;
    double carry = 0;
    uint64_t restart = 0;
    uint64_t seen = 0;
    gfx::ParticleParams params;
  };
  void release_pool(gpu::Device& device, Pool& p);
  bool make_pool(gpu::Device& device, Pool& p, uint32_t capacity, const std::array<double, 3>& anchor);
  bool ensure_uniforms(gpu::Device& device, uint32_t slots);

  gpu::PipelineHandle sim_, draw_alpha_, draw_add_;
  gpu::BufferHandle uniforms_, frame_dummy_;
  gpu::TextureHandle tex_dummy_;
  // 연기 그림자
  gpu::PipelineHandle smoke_, smoke_base_;
  gpu::BufferHandle smoke_uniforms_;
  gpu::TextureHandle smoke_map_;
  uint32_t smoke_n_ = 0;
  int smoke_shadows_ = 0;
  uint32_t uniform_slots_ = 0;
  std::map<uint64_t, Pool> pools_;
  uint64_t frame_ = 0;
  ParticleStats stats_;
  std::vector<uint64_t> drawn_;  // 이번 프레임에 움직인 방출기 (그리기 순서)
};

}  // namespace prism::scene

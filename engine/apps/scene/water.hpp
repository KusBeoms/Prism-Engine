// 물 그리기 (자연현상 7단계, shaders/water.wgsl, 패스 prism.render/water):
//   바다  카메라 둘레 동심 고리 격자 (가까이 촘촘, 수평선까지). 고리 수는 품질 단계 water_rings
//   호수·강·폭포  노드 로컬 XZ 판의 격자 (한 변 칸 수 ≤ water_rings)
//   곡선 강  가운데 선을 따라 펼친 띠 (정점 버퍼, 강이 바뀔 때만 다시 만든다). 64줄 토막마다 화면 밖이면 그리지 않고 멀면 성기게 (LOD 4단계)
// 수면은 Gerstner 파도(gfx::water_waves)로 정점을 옮기고, 조각 셰이더가 반사(화면 반사 + 하늘 지도), 굴절(지금 장면을
// 비틀어 읽기), 물 두께만큼 흡수·산란, 해 반짝임, 거품(파도 꼭대기·얕은 곳·흐름)을 칠한다. 장면 알파(거리)와 깊이를 쓴다.
// 바다는 품질 단계가 받으면 FFT 스펙트럼(gfx/ocean_fft.hpp, shaders/ocean_fft.wgsl)의 지도로 움직인다.
// 카메라가 바다 밑이면 먼저 물 밑 안개(prism.render/underwater)로 장면을 물빛으로 덮고, 수면은 밑에서 본 모습으로 그린다.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "city_renderer.hpp"
#include "prism/gfx/ocean_fft.hpp"
#include "prism/gfx/raytrace.hpp"
#include "prism/gfx/ripples.hpp"
#include "prism/gfx/water.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

inline constexpr int kMaxWaterBodies = 16;
inline constexpr int kStripLods = 4;  // 곡선 강 토막의 LOD 단계 (줄·칸을 1, 2, 4, 8마다 하나)

struct WaterBodyInput {
  uint64_t id = 0;
  gfx::WaterParams params;
  // 노드 월드 변형 (camera.eye와 같은 공간): 자리와 축 (축 길이 = 노드 크기, 판은 로컬 x·z −0.5..0.5)
  std::array<double, 3> position{0, 0, 0};
  std::array<double, 3> axis_x{1, 0, 0}, axis_y{0, 1, 0}, axis_z{0, 0, 1};
  // 곡선 강이면 띠 (판 대신). 띠 좌표 + strip_origin = 월드 자리
  std::shared_ptr<const gfx::WaterStrip> strip;
  std::array<double, 3> strip_origin{0, 0, 0};
};

struct WaterFrameInput {
  std::vector<WaterBodyInput> bodies;
  double wind_speed = 0, wind_direction = 0;  // 파도를 정하는 바람 (날씨 전체 값, 돌풍 없이)
  uint32_t seed = 1;
  double time = 0;                            // 장면 초 (water.height와 같은 시각)
  const std::deque<gfx::RipplePush>* ripples = nullptr;  // 물을 민 것들 (ripple_origin을 더하면 camera.eye와 같은 공간)
  DVec3 ripple_origin{0, 0, 0};
};

struct WaterLook {
  Vec4 sun_dir{0, 1, 0, 0};   // xyz 빛이 오는 쪽
  Vec4 sun_color{0, 0, 0, 0}; // rgb 해 휘도
  Vec3 env{1, 1, 1};          // 환경광 배율 (하늘 광원 색 × 세기)
  double rain = 0;            // 빗방울 고리
  int ssr_steps = 24;         // 화면 반사 걸음 (0이면 하늘 지도만)
  int rings = 192;            // 품질 단계
  int fft = 0;                // FFT 바다 칸 수 (0이면 Gerstner 파도)
  int ripples = 0;            // 물결 격자 한 변 칸 수 (0이면 물결 없음)
  bool underwater = true;     // 물 밑 안개를 쓴다
  // 해 그림자 단계·구름 그림자·비 가림 (장면 면과 같은 값과 지도). light가 없으면 모두 끈다
  const FrameLightBlock* light = nullptr;
  gpu::TextureHandle shadow, clouds, rain_cover;
};

struct WaterStats {
  int bodies = 0;
  uint64_t vertices = 0;  // 그린 정점 (곡선 강은 인덱스) 수
  bool underwater = false;
  bool ripples = false;   // 물결 격자를 풀었다
  std::array<int, kStripLods> strip_lods{};  // LOD마다 그린 곡선 강 토막 수
};

class WaterRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error);
  // 카메라가 바다 밑인지 (파도 포함). 그리기 전에 물 밑 패스를 고를 때 쓴다
  bool underwater(const WaterFrameInput& in, const Camera& cam, bool fft) const;
  // scene_copy: 지금 장면(불투명까지)의 복사본 (알파 = 거리). env: PBR 환경 텍스처
  WaterStats draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, gpu::TextureHandle scene_copy,
                  gpu::TextureHandle env, uint32_t w, uint32_t h, const Camera& cam, const Mat4& view_proj,
                  const WaterFrameInput& in, const WaterLook& look);
  // 광선 추적용 수면 (잔잔한 면, 물결은 셰이더 법선): 물 값이나 띠가 바뀔 때만 BVH를 다시 짓는다
  void rt_instances(const WaterFrameInput& in, const Camera& cam, std::vector<gfx::RtInstance>& out);

private:
  struct Chunk {
    uint32_t first[kStripLods]{}, count[kStripLods]{};  // LOD마다 인덱스
    std::array<double, 3> center{};    // 띠 좌표
    double radius = 0;
  };
  struct StripMesh {
    std::shared_ptr<const gfx::WaterStrip> strip;
    gpu::BufferHandle vertices, indices;
    std::vector<Chunk> chunks;
    double spacing = 1;
    bool used = false;
  };
  struct RtBody {
    std::shared_ptr<const gfx::WaterStrip> strip;
    std::array<float, 8> look{};
    std::shared_ptr<const gfx::RtMesh> mesh;
    bool used = false;
  };
  StripMesh* strip_mesh(gpu::Device& device, const WaterBodyInput& b);

  // FFT 바다 (패스 prism.render/ocean_fft): 옮김·기울기 지도를 채운다. 못 만들면 거짓 (Gerstner로 그린다)
  bool ocean_maps(gpu::Device& device, const gfx::OceanSea& sea, int n, double time);

  // 물결 (패스 prism.render/ripples): 밀린 물이 있을 때만 카메라 둘레 격자를 풀어 지도에 쓴다. 쓸 지도가 있으면 참
  bool ripple_map(gpu::Device& device, const WaterFrameInput& in, const DVec3& eye, int n);

  std::array<gpu::PipelineHandle, 2> ripple_{};  // 한 걸음, 지도 쓰기
  gpu::BufferHandle ripple_uniforms_, ripple_pushes_;
  std::array<gpu::BufferHandle, 2> ripple_state_{};
  gpu::TextureHandle ripple_map_;
  int ripple_n_ = 0, ripple_at_ = 0;     // 칸 수, 마지막 걸음이 든 버퍼
  bool ripple_on_ = false;               // 격자에 물결이 남아 있다
  double ripple_time_ = 0, ripple_last_push_ = 0, ripple_wait_ = 0;
  uint64_t ripple_serial_ = 0;           // 넣은 마지막 것
  std::array<int64_t, 2> ripple_cell_{}; // 격자 첫 칸의 월드 칸 번호
  std::array<gpu::PipelineHandle, 3> fft_{};  // 스펙트럼, 역변환 한 단계, 지도 쓰기
  gpu::BufferHandle fft_uniforms_, fft_h0_, fft_work_;
  gpu::TextureHandle fft_move_, fft_slope_;
  int fft_n_ = 0;
  bool fft_ready_ = false;  // fft_h0_가 fft_sea_의 스펙트럼이다
  gfx::OceanSea fft_sea_;
  std::array<double, gfx::kOceanCascades> fft_variance_{};
  std::vector<float> fft_scratch_;
  gpu::PipelineHandle surface_, strip_, under_;
  gpu::BufferHandle uniforms_, frame_;
  std::map<uint64_t, StripMesh> strips_;  // 노드 id마다
  std::map<uint64_t, RtBody> rt_;
};

}  // namespace prism::scene

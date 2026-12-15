// 도시 그리기: 표본 도시를 GPU에 한 번 올려 두고, 카메라가 바뀔 때마다 다시 그린다.
// 장면 검사(C1-3)와 뷰어 창·캔버스(C1-4)가 같이 쓴다. 그래서 창과 캔버스에 같은 그림이 나온다.
#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>

#include "city_view.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

// shaders/mesh.wgsl의 Uniforms와 같은 배치(160바이트)
struct MeshUniforms {
  Mat4 view_proj;
  Mat4 model;
  Vec4 sun_dir;  // xyz 방향, w 세기
  Vec4 tint;     // xyz 곱할 색, w 하늘빛 세기
  Vec4 params;   // x 보기 방식(0 빛, 1 빛 없이, 2 선, 3 법선), y 1이면 정점색 대신 tint만
};
static_assert(sizeof(MeshUniforms) == 176 && sizeof(MeshUniforms) <= gpu::kUniformAlign);

// 위치·법선·색(float 3개씩) 정점을 쓰는 메시 파이프라인(뒷면 컬링, reverse-Z 깊이)
// shader가 nullptr이면 빌드에 넣은 mesh 셰이더
gpu::PipelineDesc mesh_pipeline_desc(const gpu::ShaderBlob* shader = nullptr);

// 도시가 놓이는 월드 위치. 원점에서 4000 km 떨어져 있다(카메라 상대 렌더링 검사).
inline const DVec3 kCityBase{4'000'000.0, 0.0, -4'000'000.0};
inline constexpr float kSkyClear[4] = {0.45f, 0.60f, 0.85f, 1.0f};

// 도시 주위를 도는 카메라. 각도는 도, 거리는 미터. 목표점은 kCityBase에서 잰 오프셋.
struct OrbitCamera {
  double yaw = 40.2;     // +z에서 +x 쪽으로 돈 각도
  double pitch = 29.3;   // 땅에서 올려다본 각도(위에서 내려다봄)
  double distance = 337.6;
  DVec3 target{-15, 0, -10};
  float fov_deg = 55.0f;

  Camera camera() const;
  // 마우스 끌기(픽셀)와 휠(눈금)로 움직인다. 각도와 거리는 알맞은 범위로 묶는다.
  void orbit(double dx_px, double dy_px);
  void zoom(double wheel_steps);
  void pan(double dx_px, double dy_px, double viewport_height_px);
};

// 도시 그리기 방식: 에디터 보기(빛·빛 없이·선·법선)와 도시를 숨길지
struct CityDrawOptions {
  int mode = 0;         // 0 빛, 1 빛 없이, 2 선, 3 법선
  bool city = true;     // 거짓이면 하늘만 (선택만 보기)
  bool clip = false;    // 참이면 clip_rect(픽셀) 밖은 그리지 않는다 (3D 뷰 자리)
  gpu::Rect clip_rect;
};

// 도시와 에디터 노드가 같이 쓰는 해 방향(xyz)과 세기(w)
inline constexpr Vec4 kCitySun{0.45f, 0.80f, 0.40f, 0.9f};

class CityRenderer {
public:
  // 도시를 짓고 GPU에 올린다. 실패하면 false와 이유.
  bool init(gpu::Device& device, std::string* error);
  // color(RGBA8)·depth(Depth32Float) 타깃에 그린다. 둘은 크기가 같아야 한다.
  // extra: 같은 패스(같은 깊이)에 함께 그릴 것(에디터 노드). 유니폼은 그리는 쪽이 채운다.
  void draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, uint32_t width, uint32_t height,
            const Camera& camera, const CityDrawOptions& options = {}, std::span<const gpu::Draw> extra = {});
  const CityMesh& mesh() const { return mesh_; }
  // 편집하는 도시로 바꾼다: 칸(셀)마다 해시를 비교해 바뀌었거나 새로 생긴 칸만 GPU에 다시 올리고, 사라진 칸은 지운다.
  // 한 번 부르면 그다음부터는 처음 지은 표본 메시 대신 칸들을 그린다. 다시 올린 칸 수를 돌려준다.
  size_t sync(gpu::Device& device, const std::map<city::CellKey, city::PreviewCell>& cells);
  bool synced() const { return synced_; }
  size_t cell_count() const { return cells_.size(); }
  size_t triangle_count() const;  // 지금 그리는 삼각형 수
  // 셰이더를 바꾼다 (셰이더 고쳐 보기). 파이프라인을 못 만들면 앞의 것을 두고 false와 이유.
  bool set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error);

private:
  struct GpuCell {
    uint64_t hash = 0;
    gpu::BufferHandle vertices;
    uint32_t count = 0;
    bool ready = false;
  };
  CityMesh mesh_;
  std::map<city::CellKey, GpuCell> cells_;
  bool synced_ = false;
  gpu::PipelineHandle pipeline_;
  gpu::BufferHandle vertices_;
  gpu::BufferHandle uniforms_;
};

// 하늘(kSkyClear)이 아닌 픽셀 비율(0~100). 뷰어 검사가 도시가 그려졌는지 본다.
int covered_percent(std::span<const uint8_t> rgba);

// 창이나 캔버스 크기에 맞춰 색·깊이 타깃을 다시 만든다.
struct RenderTargets {
  gpu::TextureHandle color, depth;
  uint32_t width = 0, height = 0;
  // 크기가 그대로면 아무것도 안 한다. 실패하면 false.
  bool ensure(gpu::Device& device, uint32_t w, uint32_t h);
};

}  // namespace prism::scene

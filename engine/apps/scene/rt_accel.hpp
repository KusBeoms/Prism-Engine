// 하드웨어 광선 추적의 가속 구조 (C6). gfx::RtScene이 묶은 것과 같은 메시·인스턴스를 장치의 가속 구조로 짓는다.
// 셰이더는 광선이 어느 삼각형에 닿는지만 장치에 묻고(shaders/rt_query.inc.wgsl), 재질은 RtScene의 버퍼에서 읽는다.
// 가속 구조를 만들고 지우는 곳은 여기뿐이다. Device::ray_query()가 거짓이면 아무것도 하지 않는다.
#pragma once

#include <map>
#include <memory>
#include <span>
#include <vector>

#include "prism/gfx/raytrace.hpp"
#include "prism/gpu/device.hpp"

namespace prism::scene {

class RtAccel {
public:
  // scene.pack(instances) 바로 뒤에 부른다. 새 메시의 아래층과 위층을 짓는다.
  // 거짓이면 이 프레임은 소프트웨어로 추적한다 (빈 장면이거나 짓지 못함).
  bool update(gpu::Device& device, const gfx::RtScene& scene, std::span<const gfx::RtInstance> instances);
  void release(gpu::Device& device);
  // 이 프레임에 쓸 위층 (update가 실패했거나 부르지 않았으면 빈 핸들)
  gpu::AccelHandle handle() const { return ready_ ? top_ : gpu::AccelHandle{}; }
  void skip_frame() { ready_ = false; }

private:
  struct Mesh {
    std::shared_ptr<const gfx::RtMesh> held;  // 주소가 다시 쓰이지 않게 잡아 둔다
    gpu::AccelHandle accel;
    bool opaque = true, used = false;
  };
  std::map<const gfx::RtMesh*, Mesh> meshes_;
  gpu::AccelHandle top_;
  bool ready_ = false;
  std::vector<gpu::AccelInstance> rows_;  // 다시 쓴다
};

}  // namespace prism::scene

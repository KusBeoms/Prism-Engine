// 입자 방출기 (자연현상 2단계): particle_emitter 컴포넌트가 붙은 노드는 그 자리에서 GPU 입자를 낸다.
// 값은 scene.set으로 바꾸고, 미리 설정은 particles.preset이 컴포넌트 값을 통째로 채운다. 입자 자체는 GPU에만 있다.
#pragma once

#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"
#include "prism/gfx/particles.hpp"

namespace prism::editor {

struct ParticleEmitter {
  NodeId id = 0;
  xf::Affine world;          // 노드 월드 변형
  gfx::ParticleParams params;
  bool emitting = true;      // 컴포넌트 enabled
};

// 씬의 방출기 (숨긴 노드는 뺀다. 꺼진 것도 넣는다: 산 입자가 마저 산다)
std::vector<ParticleEmitter> particle_emitters(const Scene& scene);
// 컴포넌트 값 ⇄ 방출기 값 (모르는 칸은 기본값)
gfx::ParticleParams particle_params(const Json& component);
Json particle_json(const gfx::ParticleParams& p, bool enabled = true, const std::string& preset = "");
// particle_emitter 컴포넌트 스키마 (등록용)
const char* particle_emitter_schema();

}  // namespace prism::editor

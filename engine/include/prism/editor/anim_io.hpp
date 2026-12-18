// 동작 내보내기 (C5-1 487): 애니메이터 노드와 그 아래(메시·뼈대 메시)를 동작 클립과 함께 glTF 2.0으로 쓴다.
#pragma once

#include <string>
#include <vector>

#include "prism/editor/anim.hpp"

namespace prism::editor {

struct AnimExportStats {
  size_t nodes = 0, meshes = 0, skins = 0, clips = 0, channels = 0;
};

// 노드 변형은 바인드 포즈(rest), 클립 채널은 ease 키가 있으면 fps로 구워 LINEAR로, 아니면 키 그대로 LINEAR로.
// path 확장자가 .glb면 한 파일, .gltf면 버퍼를 글 안에 넣는다.
bool export_anim_gltf(const Scene& sc, NodeId root, const anim::Animator& an, const std::vector<int>& clips,
                      const std::string& path, double fps, AnimExportStats* stats, std::string* error);

}  // namespace prism::editor

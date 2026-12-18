// 프로브 GI 볼륨 (C4c 186): probe_volume 컴포넌트가 붙은 노드의 상자(노드 위치 가운데, size × 노드 크기, 돌림은
// 무시하고 축에 맞춤)에 counts개씩 프로브를 놓는다. 그리기가 프로브마다 큐브 면 6장을 그려 조도 SH로 굽고, 상자 안
// 표면은 하늘 환경광 대신 그 조도를 쓴다 (가림·튕긴 빛). 켜진 볼륨 중 id가 가장 작은 하나만 쓴다.
// 다시 굽기는 probe.bake (값·위치를 바꾸면 저절로 다시 굽는다).
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"
#include "prism/gfx/probes.hpp"

namespace prism::editor {

struct ProbeVolume {
  NodeId id = 0;
  DVec3 center;                         // 에디터 좌표
  DVec3 size{20, 6, 20};                // 축에 맞춘 상자 크기 (m)
  std::array<int, 3> counts{8, 3, 8};   // 축마다 프로브 수 (2..32)
  double intensity = 1;
  double normal_bias = 0.5;
  int per_frame = 4;
};

// 씬의 켜진 프로브 볼륨 (숨긴 노드는 뺀다), id 순
std::vector<ProbeVolume> probe_volumes(const Scene& scene);
// 그리기가 쓰는 볼륨 (켜진 것 중 첫째)
std::optional<ProbeVolume> active_probe_volume(const Scene& scene);
// 볼륨의 격자 (에디터 좌표, 수를 묶은 뒤)
gfx::ProbeGrid probe_grid(const ProbeVolume& v);
// probe_volume 컴포넌트 스키마 (등록용)
const char* probe_volume_schema();

}  // namespace prism::editor

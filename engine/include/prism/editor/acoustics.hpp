// 재질 소리 값 (소리 개편 1단계): 재질마다 소리가 어떻게 튀고(흡음·산란), 벽을 얼마나 지나가고(투과 손실),
// 부딪히면 어떻게 우는지(밀도·단단함·감쇠)와 녹음 슬롯을 둔다.
//
//  - 값은 옥타브 7칸 (125, 250, 500, 1k, 2k, 4k, 8k Hz).
//  - 재질(.pmat)의 acoustic 칸은 바꾼 칸만 적는다: {"preset":"wood","absorption":[...],"impact_clips":[...]}.
//    나머지는 프리셋에서 온다. 프리셋 값의 출처는 presets()의 source에 적었다 (acoustics.cpp 머리말 참고).
//  - 노드가 실제로 쓰는 소리 재질: 몸체(body)의 sound_material → 메시 슬롯 0의 재질 → 재질 이름·PBR 값으로 짐작 → generic.
#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/scene.hpp"

namespace prism::editor {
struct Material;
}

namespace prism::editor::acoustics {

inline constexpr int kBands = 7;
inline constexpr std::array<double, kBands> kBandHz{125, 250, 500, 1000, 2000, 4000, 8000};
using Bands = std::array<float, kBands>;

struct Acoustic {
  std::string preset = "generic";
  Bands absorption{};       // 0..1 (흡음 계수)
  float scattering = 0.1f;  // 0..1 (0 거울 반사, 1 사방으로)
  Bands transmission_db{};  // 지나갈 때 줄어드는 dB (0 = 그대로, 큰 값 = 막힘)
  float density = 1500;     // kg/m³
  float young = 5e9f;       // 단단함 (영률, Pa)
  float poisson = 0.3f;
  float damping_alpha = 10;    // 레일리 감쇠 α (1/s)
  float damping_beta = 5e-8f;  // 레일리 감쇠 β (s)
  float hardness = 0.5f;       // 0..1: 부딪힘 순간 길이 (단단할수록 짧고 밝다)
  float roughness = 0.4f;      // 0..1: 긁힘·굴림 잡음
  float thickness = 0.1f;      // m: 투과 손실(질량 법칙) 계산용 두께
  std::vector<std::string> impact_clips;  // 녹음이 있으면 합성 대신 쓴다
  std::string scrape_clip;
  std::string roll_clip;
};

struct Preset {
  std::string_view name;
  std::string_view title;   // 한국어 이름
  std::string_view source;  // 값의 출처와 라이선스
  Acoustic values;
};

std::span<const Preset> presets();
const Preset* find_preset(std::string_view name);
// 프리셋 이름 (모르면 generic)
Acoustic preset_values(std::string_view name);

// 질량 법칙(마구잡이 입사) 투과 손실: 20·log10(m·f) − 47 dB, m = 밀도 × 두께 (kg/m²), 0..80 dB
Bands mass_law_db(double density, double thickness);

// 바꾼 칸(overrides)을 프리셋 위에 얹는다. 틀린 꼴·범위 밖 값은 건너뛰거나 묶는다
Acoustic resolve(const Json& overrides);
// 값 전부 (읽기용)
Json to_json(const Acoustic& a);
// 바꾼 칸 JSON을 정리한다: 아는 칸만, 범위로 묶고, preset은 아는 이름만 (모르는 이름은 뺀다)
Json sanitize_overrides(const Json& overrides);
// material.set처럼 일부만 바꿀 때: 준 칸만 덮는다 ("reset":true면 먼저 비운다)
Json merge_overrides(const Json& base, const Json& patch);

// 재질에 acoustic 칸이 없을 때: 이름(한·영 낱말)과 PBR 값으로 프리셋을 짐작한다
std::string guess_preset(const Material& m);

// acoustic JSON 스키마 (material.set·create가 쓴다)와 그 안의 칸들 (audio.material.set이 쓴다)
const char* overrides_schema();
const char* overrides_properties();

struct NodeAcoustic {
  Acoustic values;
  std::string from;  // "body" | "material" | "guess" | "default"
  std::string material_id;
};
// 노드가 실제로 쓰는 소리 재질
NodeAcoustic of_node(const Scene& scene, NodeId id);

}  // namespace prism::editor::acoustics

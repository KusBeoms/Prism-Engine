// 재질 소리 값 (소리 개편 1단계). acoustics.hpp 설명 참고.
//
// 값의 출처 (프리셋마다 source 칸에도 적었다):
//  - 흡음 계수: pyroomacoustics 재질 DB (pyroomacoustics/data/materials.json, MIT 라이선스,
//    Copyright (c) 2014-2017 EPFL-LCAV, (c) 2018-2026 Robin Scheibler and pyroomacoustics contributors)
//    과 Resonance Audio (platforms/common/room_effects_utils.cc, Apache License 2.0, Copyright 2018 Google Inc.).
//    값을 그대로 옮겼다(6칸인 항목은 마지막 값을 8 kHz에 되풀이, Resonance의 9칸은 125 Hz부터 7칸).
//    라이선스 문구: engine/third_party_notices/acoustics.md
//  - 울림 감쇠(레일리 α·β): 도자기·트래버틴·나무·강철·플라스틱·유리는 Sterling·Lin의 실제 물체 측정
//    ("Audio-Material Reconstruction for Virtualized Reality Using a Probabilistic Damping Model", 표 1)에서 시작.
//    나머지와 밀도·영률·푸아송 비는 흔한 공학 값(추정). 부드러운 재질(천·흙·풀·눈)은 울림 대신 잡음으로 들리게 크게 잡았다.
//  - 투과 손실: 질량 법칙 20·log10(m·f) − 47 dB (m = 밀도 × 두께). 일치 주파수 골은 넣지 않았다.
//  - 산란: 공개 측정값이 거의 없어 거칠기로 추정 (0.05 + 0.6 × 거칠기).
//  흡음 표 출처를 쓰지 않은 프리셋(흙·자갈·눈·플라스틱)은 source에 "추정"이라고 적었다.
#include "prism/editor/acoustics.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "prism/editor/material.hpp"

namespace prism::editor::acoustics {
namespace {

struct Row {
  const char* name;
  const char* title;
  const char* source;
  Bands absorption;
  float density, young, poisson, alpha, beta, hardness, roughness, thickness;
};

// 흡음 7칸은 출처 표 그대로. 나머지 숫자 순서: 밀도, 영률, 푸아송, α, β, 단단함, 거칠기, 두께
const Row kRows[] = {
    {"generic", "보통 단단한 면", "흡음: pyroomacoustics hard_surface (MIT) · 울림·투과: 추정",
     {0.02f, 0.02f, 0.03f, 0.03f, 0.04f, 0.05f, 0.05f}, 1500, 5e9f, 0.3f, 10, 5e-8f, 0.5f, 0.4f, 0.1f},
    {"concrete", "콘크리트", "흡음: pyroomacoustics rough_concrete (MIT) · 울림: 추정 · 투과: 질량 법칙 15 cm",
     {0.02f, 0.03f, 0.03f, 0.03f, 0.04f, 0.07f, 0.07f}, 2300, 30e9f, 0.2f, 60, 1e-7f, 0.9f, 0.6f, 0.15f},
    {"brick", "벽돌", "흡음: pyroomacoustics brickwork (MIT) · 울림: 추정 · 투과: 질량 법칙 11 cm",
     {0.01f, 0.02f, 0.02f, 0.03f, 0.03f, 0.04f, 0.04f}, 1900, 15e9f, 0.2f, 50, 1e-7f, 0.85f, 0.7f, 0.11f},
    {"plaster", "회벽(매끈)", "흡음: Resonance Audio PLASTER_SMOOTH (Apache-2.0) · 울림: 추정 · 투과: 질량 법칙 2 cm",
     {0.013f, 0.015f, 0.020f, 0.030f, 0.040f, 0.050f, 0.100f}, 1100, 4e9f, 0.3f, 60, 2e-7f, 0.5f, 0.3f, 0.02f},
    {"drywall", "석고보드 벽", "흡음: pyroomacoustics plasterboard (MIT) · 울림: 추정 · 투과: 질량 법칙 2.6 cm",
     {0.15f, 0.10f, 0.06f, 0.04f, 0.04f, 0.05f, 0.05f}, 700, 2.5e9f, 0.3f, 70, 2e-7f, 0.4f, 0.3f, 0.026f},
    {"tile", "타일", "흡음: pyroomacoustics ceramic_tiles (MIT) · 울림: Sterling·Lin 도자기 접시 · 투과: 질량 법칙 1 cm",
     {0.01f, 0.01f, 0.01f, 0.02f, 0.02f, 0.02f, 0.02f}, 2400, 70e9f, 0.22f, 3.9f, 1e-8f, 0.95f, 0.1f, 0.01f},
    {"ceramic", "도자기", "흡음: pyroomacoustics ceramic_tiles (MIT) · 울림: Sterling·Lin 도자기 접시 · 투과: 질량 법칙 5 mm",
     {0.01f, 0.01f, 0.01f, 0.02f, 0.02f, 0.02f, 0.02f}, 2400, 70e9f, 0.22f, 3.9f, 1e-8f, 0.95f, 0.15f, 0.005f},
    {"stone", "돌", "흡음: pyroomacoustics limestone_wall (MIT) · 울림: Sterling·Lin 트래버틴 타일 · 투과: 질량 법칙 20 cm",
     {0.02f, 0.02f, 0.03f, 0.04f, 0.05f, 0.05f, 0.05f}, 2500, 50e9f, 0.25f, 1.3f, 2.5e-8f, 0.95f, 0.6f, 0.2f},
    {"marble", "대리석", "흡음: pyroomacoustics marble_floor (MIT) · 울림: Sterling·Lin 트래버틴 타일 · 투과: 질량 법칙 3 cm",
     {0.01f, 0.01f, 0.01f, 0.02f, 0.02f, 0.02f, 0.02f}, 2700, 60e9f, 0.27f, 1.3f, 2.5e-8f, 0.95f, 0.1f, 0.03f},
    {"glass", "유리", "흡음: pyroomacoustics glass_window (MIT) · 울림: Sterling·Lin 유리 타일 · 투과: 질량 법칙 6 mm",
     {0.10f, 0.05f, 0.04f, 0.03f, 0.03f, 0.03f, 0.03f}, 2500, 70e9f, 0.22f, 2.0f, 7.8e-8f, 1.0f, 0.05f, 0.006f},
    {"wood", "나무", "흡음: pyroomacoustics wood_16mm (MIT) · 울림: Sterling·Lin 나무 블록 · 투과: 질량 법칙 2 cm",
     {0.18f, 0.12f, 0.10f, 0.09f, 0.08f, 0.07f, 0.07f}, 600, 11e9f, 0.35f, 39, 1.3e-7f, 0.5f, 0.5f, 0.02f},
    {"plywood", "합판", "흡음: pyroomacoustics plywood_thin (MIT) · 울림: Sterling·Lin 나무 블록 · 투과: 질량 법칙 1.2 cm",
     {0.42f, 0.21f, 0.10f, 0.08f, 0.06f, 0.06f, 0.06f}, 550, 8e9f, 0.3f, 39, 1.3e-7f, 0.45f, 0.4f, 0.012f},
    {"metal", "금속(강철)", "흡음: Resonance Audio METAL (Apache-2.0) · 울림: Sterling·Lin 강철 렌치 · 투과: 질량 법칙 3 mm",
     {0.04f, 0.04f, 0.05f, 0.05f, 0.05f, 0.07f, 0.09f}, 7850, 200e9f, 0.29f, 2.3f, 6.9e-8f, 1.0f, 0.2f, 0.003f},
    {"plastic", "플라스틱", "흡음: 추정 (pyroomacoustics linoleum_on_concrete 값을 빌림) · 울림: Sterling·Lin 플라스틱 그릇 · 투과: 질량 법칙 4 mm",
     {0.02f, 0.03f, 0.03f, 0.03f, 0.03f, 0.02f, 0.02f}, 1100, 2.5e9f, 0.37f, 39.8f, 1.3e-7f, 0.6f, 0.2f, 0.004f},
    {"rubber", "고무", "흡음: pyroomacoustics linoleum_on_concrete (MIT) · 울림·투과: 추정",
     {0.02f, 0.03f, 0.03f, 0.03f, 0.03f, 0.02f, 0.02f}, 1100, 0.01e9f, 0.49f, 400, 1e-6f, 0.1f, 0.4f, 0.005f},
    {"linoleum", "리놀륨 바닥", "흡음: pyroomacoustics linoleum_on_concrete (MIT) · 울림·투과: 추정",
     {0.02f, 0.03f, 0.03f, 0.03f, 0.03f, 0.02f, 0.02f}, 1200, 0.5e9f, 0.4f, 200, 5e-7f, 0.3f, 0.2f, 0.005f},
    {"carpet", "카펫", "흡음: pyroomacoustics carpet_tufted_9m (MIT) · 울림·투과: 추정",
     {0.08f, 0.08f, 0.30f, 0.60f, 0.75f, 0.80f, 0.80f}, 300, 0.05e9f, 0.3f, 600, 2e-6f, 0.05f, 0.9f, 0.01f},
    {"fabric", "천(커튼)", "흡음: pyroomacoustics curtains_velvet (MIT) · 울림·투과: 추정",
     {0.05f, 0.12f, 0.35f, 0.45f, 0.38f, 0.36f, 0.36f}, 200, 0.02e9f, 0.3f, 800, 2e-6f, 0.02f, 0.8f, 0.002f},
    {"acoustic_panel", "흡음재", "흡음: pyroomacoustics panel_fabric_covered_8pcf (MIT) · 울림·투과: 추정",
     {0.21f, 0.66f, 1.00f, 1.00f, 0.97f, 0.98f, 0.98f}, 100, 0.01e9f, 0.3f, 800, 2e-6f, 0.05f, 0.8f, 0.05f},
    {"grass", "풀밭", "흡음: Resonance Audio GRASS (Apache-2.0) · 울림·투과: 추정",
     {0.15f, 0.25f, 0.40f, 0.55f, 0.60f, 0.60f, 0.60f}, 1200, 0.01e9f, 0.3f, 900, 3e-6f, 0.05f, 1.0f, 1.0f},
    {"dirt", "흙", "흡음·울림·투과: 추정",
     {0.10f, 0.20f, 0.35f, 0.45f, 0.55f, 0.60f, 0.60f}, 1500, 0.05e9f, 0.3f, 700, 2e-6f, 0.2f, 0.9f, 1.0f},
    {"gravel", "자갈", "흡음·울림·투과: 추정",
     {0.25f, 0.60f, 0.65f, 0.70f, 0.75f, 0.80f, 0.80f}, 1700, 0.1e9f, 0.3f, 500, 1e-6f, 0.5f, 1.0f, 1.0f},
    {"snow", "눈", "흡음·울림·투과: 추정",
     {0.45f, 0.75f, 0.90f, 0.95f, 0.95f, 0.95f, 0.95f}, 300, 0.001e9f, 0.3f, 1000, 3e-6f, 0.02f, 0.8f, 1.0f},
    {"water", "물·얼음", "흡음: Resonance Audio WATER_OR_ICE_SURFACE (Apache-2.0) · 울림·투과: 추정",
     {0.008f, 0.008f, 0.013f, 0.015f, 0.020f, 0.025f, 0.050f}, 1000, 2.2e9f, 0.5f, 300, 1e-6f, 0.1f, 0.3f, 1.0f},
};

std::vector<Preset> build() {
  std::vector<Preset> out;
  for (const Row& r : kRows) {
    Acoustic a;
    a.preset = r.name;
    a.absorption = r.absorption;
    a.density = r.density;
    a.young = r.young;
    a.poisson = r.poisson;
    a.damping_alpha = r.alpha;
    a.damping_beta = r.beta;
    a.hardness = r.hardness;
    a.roughness = r.roughness;
    a.thickness = r.thickness;
    a.scattering = std::min(0.9f, 0.05f + 0.6f * r.roughness);
    a.transmission_db = mass_law_db(r.density, r.thickness);
    out.push_back({r.name, r.title, r.source, std::move(a)});
  }
  return out;
}

float clampf(double v, double lo, double hi) { return float(std::clamp(v, lo, hi)); }

bool read_bands(const Json& j, Bands& out, double lo, double hi) {
  if (!j.is_arr() || j.size() != size_t(kBands)) return false;
  Bands b{};
  for (int i = 0; i < kBands; ++i) {
    if (!j[size_t(i)].is_num() || !std::isfinite(j[size_t(i)].as_num())) return false;
    b[size_t(i)] = clampf(j[size_t(i)].as_num(), lo, hi);
  }
  out = b;
  return true;
}

Json bands_json(const Bands& b, double round) {
  Json a = Json::array();
  for (float v : b) a.push(std::round(double(v) * round) / round);
  return a;
}

std::string clip_str(const Json& j) {
  if (!j.is_str()) return {};
  std::string s = j.as_str();
  if (s.size() > 1024) s.resize(1024);
  return s;
}

struct NumField {
  const char* key;
  double lo, hi;
  float Acoustic::*member;
};
const NumField kNums[] = {
    {"scattering", 0, 1, &Acoustic::scattering},       {"density", 1, 30000, &Acoustic::density},
    {"young", 1e3, 1e12, &Acoustic::young},            {"poisson", 0, 0.5, &Acoustic::poisson},
    {"damping_alpha", 0, 10000, &Acoustic::damping_alpha}, {"damping_beta", 0, 1e-3, &Acoustic::damping_beta},
    {"hardness", 0, 1, &Acoustic::hardness},           {"roughness", 0, 1, &Acoustic::roughness},
    {"thickness", 1e-4, 10, &Acoustic::thickness},
};

bool contains(const std::string& s, std::string_view w) { return s.find(w) != std::string::npos; }

}  // namespace

std::span<const Preset> presets() {
  static const std::vector<Preset> list = build();
  return list;
}

const Preset* find_preset(std::string_view name) {
  for (const Preset& p : presets())
    if (p.name == name) return &p;
  return nullptr;
}

Acoustic preset_values(std::string_view name) {
  const Preset* p = find_preset(name);
  return p ? p->values : presets().front().values;
}

Bands mass_law_db(double density, double thickness) {
  Bands b{};
  const double m = std::max(1e-6, density * thickness);
  for (int i = 0; i < kBands; ++i) b[size_t(i)] = clampf(20.0 * std::log10(m * kBandHz[size_t(i)]) - 47.0, 0.0, 80.0);
  return b;
}

Acoustic resolve(const Json& o) {
  Acoustic a = preset_values(o.is_obj() ? o.str("preset", "generic") : "generic");
  if (!o.is_obj()) return a;
  read_bands(o["absorption"], a.absorption, 0, 1);
  const bool own_tl = read_bands(o["transmission_db"], a.transmission_db, 0, 120);
  for (const NumField& f : kNums)
    if (o[f.key].is_num() && std::isfinite(o[f.key].as_num())) a.*(f.member) = clampf(o[f.key].as_num(), f.lo, f.hi);
  // 밀도·두께만 바꾸고 투과를 따로 안 줬으면 질량 법칙으로 다시
  if (!own_tl && (o["density"].is_num() || o["thickness"].is_num())) a.transmission_db = mass_law_db(a.density, a.thickness);
  if (o["impact_clips"].is_arr()) {
    a.impact_clips.clear();
    for (const Json& c : o["impact_clips"].arr()) {
      std::string s = clip_str(c);
      if (!s.empty() && a.impact_clips.size() < 8) a.impact_clips.push_back(std::move(s));
    }
  }
  if (o["scrape_clip"].is_str()) a.scrape_clip = clip_str(o["scrape_clip"]);
  if (o["roll_clip"].is_str()) a.roll_clip = clip_str(o["roll_clip"]);
  return a;
}

Json to_json(const Acoustic& a) {
  Json j = Json::object();
  j.set("preset", a.preset);
  j.set("absorption", bands_json(a.absorption, 1000));
  j.set("scattering", std::round(double(a.scattering) * 1000) / 1000);
  j.set("transmission_db", bands_json(a.transmission_db, 10));
  j.set("density", double(a.density));
  j.set("young", double(a.young));
  j.set("poisson", double(a.poisson));
  j.set("damping_alpha", double(a.damping_alpha));
  j.set("damping_beta", double(a.damping_beta));
  j.set("hardness", double(a.hardness));
  j.set("roughness", double(a.roughness));
  j.set("thickness", double(a.thickness));
  Json clips = Json::array();
  for (const std::string& c : a.impact_clips) clips.push(c);
  j.set("impact_clips", std::move(clips));
  j.set("scrape_clip", a.scrape_clip);
  j.set("roll_clip", a.roll_clip);
  return j;
}

Json sanitize_overrides(const Json& o) {
  Json out = Json::object();
  if (!o.is_obj()) return out;
  if (o["preset"].is_str() && find_preset(o["preset"].as_str())) out.set("preset", o["preset"].as_str());
  Bands b{};
  if (read_bands(o["absorption"], b, 0, 1)) out.set("absorption", bands_json(b, 1e6));
  if (read_bands(o["transmission_db"], b, 0, 120)) out.set("transmission_db", bands_json(b, 1e6));
  for (const NumField& f : kNums)
    if (o[f.key].is_num() && std::isfinite(o[f.key].as_num())) out.set(f.key, std::clamp(o[f.key].as_num(), f.lo, f.hi));
  if (o["impact_clips"].is_arr()) {
    Json clips = Json::array();
    for (const Json& c : o["impact_clips"].arr())
      if (std::string s = clip_str(c); !s.empty() && clips.size() < 8) clips.push(std::move(s));
    out.set("impact_clips", std::move(clips));
  }
  for (const char* k : {"scrape_clip", "roll_clip"})
    if (o[k].is_str()) out.set(k, clip_str(o[k]));
  return out;
}

Json merge_overrides(const Json& base, const Json& patch) {
  Json out = patch.is_obj() && patch.flag("reset", false) ? Json::object() : sanitize_overrides(base);
  const Json clean = sanitize_overrides(patch);
  for (const auto& [k, v] : clean.obj()) out.set(k, v);
  return out;
}

std::string guess_preset(const Material& m) {
  std::string n = m.name;
  for (char& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
  struct Word {
    const char* word;
    const char* preset;
  };
  // 앞에 있는 낱말이 먼저 (plywood가 wood보다, marble이 stone보다 먼저)
  static const Word kWords[] = {
      {"plywood", "plywood"}, {"합판", "plywood"},       {"marble", "marble"},     {"대리석", "marble"},
      {"carpet", "carpet"},   {"카펫", "carpet"},         {"curtain", "fabric"},    {"fabric", "fabric"},
      {"cloth", "fabric"},    {"커튼", "fabric"},                  {"glass", "glass"},
      {"유리", "glass"},      {"concrete", "concrete"},   {"콘크리트", "concrete"}, {"asphalt", "concrete"},
      {"아스팔트", "concrete"}, {"brick", "brick"},       {"벽돌", "brick"},        {"tile", "tile"},
      {"타일", "tile"},       {"ceramic", "ceramic"},     {"porcelain", "ceramic"}, {"도자기", "ceramic"},
      {"plaster", "plaster"}, {"회벽", "plaster"},        {"drywall", "drywall"},   {"gypsum", "drywall"},
      {"석고", "drywall"},    {"wood", "wood"},           {"plank", "wood"},        {"나무", "wood"},
      {"목재", "wood"},       {"metal", "metal"},         {"steel", "metal"},       {"iron", "metal"},
      {"alumin", "metal"},    {"금속", "metal"},          {"철", "metal"},          {"plastic", "plastic"},
      {"플라스틱", "plastic"}, {"rubber", "rubber"},      {"고무", "rubber"},       {"linoleum", "linoleum"},
      {"grass", "grass"},     {"풀", "grass"},            {"잔디", "grass"},        {"gravel", "gravel"},
      {"자갈", "gravel"},     {"dirt", "dirt"},           {"soil", "dirt"},         {"mud", "dirt"},
      {"흙", "dirt"},         {"snow", "snow"},           {"눈밭", "snow"},         {"water", "water"},
                         {"얼음", "water"},        {"rock", "stone"},
      {"stone", "stone"},     {"cobble", "stone"},        {"돌", "stone"},          {"바위", "stone"},
  };
  for (const Word& w : kWords)
    if (contains(n, w.word)) return w.preset;
  if (m.metallic >= 0.5f) return "metal";
  return "generic";
}

const char* overrides_properties() {
  return R"J(
    "preset":{"type":"string","enum":["generic","concrete","brick","plaster","drywall","tile","ceramic","stone","marble","glass","wood","plywood","metal","plastic","rubber","linoleum","carpet","fabric","acoustic_panel","grass","dirt","gravel","snow","water"],"title":"소리 프리셋"},
    "absorption":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":7,"maxItems":7,"title":"흡음 (125 Hz~8 kHz 옥타브 7칸)"},
    "scattering":{"type":"number","minimum":0,"maximum":1,"title":"산란"},
    "transmission_db":{"type":"array","items":{"type":"number","minimum":0,"maximum":120},"minItems":7,"maxItems":7,"title":"투과 손실 dB (옥타브 7칸)"},
    "density":{"type":"number","minimum":1,"maximum":30000,"title":"밀도 (kg/m³)"},
    "young":{"type":"number","minimum":1000,"maximum":1000000000000,"title":"단단함 (영률, Pa)"},
    "poisson":{"type":"number","minimum":0,"maximum":0.5,"title":"푸아송 비"},
    "damping_alpha":{"type":"number","minimum":0,"maximum":10000,"title":"질량 감쇠 (1/s)"},
    "damping_beta":{"type":"number","minimum":0,"maximum":0.001,"title":"강성 감쇠 (s)"},
    "hardness":{"type":"number","minimum":0,"maximum":1,"title":"부딪힘 단단함"},
    "roughness":{"type":"number","minimum":0,"maximum":1,"title":"긁힘 거칠기"},
    "thickness":{"type":"number","minimum":0.0001,"maximum":10,"title":"두께 (m, 투과 계산)"},
    "impact_clips":{"type":"array","items":{"type":"string","maxLength":1024,"x-widget":"file"},"maxItems":8,"title":"부딪힘 녹음 (.wav, 여럿이면 번갈아)"},
    "scrape_clip":{"type":"string","maxLength":1024,"x-widget":"file","title":"긁힘 녹음 (되풀이)"},
    "roll_clip":{"type":"string","maxLength":1024,"x-widget":"file","title":"굴림 녹음 (되풀이)"},
    "reset":{"type":"boolean","title":"바꾼 값 모두 지우고 프리셋으로"})J";
}

const char* overrides_schema() {
  static const std::string s = std::string(R"J({"type":"object","title":"소리","additionalProperties":false,"properties":{)J") +
                                overrides_properties() + "}}";
  return s.c_str();
}

NodeAcoustic of_node(const Scene& sc, NodeId id) {
  NodeAcoustic r;
  r.from = "default";
  const Node* n = sc.get(id);
  if (!n) {
    r.values = preset_values("generic");
    return r;
  }
  const std::string body = n->components["body"].str("sound_material");
  if (!body.empty()) {
    if (find_preset(body)) {
      r.values = preset_values(body);
      r.from = "body";
      return r;
    }
    if (const Material* m = material_store().resolve(body)) {
      r.values = m->acoustic.is_obj() && m->acoustic.size() ? resolve(m->acoustic) : preset_values(guess_preset(*m));
      r.from = "body";
      r.material_id = m->id;
      return r;
    }
  }
  const std::string mat = slot_material(n->components["mesh"], 0);
  if (!mat.empty()) {
    if (const Material* m = material_store().resolve(mat)) {
      r.material_id = m->id;
      if (m->acoustic.is_obj() && m->acoustic.size()) {
        r.values = resolve(m->acoustic);
        r.from = "material";
      } else {
        r.values = preset_values(guess_preset(*m));
        r.from = "guess";
      }
      return r;
    }
  }
  r.values = preset_values("generic");
  return r;
}

}  // namespace prism::editor::acoustics

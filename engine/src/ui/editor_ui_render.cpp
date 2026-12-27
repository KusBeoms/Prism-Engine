// 그리기 패널(C2): 품질 단계(낮음·보통·높음·웹), 그리기 경로·톤매핑·노출·자동 노출 범위·블룸·TAA·FXAA·해·환경광.
// 하늘(간단·물리·HDR 그림, C4a 218)·구름·안개(219)는 접는 묶음으로 따로 보인다.
// 값은 render.info에서 읽고 바꾸는 일은 render.settings / render.quality 명령을 부른다(되돌리기는 명령이 한다).
#include <cstdio>
#include <string>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

void EditorUi::draw_render() {
  const Json info = ed_.run("render.info", Json::object());
  if (!info.is_obj()) return;
  const std::string quality = info.str("quality", "high");
  ImGui::TextUnformatted(tr("품질"));
  for (const char* q : {"low", "medium", "high", "web"}) {
    ImGui::SameLine();
    const bool on = quality == q;
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const std::string label = std::string(q == std::string("low") ? tr("낮음") : q == std::string("medium") ? tr("보통")
                                          : q == std::string("high") ? tr("높음") : tr("웹")) + "##" + q;
    if (ImGui::SmallButton(label.c_str()) && !on) {
      Json a = Json::object();
      a.set("profile", std::string(q));
      run("render.quality", a);
    }
    if (on) ImGui::PopStyleColor();
  }
  help_marker(tr("낮음은 예전 모습(톤매핑 없이)과 반 해상도, 웹은 브라우저에 맞춘 가벼운 단계"));
  char line[160];
  std::snprintf(line, sizeof(line), "%s %d × %d · %s · TAA %s · %s %d", tr("내부 해상도"), int(info.num("width", 0)),
                int(info.num("height", 0)), info.flag("pbr", false) ? "PBR" : tr("예전 모습"),
                info.flag("taa", false) ? tr("켬") : tr("끔"), tr("블룸 단계"), int(info.num("bloom_levels", 0)));
  ImGui::TextColored(kDim, "%s", line);

  // 그리기 방식 (render.mode: 래스터·레이트레이싱·경로 추적)
  if (Json rm = ed_.run("render.mode"); rm.is_obj()) {
    ImGui::TextUnformatted(tr("그리기 방식"));
    static const std::pair<const char*, const char*> kModes[] = {
        {"raster", "래스터"}, {"raytracing", "레이트레이싱"}, {"path_tracing", "경로 추적"}};
    const std::string cur = rm.str("mode", "raster");
    for (auto& [m, label] : kModes) {
      ImGui::SameLine();
      if (ImGui::RadioButton(tr(label), cur == m) && cur != m) {
        Json a = Json::object();
        a.set("mode", std::string(m));
        run("render.mode", a);
      }
    }
    if (rm.str("active") != cur) {
      ImGui::SameLine();
      ImGui::TextColored(kAmber, "%s: %s", tr("지금"), rm.str("active").c_str());
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", rm.str("reason").c_str());
    }
  }

  const auto meta = ed_.meta("render.settings");
  if (!meta) return;
  const Json& props = meta->schema["properties"];
  const Json& cur = info["settings"];
  const Json& eff = info["effective"];
  // 묶음: 하늘(218)·구름·안개(219)는 따로 접는다
  auto section_of = [](const std::string& k) -> int {
    if (k == "sun_size" || k == "moon_size" || k == "night_key" || k == "stars" || k == "star_brightness" || k == "light_pollution" || k == "milky_way" || k == "rainbow" ||
        k == "aurora")
      return 1;  // 밤하늘·무지개·오로라 (자연현상 8단계)
    if (k == "sky_mode" || k.rfind("atmo_", 0) == 0 || k.rfind("sky_image", 0) == 0) return 1;
    if (k == "clouds" || k.rfind("cloud_", 0) == 0) return 2;
    if (k == "fog" || k.rfind("fog_", 0) == 0) return 3;
    if (k == "vignette" || k.rfind("grade_", 0) == 0 || k.rfind("lens_", 0) == 0 || k == "chromatic_aberration" ||
        k == "heat_haze" || k == "camera_shake")
      return 4;  // 색 보정·렌즈 (렌즈·아지랑이·흔들림은 자연현상 9단계)
    if (k == "ssr" || k.rfind("ssr_", 0) == 0 || k.rfind("planar_", 0) == 0 || k == "rt_reflection_bounces" ||
        k == "path_mirror_bounces")
      return 7;
    if (k == "surface_wetness" || k.rfind("puddle", 0) == 0 || k.rfind("rain", 0) == 0 || k == "precip_kind" ||
        k == "snow_cover" || k == "vegetation_wind")
      return 8;
    if (k.rfind("water", 0) == 0 || k == "underwater") return 9;
    if (k == "mode" || k.rfind("rt_", 0) == 0 || k.rfind("path_", 0) == 0) return 6;
    return 0;
  };
  static const char* kSections[] = {"화면·빛", "하늘", "구름", "안개", "색 보정·렌즈", "프로브 GI", "레이트레이싱", "반사", "비·눈·바람", "물"};
  const Json& sky = info["sky"];
  for (int sec = 0; sec < 10; ++sec) {
    const ImGuiTreeNodeFlags open = sec <= 1 ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    if (!ImGui::CollapsingHeader(tr(kSections[sec]), open)) continue;
    if (sec == 1) {
      std::snprintf(line, sizeof(line), "%s: %s · %s %s · LUT %.2f ms", tr("그린 하늘"), sky.str("mode", "simple").c_str(),
                    tr("직사광"), sky.str("direct", "sun") == "moon" ? tr("달") : tr("해"), sky.num("atmosphere_ms", 0));
      ImGui::TextColored(kDim, "%s", line);
      if (sky.has("image_error")) ImGui::TextColored(kRed, "%s: %s", tr("하늘 그림"), sky.str("image_error").c_str());
    }
    if (sec == 3 && sky.flag("aerial", false)) ImGui::TextColored(kDim, "%s", tr("공기 원근이 먼 곳을 하늘빛으로 바래게 한다"));
    if (sec == 4) {
      // 후처리 구역 (221): 카메라가 들어간 구역이 장면 값을 바꾼다
      const Json& post = info["post"];
      const Json& active = post["active"];
      if (active.is_arr() && active.size() > 0) {
        for (const Json& a : active.arr()) {
          std::snprintf(line, sizeof(line), "%s: %s (%.0f%%)", tr("먹는 구역"), a.str("name").c_str(), a.num("weight", 0) * 100);
          ImGui::TextColored(kAmber, "%s", line);
        }
      } else {
        std::snprintf(line, sizeof(line), "%s %d · %s", tr("후처리 구역"), int(post.num("volumes", 0)),
                      tr("카메라가 들어간 구역이 없어 아래 장면 값을 쓴다"));
        ImGui::TextColored(kDim, "%s", line);
      }
      if (ImGui::SmallButton(tr("후처리 구역 만들기"))) {
        Json a = Json::object();
        a.set("shape", "post_volume");
        run("scene.create", a);
      }
    }
    if (sec == 6) {
      // 레이트레이싱 (C6): 하드웨어 광선 질의가 되면 그것으로, 아니면 소프트웨어 BVH
      const Json& rt = info["rt"];
      if (rt.flag("active", false)) {
        std::snprintf(line, sizeof(line), "%s %d · %s %d · %s %d · %.1f MB · %.2f ms", tr("삼각형"),
                      int(rt.num("triangles", 0)), tr("인스턴스"), int(rt.num("instances", 0)), tr("메시"),
                      int(rt.num("meshes", 0)), rt.num("bytes", 0) / 1048576.0, rt.num("build_ms", 0));
        ImGui::TextColored(kDim, "%s", line);
        ImGui::TextColored(kDim, "%s", tr(rt.flag("hardware", false)             ? "하드웨어 광선 추적"
                                          : rt.flag("hardware_supported", false) ? "소프트웨어 광선 추적 (하드웨어를 껐다)"
                                                                                 : "소프트웨어 광선 추적 (장치가 하드웨어를 받지 않는다)"));
        if (rt.flag("path_trace", false)) {
          std::snprintf(line, sizeof(line), "%s %d", tr("경로 추적 표본"), int(rt.num("path_samples", 0)));
          ImGui::TextColored(kAmber, "%s", line);
        }
      } else {
        ImGui::TextColored(kDim, "%s", tr("꺼짐 (PBR 경로와 품질 high·medium에서 켤 수 있다)"));
      }
      help_marker(tr("그림자·반사·가림·프로브 GI를 광선으로 계산한다. 하드웨어 광선 추적이 없는 맥(MoltenVK)·웹에서도 같은 셰이더로 돈다"));
    }
    if (sec == 7) {
      // 반사 (자연현상 4R): 화면 반사, 판 거울 평면 반사, 레이트레이싱·경로 추적 거울 겹
      const Json& rf = info["reflections"];
      std::snprintf(line, sizeof(line), "%s %s · %s %d", tr("화면 반사"), rf.flag("ssr", false) ? tr("켬") : tr("끔"),
                    tr("판 거울"), int(rf.num("mirrors", 0)));
      ImGui::TextColored(kDim, "%s", line);
      if (rf.has("planar_mirror")) {
        std::snprintf(line, sizeof(line), "%s #%d · %dx%d", tr("평면 반사로 그린 거울"), int(rf.num("planar_mirror", 0)),
                      int(rf.num("planar_width", 0)), int(rf.num("planar_height", 0)));
        ImGui::TextColored(kAmber, "%s", line);
      }
      if (ImGui::SmallButton(tr("거울 만들기"))) {
        // 서 있는 판 거울 (노드 +Y가 비추는 쪽이라 X로 90도 세운다)
        run("scene.create", Json::parse(kMirrorCreate));
      }
      ImGui::SameLine();
      help_marker(tr("메시의 거울을 켜면 매끈한 금속으로 비춘다. 판 거울은 래스터에서도 가장 크게 보이는 하나가 장면을 다시 그려 비춘다. "
                     "레이트레이싱은 마주 본 거울을 반사 이어 가기 수만큼 겹겹이 비추고, 비칠 때마다 반사율과 거울 색이 곱해진다"));
    }
    if (sec == 8) {
      // 비·젖음·번개 (자연현상 5단계): 날씨를 켜면 날씨 값이 손 값보다 크면 그것을 쓴다
      std::snprintf(line, sizeof(line), "%s %d · %s %.2f", tr("빗줄기"), int(sky.num("precip_drops", 0)), tr("번개"),
                    sky.num("lightning", 0));
      ImGui::TextColored(kDim, "%s", line);
      help_marker(tr("젖은 면은 어둡고 매끈해지고, 평평한 위 면에는 웅덩이가 고여 비춘다. 비가 오면 웅덩이에 물결이 진다. "
                     "날씨(weather.*)를 켜면 비·눈이 젖음과 웅덩이를 쌓고, 뇌우는 번개를 친다"));
    }
    if (sec == 5) {
      // 프로브 GI (186): 볼륨 상자 안 표면은 구운 조도(가림·튕긴 빛)를 하늘 환경광 대신 쓴다
      const Json& pr = info["probes"];
      const Json& act = pr["active"];
      if (act.is_obj()) {
        std::snprintf(line, sizeof(line), "%s: %s · %s %d", tr("프로브 볼륨"), act.str("name").c_str(), tr("프로브"),
                      int(act.num("probes", 0)));
        ImGui::TextUnformatted(line);
        const int total = int(pr.num("total", 0)), baked = int(pr.num("baked", 0));
        if (total > 0 && baked < total) {
          std::snprintf(line, sizeof(line), "%s %d / %d", tr("굽는 중"), baked, total);
          ImGui::TextColored(kAmber, "%s", line);
        } else if (pr.flag("ready", false)) {
          std::snprintf(line, sizeof(line), "%s · %.0f ms", tr("구움"), pr.num("bake_ms", 0));
          ImGui::TextColored(kDim, "%s", line);
        } else {
          ImGui::TextColored(kDim, "%s", tr("PBR 그리기에서만 굽는다"));
        }
        if (ImGui::SmallButton(tr("다시 굽기"))) run("probe.bake", Json::object());
        ImGui::SameLine();
        help_marker(tr("장면을 고친 뒤 눌러 튕긴 빛·가림을 맞춘다. 볼륨 값·위치를 바꾸면 저절로 다시 굽는다"));
        if (pr.num("volumes", 0) > 1) ImGui::TextColored(kDim, "%s", tr("켜진 볼륨이 여럿이면 첫째만 쓴다"));
      } else {
        ImGui::TextColored(kDim, "%s", tr("프로브 볼륨이 없어 하늘 환경광만 쓴다"));
      }
      if (ImGui::SmallButton(tr("프로브 볼륨 만들기"))) {
        Json a = Json::object();
        a.set("shape", "probe_volume");
        run("scene.create", a);
      }
    }
    const std::string table = std::string("##render") + std::to_string(sec);
    if (!ImGui::BeginTable(table.c_str(), 2, ImGuiTableFlags_SizingStretchProp)) continue;
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 170.0f);
    ImGui::TableSetupColumn("value");
    for (auto& [k, ps] : members(props)) {
      if (k == "reset" || section_of(k) != sec) continue;
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
      ImGui::TableNextColumn();
      Json v = cur[k];
      if (schema_field(k.c_str(), ps, v).changed) {
        Json a = Json::object();
        a.set(k, v);
        run("render.settings", a);
      }
      // 품질 단계 때문에 실제 값이 다르면 알린다
      if (!(eff[k] == cur[k])) {
        ImGui::SameLine();
        ImGui::TextColored(kAmber, "%s", tr("품질 단계가 바꿈"));
      }
    }
    ImGui::EndTable();
  }
  if (ImGui::SmallButton(tr("모두 기본값"))) {
    Json a = Json::object();
    a.set("reset", true);
    run("render.settings", a);
  }
  draw_environment();
}

}  // namespace prism::ui

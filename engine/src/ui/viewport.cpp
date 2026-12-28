#include "prism/ui/viewport.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "prism/editor/expr.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/sockets.hpp"
#include "prism/editor/state.hpp"
#include "prism/kernel/commands.hpp"
#include "prism/world/origin.hpp"

namespace prism::ui {
namespace {

// 테두리만 있는 네모. ImGui 1.92.8에서 thickness와 flags 인자 자리가 바뀌었다.
void outline_rect(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float thickness) {
#if IMGUI_VERSION_NUM >= 19280
  dl->AddRect(a, b, col, 0.0f, thickness);
#else
  dl->AddRect(a, b, col, 0.0f, 0, thickness);
#endif
}

using editor::Hit;
using editor::Node;
using editor::node_world;
using editor::node_world_bounds;

constexpr const char* kPlugin = "prism.viewport";
constexpr float kDragPx = 4.0f;
constexpr float kGizmoPx = 90.0f;
constexpr float kSnapPx = 12.0f;

const ImU32 kAxisColor[3] = {IM_COL32(235, 75, 75, 255), IM_COL32(110, 205, 70, 255), IM_COL32(70, 130, 245, 255)};
const ImU32 kHot = IM_COL32(255, 220, 60, 255);
const ImU32 kSelected = IM_COL32(255, 150, 40, 255);
const ImU32 kActive = IM_COL32(255, 205, 120, 255);
const ImU32 kHover = IM_COL32(120, 200, 255, 220);
const ImU32 kWhite = IM_COL32(240, 240, 240, 255);
const ImU32 kShadow = IM_COL32(0, 0, 0, 170);

float dist2(ImVec2 a, ImVec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }

// 점과 선분 사이 거리(픽셀)
float seg_dist(ImVec2 p, ImVec2 a, ImVec2 b) {
  const float vx = b.x - a.x, vy = b.y - a.y;
  const float len2 = vx * vx + vy * vy;
  float t = len2 > 0 ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / len2 : 0.0f;
  t = std::clamp(t, 0.0f, 1.0f);
  const ImVec2 c{a.x + vx * t, a.y + vy * t};
  return std::sqrt(dist2(p, c));
}

Json vec_json(DVec3 v) {
  Json a = Json::array();
  a.push(v.x);
  a.push(v.y);
  a.push(v.z);
  return a;
}

std::string fmt(const char* f, double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, f, v);
  return buf;
}

void text_shadowed(ImDrawList* dl, ImVec2 p, ImU32 color, const std::string& s) {
  dl->AddText({p.x + 1, p.y + 1}, kShadow, s.c_str());
  dl->AddText(p, color, s.c_str());
}

// 축 회전 행렬 (라디안)
xf::M3 axis_rotation(DVec3 axis, double rad) { return xf::rot_axis(xf::normalize(axis), rad); }

// (0,1,0)을 n으로 돌리는 회전
xf::M3 align_up(DVec3 n) {
  n = xf::normalize(n);
  const DVec3 up{0, 1, 0};
  const double c = xf::dot(up, n);
  if (c > 0.999999) return {};
  if (c < -0.999999) return xf::rot_x(xf::kPiD);
  return axis_rotation(xf::cross(up, n), std::acos(std::clamp(c, -1.0, 1.0)));
}

}  // namespace

// ---------------- 명령 ----------------

struct Viewport::Cmd {
  Viewport* vp;
  std::function<Json(const Json&, std::string*)> fn;
};

namespace {
int32_t viewport_cmd(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* c = static_cast<Viewport::Cmd*>(user);
  const std::string text = args && *args ? args : "{}";
  Json a = Json::valid(text) ? Json::parse(text) : Json::object();
  if (!a.is_obj()) a = Json::object();
  std::string error;
  Json r = c->fn(a, &error);
  if (!error.empty()) {
    detail::command_error(ctx, error.c_str());
    return 1;
  }
  detail::command_result(ctx, r.stringify().c_str());
  return 0;
}
}  // namespace

Viewport::Viewport(editor::Editor& editor, ViewCamera& camera) : ed_(editor), camera_(camera) {
  register_commands();
  // 책갈피는 설정 파일에 남는다
  const Json& saved = ed_.settings()["view_bookmarks"];
  if (saved.is_obj())
    for (auto& [k, v] : saved.obj()) {
      const int slot = std::atoi(k.c_str());
      if (slot < 1 || slot > 9 || !v.is_obj()) continue;
      ViewCamera c;
      c.yaw = v.num("yaw", c.yaw);
      c.pitch = v.num("pitch", c.pitch);
      c.distance = v.num("distance", c.distance);
      c.fov_deg = float(v.num("fov", c.fov_deg));
      c.ortho = v.flag("ortho", false);
      const Json& t = v["target"];
      if (t.is_arr() && t.size() == 3) c.target = {t[0].as_num(), t[1].as_num(), t[2].as_num()};
      bookmarks_[slot] = c;
    }
}

Viewport::~Viewport() {
  if (editing_) end_edit(true);
  ed_.kernel().commands().remove_plugin(kPlugin);
}

void Viewport::register_commands() {
  auto add = [this](const char* name, const char* desc, const char* schema, std::function<Json(const Json&, std::string*)> fn) {
    commands_.push_back(std::make_unique<Cmd>(Cmd{this, std::move(fn)}));
    ed_.kernel().commands().add({name, desc, schema, viewport_cmd, commands_.back().get()}, kPlugin);
  };
  add("view.frame", "고른 것(없으면 씬 전체)이 화면에 꽉 차게 카메라를 옮긴다",
      R"J({"type":"object","title":"고른 것 보기","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        xf::Box box = ed_.city_selected() ? city_bounds() : selection_bounds();
        if (box.empty())
          for (auto& [id, n] : ed_.scene().nodes())
            if (auto b = node_world_bounds(ed_.scene(), id); !b.empty()) {
              box.add(b.lo);
              box.add(b.hi);
            }
        if (box.empty()) box = city_bounds();  // 노드가 없으면 도시
        if (box.empty()) return Json(nullptr);
        camera_.frame(box, view_);
        Json r = Json::object();
        r.set("target", vec_json(camera_.target));
        r.set("distance", camera_.distance);
        return r;
      });
  add("view.top", "위에서 본 평면도(직교)와 원근 보기를 바꾼다",
      R"J({"type":"object","title":"평면도","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"on":{"type":"boolean","title":"평면도 켜기"}}})J",
      [this](const Json& a, std::string*) {
        camera_.ortho = a.flag("on", !camera_.ortho);
        Json r = Json::object();
        r.set("ortho", camera_.ortho);
        return r;
      });
  add("view.isolate", "고른 것만 보이고 나머지(도시 포함)를 숨긴다. 다시 부르면 모두 보인다",
      R"J({"type":"object","title":"고른 것만 보기","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"on":{"type":"boolean","title":"켜기"}}})J",
      [this](const Json& a, std::string* error) {
        const bool on = a.flag("on", isolated_.empty());
        isolated_.clear();
        if (on) {
          isolated_ = selected_subtrees();
          if (isolated_.empty()) *error = "고른 것이 없음";
        }
        Json r = Json::object();
        r.set("isolated", double(isolated_.size()));
        return r;
      });
  add("view.goto",
      "카메라를 그 자리로 옮긴다. position은 에디터 좌표, world는 월드 좌표, cell은 셀 번호 [cx, cz] (셀 가운데로)",
      R"J({"type":"object","title":"좌표로 가기","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"에디터 좌표"},
                        "world":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"월드 좌표"},
                        "cell":{"type":"array","items":{"type":"integer"},"minItems":2,"maxItems":2,"title":"셀 번호"}}})J",
      [this](const Json& a, std::string* error) {
        auto vec = [](const Json& j) { return DVec3{j[0].as_num(), j[1].as_num(), j[2].as_num()}; };
        if (a["position"].is_arr()) camera_.target = vec(a["position"]);
        else if (a["world"].is_arr()) camera_.target = vec(a["world"]) - world_origin;
        else if (a["cell"].is_arr()) {
          const DVec3 w = from_cell({int64_t(a["cell"][0].as_num()), int64_t(a["cell"][1].as_num()), kCellSize * 0.5, kCellSize * 0.5});
          camera_.target = w - world_origin;
          camera_.distance = std::max(camera_.distance, 300.0);
        } else {
          *error = "position, world, cell 중 하나가 필요";
          return Json(nullptr);
        }
        Json r = Json::object();
        r.set("target", vec_json(camera_.target));
        return r;
      });
  add("view.bookmark", "카메라 자리 책갈피(1~9): save는 지금 자리를 남기고, go는 그 자리로 간다. Ctrl+숫자 남기기, 숫자 가기",
      R"J({"type":"object","title":"카메라 책갈피","x-history":false,"x-group":"view","additionalProperties":false,"required":["slot"],
          "properties":{"slot":{"type":"integer","minimum":1,"maximum":9,"title":"번호"},
                        "action":{"type":"string","enum":["save","go"],"default":"go","title":"할 일"}}})J",
      [this](const Json& a, std::string* error) {
        const int slot = int(a.num("slot", 1));
        if (a.str("action", "go") == "save") save_bookmark(slot);
        else if (!go_bookmark(slot)) *error = std::to_string(slot) + "번 책갈피가 없음";
        Json r = Json::object();
        r.set("slot", double(slot));
        return r;
      });
  add("view.screenshot",
      "지금 카메라 그림을 정한 크기로 PNG에 남긴다 (웹은 내려받기). samples를 늘리면 프레임을 쌓아 경로 추적 잡음이 준다. MCP로 부르면 그림이 써질 때까지 기다려 그림(image)으로 돌려준다",
      R"J({"type":"object","title":"화면 저장","x-readonly":true,"x-group":"view","additionalProperties":false,
          "x-follow":{"command":"view.screenshot.get","args":{"path":"path"},"until":"ready","frames":240},
          "properties":{"width":{"type":"integer","minimum":16,"maximum":8192,"default":1920,"title":"가로(픽셀)"},
                        "height":{"type":"integer","minimum":16,"maximum":8192,"default":1080,"title":"세로(픽셀)"},
                        "samples":{"type":"integer","minimum":1,"maximum":4096,"default":1,"title":"표본 수 (같은 카메라로 쌓을 프레임: 경로 추적·TAA·픽셀 GI)"},
                        "path":{"type":"string","maxLength":500,"title":"파일 이름"}}})J",
      [this](const Json& a, std::string* error) {
        if (!screenshot) {
          *error = "이 판은 화면 저장을 못 함";
          return Json(nullptr);
        }
        const int w = int(a.num("width", 1920)), h = int(a.num("height", 1080));
        std::string path = a.str("path");
        if (path.empty()) {
          static int counter = 0;
          path = "prism_shot_" + std::to_string(++counter) + "_" + std::to_string(w) + "x" + std::to_string(h) + ".png";
        }
        const int samples = int(a.num("samples", 1));
        if (!screenshot(w, h, samples, path, error)) return Json(nullptr);
        if (std::find(shots_.begin(), shots_.end(), path) == shots_.end()) shots_.push_back(path);
        if (shots_.size() > 64) shots_.erase(shots_.begin());
        Json r = Json::object();
        r.set("path", path);
        return r;
      });
  add("view.screenshot.get",
      "view.screenshot으로 남긴 그림을 PNG로 돌려준다 (AI가 화면을 본다). 그림은 다음 프레임에 써지므로 ready가 거짓이면 조금 뒤 다시 부른다. "
      "path가 없으면 마지막 그림. 이 3D 뷰가 남긴 그림만 읽는다",
      R"J({"type":"object","title":"화면 그림 받기","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"path":{"type":"string","maxLength":500,"title":"파일 이름"}}})J",
      [this](const Json& a, std::string* error) {
        const std::string path = a.str("path", shots_.empty() ? std::string() : shots_.back());
        if (path.empty() || std::find(shots_.begin(), shots_.end(), path) == shots_.end()) {
          *error = path.empty() ? "아직 view.screenshot으로 남긴 그림이 없음" : "이 3D 뷰가 남긴 그림이 아님: " + path;
          return Json(nullptr);
        }
        Json r = Json::object();
        r.set("path", path);
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) {
          r.set("ready", false);
          return r;
        }
        std::string bytes;
        char buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) bytes.append(buf, n);
        std::fclose(f);
        r.set("ready", true);
        r.set("bytes", double(bytes.size()));
        r.set("mimeType", "image/png");
        r.set("data", editor::base64_encode(bytes));
        return r;
      });
  add("view.cull",
      "컬링 (시야 밖·가려진 것을 그리지 않기): enabled 켜고 끄기, occlusion 가림 컬링, show 빼지 않고 색으로 보기 "
      "(빨강 시야 밖, 파랑 가려짐), freeze 지금 카메라로 컬링을 얼리기(카메라를 옮겨 뺀 것을 본다). 지난 프레임에 시험한 수·뺀 수를 준다",
      R"J({"type":"object","title":"컬링","x-history":false,"x-group":"view","additionalProperties":false,
          "properties":{"enabled":{"type":"boolean","title":"컬링 켜기"},
                        "occlusion":{"type":"boolean","title":"가림 컬링"},
                        "show":{"type":"boolean","title":"뺀 것을 색으로 보기"},
                        "freeze":{"type":"boolean","title":"컬링 카메라 얼리기"}}})J",
      [this](const Json& a, std::string* error) {
        Json set = Json::object();
        if (a["enabled"].is_bool()) set.set("culling", a["enabled"].as_bool());
        if (a["occlusion"].is_bool()) set.set("culling_occlusion", a["occlusion"].as_bool());
        if (a["show"].is_bool()) set.set("culling_show", a["show"].as_bool());
        if (set.size()) ed_.run("settings.set", set, "editor", error);
        if (a["freeze"].is_bool()) set_cull_frozen(a["freeze"].as_bool());
        const auto& st = ed_.settings();
        const auto& v = ed_.view();
        Json r = Json::object();
        r.set("enabled", st.flag("culling", true));
        r.set("occlusion", st.flag("culling_occlusion", true));
        r.set("show", st.flag("culling_show", false));
        r.set("frozen", cull_frozen_.has_value());
        r.set("tested", double(v.cull_tested));
        r.set("frustum", double(v.cull_frustum));
        r.set("occluded", double(v.cull_occluded));
        r.set("occluders", double(v.cull_occluders));
        return r;
      });
  add("perf.flythrough.start",
      "비행 기록: 카메라가 길을 따라 seconds초 동안 날며 프레임 시간과 GPU 메모리를 잰다. path는 bookmarks(책갈피 번호 순, "
      "두 개 이상), orbit(지금 목표 둘레 한 바퀴), points(점 목록: [x,y,z] 또는 {target,yaw,pitch,distance}). "
      "끝나면 알림과 perf.flythrough.result로 평균·95%·최대 ms, 예산 넘은 프레임, 메모리 최대를 준다",
      R"J({"type":"object","title":"비행 기록 시작","x-history":false,"x-group":"view","additionalProperties":false,
          "properties":{"path":{"type":"string","enum":["bookmarks","orbit","points"],"title":"길 (기본: 책갈피가 둘 이상이면 책갈피, 아니면 한 바퀴)"},
                        "seconds":{"type":"number","minimum":1,"maximum":3600,"default":20,"title":"걸리는 시간(초)"},
                        "points":{"type":"array","maxItems":1000,"title":"점 (path가 points일 때)","items":{"type":["array","object"]}},
                        "restore":{"type":"boolean","default":true,"title":"끝나면 카메라를 처음 자리로"}}})J",
      [this](const Json& a, std::string* error) {
        *error = start_flythrough(a);
        if (!error->empty()) return Json(nullptr);
        Json r = Json::object();
        r.set("path", fly_.path);
        r.set("keys", double(fly_.keys.size()));
        r.set("seconds", fly_.seconds);
        return r;
      });
  add("perf.flythrough.stop", "도는 비행 기록을 멈추고 거기까지 잰 것을 결과로 남긴다",
      R"J({"type":"object","title":"비행 기록 멈춤","x-history":false,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string* error) {
        if (!fly_.active) {
          *error = "도는 비행 기록이 없음";
          return Json(nullptr);
        }
        stop_flythrough(false);
        return fly_result_;
      });
  add("perf.flythrough.result", "비행 기록: 도는 중인지와 진행, 마지막 결과 (프레임 시간 평균·95%·최대, 메모리, 가장 느린 자리, 표본)",
      R"J({"type":"object","title":"비행 기록 결과","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        Json r = Json::object();
        r.set("running", fly_.active);
        r.set("progress", fly_progress());
        r.set("result", fly_result_);
        return r;
      });
  // 사람만 쓰는 도구 (마우스로 이어진다)
  add("view.grab", "고른 것을 마우스로 옮긴다 (X·Y·Z 축 잠금, 숫자 입력, 클릭·Enter 확정, Esc·오른쪽 클릭 취소)",
      R"J({"type":"object","title":"옮기기 (G)","x-history":false,"x-human-only":true,"x-group":"transform","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) { start_modal(Modal::Grab); return Json(nullptr); });
  add("view.rotate", "고른 것을 마우스로 돌린다 (X·Y·Z 축 잠금, 각도 입력)",
      R"J({"type":"object","title":"돌리기 (R)","x-history":false,"x-human-only":true,"x-group":"transform","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) { start_modal(Modal::Rotate); return Json(nullptr); });
  add("view.scale", "고른 것을 마우스로 키운다 (X·Y·Z 축 잠금, 배율 입력)",
      R"J({"type":"object","title":"크기 (S)","x-history":false,"x-human-only":true,"x-group":"transform","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) { start_modal(Modal::Scale); return Json(nullptr); });
  add("view.measure", "두 점 사이 거리 재기 도구를 켜고 끈다 (점·표면에 붙음)",
      R"J({"type":"object","title":"거리 재기","x-history":false,"x-human-only":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        tool_ = tool_ == Tool::Measure ? Tool::Select : Tool::Measure;
        measure_.clear();
        return Json(nullptr);
      });
  add("view.pivot.pick", "다른 물체나 자기 꼭짓점을 클릭해 고른 것의 피벗을 그 점으로 옮긴다",
      R"J({"type":"object","title":"피벗을 꼭짓점으로","x-history":false,"x-human-only":true,"x-group":"transform","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string* error) {
        if (ed_.selection().empty()) *error = "고른 것이 없음";
        else tool_ = Tool::PivotPick;
        return Json(nullptr);
      });
  for (auto [name, part, desc] : {std::tuple{"view.reset.position", "position", "고른 것의 위치를 0으로"},
                                  std::tuple{"view.reset.rotation", "rotation", "고른 것의 회전을 0으로"},
                                  std::tuple{"view.reset.scale", "scale", "고른 것의 크기를 1로"}}) {
    const std::string p = part;
    add(name, desc,
        R"J({"type":"object","title":"기본값으로","x-history":false,"x-group":"transform","additionalProperties":false,"properties":{}})J",
        [this, p](const Json&, std::string* error) {
          Json a = Json::object();
          Json parts = Json::array();
          parts.push(p);
          a.set("parts", std::move(parts));
          return ed_.run("transform.reset", a, "editor", error);
        });
  }
  add("view.elements", "고른 메시의 요소 편집(점·선·면 고르고 옮기기)을 켜고 끈다. mode가 없으면 켜고 끄기를 바꾼다",
      R"J({"type":"object","title":"요소 편집","x-history":false,"x-group":"view","additionalProperties":false,
          "properties":{"mode":{"type":"string","enum":["off","vertex","edge","face"],"title":"요소 (끄기·점·선·면)"}}})J",
      [this](const Json& a, std::string* error) {
        const std::string m = a.str("mode", elem_mode_ == ElemMode::Off ? "vertex" : "off");
        const ElemMode mode = m == "vertex" ? ElemMode::Vertex : m == "edge" ? ElemMode::Edge : m == "face" ? ElemMode::Face : ElemMode::Off;
        *error = set_elem_mode(mode);
        Json r = Json::object();
        r.set("mode", m);
        r.set("id", double(elem_node_));
        return r;
      });
  add("view.elements.selection",
      "요소 편집에서 지금 고른 점·선·면: mode(off·vertex·edge·face), id(메시 노드), elements(mesh.edit.elements 번호), center(가운데, 월드 m)",
      R"J({"type":"object","title":"고른 요소","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        Json r = Json::object();
        const bool on = elem_mode_ != ElemMode::Off && elem_sync();
        r.set("mode", !on ? "off" : elem_mode_ == ElemMode::Vertex ? "vertex" : elem_mode_ == ElemMode::Edge ? "edge" : "face");
        r.set("id", on ? double(elem_node_) : 0.0);
        Json els = Json::array();
        if (on)
          for (uint32_t e : elem_sel_) els.push(double(e));
        r.set("count", double(els.arr().size()));
        r.set("elements", std::move(els));
        if (on && !elem_sel_.empty()) {
          const DVec3 c = elem_center();
          Json v = Json::array();
          v.push(c.x);
          v.push(c.y);
          v.push(c.z);
          r.set("center", std::move(v));
        }
        return r;
      });
  add("view.elements.select",
      "요소 편집에서 점·선·면을 고른다 (사람이 3D 뷰에서 누르는 것과 같다). 요소 편집이 켜져 있어야 한다(view.elements). "
      "elements는 mesh.edit.elements 번호, mode는 replace(바꾸기)·add(더하기)·remove(빼기)",
      R"J({"type":"object","title":"요소 고르기","x-history":false,"x-group":"view","additionalProperties":false,"required":["elements"],
          "properties":{"elements":{"type":"array","items":{"type":"integer","minimum":0},"title":"요소 번호"},
                        "mode":{"type":"string","enum":["replace","add","remove"],"default":"replace","title":"고르는 법"}}})J",
      [this](const Json& a, std::string* error) {
        if (elem_mode_ == ElemMode::Off || !elem_sync()) {
          *error = "요소 편집이 꺼져 있음. view.elements로 먼저 켬";
          return Json(nullptr);
        }
        const auto& t = elem_->topo;
        const size_t count = elem_mode_ == ElemMode::Vertex ? t.verts.size() : elem_mode_ == ElemMode::Edge ? t.edges.size() : t.faces.size();
        std::vector<uint32_t> ids;
        for (const Json& x : a["elements"].arr()) {
          const double v = x.as_num();
          if (v < 0 || v >= double(count)) {
            *error = "없는 요소 번호: " + std::to_string(int64_t(v)) + " (0~" + std::to_string(count ? count - 1 : 0) + ")";
            return Json(nullptr);
          }
          ids.push_back(uint32_t(v));
        }
        const std::string m = a.str("mode", "replace");
        if (m == "replace") elem_sel_.clear();
        for (uint32_t e : ids) {
          if (m == "remove") elem_sel_.erase(e);
          else elem_sel_.insert(e);
        }
        Json r = Json::object();
        r.set("count", double(elem_sel_.size()));
        return r;
      });
  add("view.city", "3D 뷰의 도시 편집 도구를 고른다 (도로 긋기·구역 칠하기·필지 나누기·건물 고르기·도로에 붙이기·지형 붓과 길 깎기·도로 고치기). "
      "road나 building(번호)을 주면 그것을 고르고 맞는 도구를 켠다. 아무것도 안 주면 지금 도구와 고른 것을 알려 준다",
      R"J({"type":"object","title":"도시 도구","x-history":false,"x-group":"view","additionalProperties":false,
          "properties":{"tool":{"type":"string","enum":["off","road","paint","parcels","building","snap","terrain","road_edit"],"title":"도구"},
            "road":{"type":"string","title":"고를 도로"},"building":{"type":"string","title":"고를 건물"}}})J",
      [this](const Json& a, std::string* error) {
        const std::string want_road = a.str("road"), want_building = a.str("building");
        if (!want_road.empty() && city_road_points(want_road).empty()) {
          *error = "없는 도로: " + want_road;
          return Json(nullptr);
        }
        if (!want_building.empty() && !ed_.city_model().building(want_building)) {
          *error = "없는 건물: " + want_building;
          return Json(nullptr);
        }
        if (a["tool"].is_str()) set_city_tool(city_tool_from(a.str("tool")));
        if (!want_road.empty()) {
          if (city_tool_ != CityTool::RoadEdit) set_city_tool(CityTool::RoadEdit);
          city_road_pick_ = want_road;
          city_road_point_ = -1;
        } else if (!want_building.empty()) {
          if (city_tool_ != CityTool::Building) set_city_tool(CityTool::Building);
          city_pick_ = want_building;
        }
        Json r = Json::object();
        r.set("tool", city_tool_name(city_tool_));
        r.set("draft", double(city_pts_.size()));
        if (!city_pick_.empty()) r.set("building", city_pick_);
        if (!city_road_pick_.empty()) r.set("road", city_road_pick_);
        if (city_road_point_ >= 0) r.set("road_point", double(city_road_point_));
        return r;
      });
  add("view.gizmo", "3D 뷰 기즈모를 고른다 (이동·회전·크기). mode가 없으면 지금 기즈모를 알려 준다",
      R"J({"type":"object","title":"기즈모","x-history":false,"x-group":"view","additionalProperties":false,
          "properties":{"mode":{"type":"string","enum":["move","rotate","scale"],"title":"기즈모 (이동·회전·크기)"}}})J",
      [this](const Json& a, std::string*) {
        const std::string m = a.str("mode");
        if (m == "move") gizmo_mode_ = GizmoMode::Move;
        else if (m == "rotate") gizmo_mode_ = GizmoMode::Rotate;
        else if (m == "scale") gizmo_mode_ = GizmoMode::Scale;
        Json r = Json::object();
        r.set("mode", gizmo_mode_ == GizmoMode::Move ? "move" : gizmo_mode_ == GizmoMode::Rotate ? "rotate" : "scale");
        return r;
      });
  add("view.state", "3D 뷰 도구 상태 한 번에: 기즈모, 도구(고르기·재기·피벗), 평면도, 고른 것만 보기, 요소 편집, 도시 도구, 카메라 자리(월드·셀), 오른쪽 클릭 메뉴를 연 횟수(menu), 마지막으로 쓴 스크롤 장치(pointer: unknown·mouse·trackpad, 값으로 짐작한 것)",
      R"J({"type":"object","title":"3D 뷰 상태","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        Json r = Json::object();
        r.set("gizmo", gizmo_mode_ == GizmoMode::Move ? "move" : gizmo_mode_ == GizmoMode::Rotate ? "rotate" : "scale");
        r.set("tool", tool_ == Tool::Measure ? "measure" : tool_ == Tool::PivotPick ? "pivot" : "select");
        r.set("ortho", camera_.ortho);
        r.set("isolated", !isolated_.empty());
        r.set("elements", elem_mode_ == ElemMode::Vertex ? "vertex" : elem_mode_ == ElemMode::Edge ? "edge"
                          : elem_mode_ == ElemMode::Face ? "face" : "off");
        r.set("city", city_tool_name(city_tool_));
        const DVec3 w = camera_.target + world_origin;
        const CellPos c = to_cell(w.x, w.z);
        r.set("cell", cell_key(c.cx, c.cz));
        r.set("world", vec_json(w));
        r.set("menu", double(menu_seq_));
        const PointerKind pk = scroll_kind_.kind();
        r.set("pointer", pk == PointerKind::Mouse ? "mouse" : pk == PointerKind::Trackpad ? "trackpad" : "unknown");
        return r;
      });
  ed_.set_default_keys("view.elements", {"Tab"});
  ed_.set_default_keys("view.frame", {"F"});
  ed_.set_default_keys("view.top", {"T"});
  ed_.set_default_keys("view.isolate", {"Shift+H"});
  ed_.set_default_keys("view.grab", {"G"});
  ed_.set_default_keys("view.rotate", {"R"});
  ed_.set_default_keys("view.scale", {"S"});
  ed_.set_default_keys("view.measure", {"M"});
  ed_.set_default_keys("view.reset.position", {"Alt+G"});
  ed_.set_default_keys("view.reset.rotation", {"Alt+R"});
  ed_.set_default_keys("view.reset.scale", {"Alt+S"});
  ed_.set_default_keys("transform.drop", {"End"});
}

// ---------------- 상태 ----------------

int Viewport::render_mode() const {
  const std::string m = ed_.settings().str("view_mode", "lit");
  return m == "unlit" || m == "lod" ? 1 : m == "wireframe" ? 2 : m == "normals" ? 3 : 0;
}

bool Viewport::lod_view() const { return ed_.settings().str("view_mode", "lit") == "lod"; }

bool Viewport::context_request() {
  // 고르지 않은 노드를 누르면 그것을 고른다. 고른 것 가운데 하나거나 빈 곳이면 고른 것을 그대로 둔다
  const auto& sel = ed_.selection();
  if (hovered_ && std::find(sel.begin(), sel.end(), hovered_) == sel.end()) {
    Json a = Json::object();
    Json ids = Json::array();
    ids.push(double(hovered_));
    a.set("ids", std::move(ids));
    ed_.run("selection.set", a);
  }
  if (!html_chrome) return false;
  ++menu_seq_;
  return true;
}

bool Viewport::busy() const {
  return modal_ != Modal::None || rmb_used_ || drag_ != Drag::None || elem_grab_ || city_moving_ || city_painting_ || city_road_dragging_;
}

bool Viewport::snapping() const { return ed_.settings().flag("snap", false) != ImGui::GetIO().KeyCtrl; }

std::optional<double> Viewport::measured() const {
  if (measure_.size() < 2) return std::nullopt;
  return xf::length(measure_[1] - measure_[0]);
}

void Viewport::save_bookmark(int slot) {
  bookmarks_[slot] = camera_;
  Json all = Json::object();
  for (auto& [k, c] : bookmarks_) {
    Json v = Json::object();
    v.set("yaw", c.yaw);
    v.set("pitch", c.pitch);
    v.set("distance", c.distance);
    v.set("fov", double(c.fov_deg));
    v.set("ortho", c.ortho);
    v.set("target", vec_json(c.target));
    all.set(std::to_string(k), std::move(v));
  }
  Json a = Json::object();
  a.set("view_bookmarks", std::move(all));
  std::string error;
  ed_.run("settings.set", a, "editor", &error);
  ed_.notify("info", std::to_string(slot) + "번 책갈피에 카메라 자리를 남김", "view");
}

bool Viewport::go_bookmark(int slot) {
  auto it = bookmarks_.find(slot);
  if (it == bookmarks_.end()) return false;
  const double speed = camera_.fly_speed;
  camera_ = it->second;
  camera_.fly_speed = speed;
  return true;
}

uint8_t Viewport::flags_of(NodeId id) const {
  const editor::Scene& sc = ed_.scene();
  if (flag_scene_ != &sc || flag_rev_ != sc.revision()) {
    flag_cache_.clear();
    flag_scene_ = &sc;
    flag_rev_ = sc.revision();
  }
  auto it = flag_cache_.find(id);
  if (it != flag_cache_.end()) return it->second;
  const editor::NodeFlags f = editor::effective_flags(sc, id);
  const uint8_t v = uint8_t((f.hidden ? 1 : 0) | (f.locked ? 2 : 0) | (f.unpickable ? 4 : 0));
  flag_cache_.emplace(id, v);
  return v;
}

bool Viewport::node_visible(NodeId id) const {
  if (!isolated_.empty() && !isolated_.count(id)) return false;
  if ((flags_of(id) & 1) != 0) return false;
  return ed_.world().node_loaded(ed_.scene(), id);  // 내린 셀의 노드는 그리지도 고르지도 않는다
}

bool Viewport::selection_locked() const {
  for (NodeId id : ed_.selection())
    if (flags_of(id) & 2) return true;
  return false;
}

bool Viewport::accept(const Node& n) const {
  if (!node_visible(n.id)) return false;
  if (flags_of(n.id) & 4) return false;  // 클릭 안 되게 한 것 (아웃라이너에서는 골라짐)
  const std::string f = ed_.settings().str("pick_filter", "all");
  if (f == "all") return true;
  const Json& c = n.components;
  if (f == "mesh") return c["mesh"].is_obj();
  if (f == "light") return c["light"].is_obj();
  if (f == "camera") return c["camera"].is_obj();
  if (f == "collider") return c["collider"].is_obj();
  if (f == "sound") return c["sound"].is_obj();
  if (f == "empty") return editor::node_shape(n).empty();
  return true;
}

NodeId Viewport::selectable(NodeId leaf) const {
  if (!leaf || ed_.settings().str("select_mode", "object") != "group") return leaf;
  const editor::Scene& sc = ed_.scene();
  // 들어간 그룹이 이 노드의 조상이 아니면 맨 위부터
  const NodeId base = entered_ && sc.has(entered_) && sc.is_ancestor(entered_, leaf) && entered_ != leaf ? entered_ : 0;
  NodeId id = leaf;
  while (const Node* n = sc.get(id)) {
    if (n->parent == base || !n->parent) break;
    id = n->parent;
  }
  return id;
}

NodeId Viewport::pick_at(float sx, float sy, Hit* out) const {
  const xf::Ray ray = camera_.ray(sx, sy, view_);
  Hit h = pick_boxes_.pick(ed_.scene(), ray, [this](const Node& n) { return accept(n); });
  if (out) *out = h;
  return selectable(h.id);
}

std::set<NodeId> Viewport::selected_subtrees() const {
  std::set<NodeId> s;
  for (NodeId id : ed_.selection())
    for (NodeId x : ed_.scene().subtree(id)) s.insert(x);
  return s;
}

xf::Box Viewport::selection_bounds() const {
  // 부품 수천 개를 고르면 노드마다 자리를 다시 셈하는 것이 프레임마다 수십 ms다: 선택과 씬이 그대로면 앞의 값을 쓴다
  const editor::Scene& sc = ed_.scene();
  const std::array<uint64_t, 3> key{uint64_t(reinterpret_cast<uintptr_t>(&sc)), sc.revision(), editor::mesh_store().revision()};
  if (key == bounds_key_ && bounds_ids_ == ed_.selection()) return bounds_;
  xf::Box box;
  for (NodeId id : selected_subtrees())
    if (auto b = node_world_bounds(ed_.scene(), id); !b.empty()) {
      box.add(b.lo);
      box.add(b.hi);
    }
  bounds_key_ = key;
  bounds_ids_ = ed_.selection();
  return bounds_ = box;
}

Viewport::SurfacePoint Viewport::surface_at(float sx, float sy, const std::set<NodeId>& skip) const {
  const xf::Ray ray = camera_.ray(sx, sy, view_);
  Hit h = pick_boxes_.pick(ed_.scene(), ray, [&](const Node& n) { return !skip.count(n.id) && node_visible(n.id); });
  SurfacePoint sp;
  // 땅: y=0 평면 (ground_height가 있으면 그 높이로 한 번 고친다)
  double ground_t = -1;
  if (std::abs(ray.dir.y) > 1e-9) {
    ground_t = -ray.origin.y / ray.dir.y;
    if (ground_t > 0 && ed_.ground_height) {
      const DVec3 p = ray.at(ground_t);
      const double g = ed_.ground_height(p.x, p.z, p.y + 1e4);
      if (!std::isnan(g) && std::abs(ray.dir.y) > 1e-9) ground_t = (g - ray.origin.y) / ray.dir.y;
    }
  }
  if (h.id && (ground_t <= 0 || h.t < ground_t)) {
    sp.point = h.point;
    sp.normal = h.normal;
    sp.id = h.id;
  } else if (ground_t > 0) {
    sp.point = ray.at(ground_t);
  } else {
    sp.point = ray.at(camera_.distance);
  }
  return sp;
}

std::vector<NodeId> Viewport::moving_roots() const { return ed_.scene().top_level(ed_.selection()); }

void Viewport::begin_edit(const std::string& label) {
  starts_.clear();
  const editor::Scene& sc = ed_.scene();
  for (NodeId id : moving_roots()) {
    const Node* n = sc.get(id);
    if (!n) continue;
    Start s;
    s.id = id;
    s.world = node_world(sc, id);
    s.parent = n->parent ? node_world(sc, n->parent) : xf::Affine{};
    s.trs = editor::node_trs(*n);
    starts_.push_back(s);
  }
  Json a = Json::object();
  a.set("label", label);
  std::string error;
  editing_ = !ed_.run("edit.group.begin", a, "editor", &error).is_null() || error.empty();
  changed_ = false;
}

void Viewport::end_edit(bool cancel) {
  if (!editing_) return;
  std::string error;
  ed_.run("edit.group.end", Json::object(), "editor", &error);
  if (cancel && changed_) ed_.run("edit.undo", Json::object(), "editor", &error);
  editing_ = false;
  changed_ = false;
  starts_.clear();
  snapped_marker_.reset();
}

void Viewport::apply_affine(const std::function<xf::Affine(const Start&)>& next) {
  Json items = Json::array();
  for (const Start& s : starts_) {
    const xf::Affine world = next(s);
    const xf::Affine local = xf::inverse(s.parent) * world;
    xf::Trs t = xf::decompose(local);
    // 회전·크기가 그대로면 처음 값을 지켜 반올림이 쌓이지 않게 한다
    auto same = [](const xf::M3& a, const xf::M3& b) {
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          if (std::abs(a.m[i][j] - b.m[i][j]) > 1e-12) return false;
      return true;
    };
    if (same(world.l, s.world.l)) {
      t.rotation = s.trs.rotation;
      t.scale = s.trs.scale;
    }
    for (double* v : {&t.scale.x, &t.scale.y, &t.scale.z}) *v = std::max(*v, 1e-6);
    Json it = Json::object();
    it.set("id", double(s.id));
    it.set("position", vec_json(t.position));
    it.set("rotation", vec_json(t.rotation));
    it.set("scale", vec_json(t.scale));
    items.push(std::move(it));
  }
  if (items.size() == 0) return;
  Json a = Json::object();
  a.set("items", std::move(items));
  std::string error;
  if (!ed_.run("transform.set", a, "editor", &error).is_null()) changed_ = true;
}

DVec3 Viewport::pivot_point() const {
  const editor::Scene& sc = ed_.scene();
  const auto& sel = ed_.selection();
  if (sel.empty()) return {};
  if (ed_.settings().str("gizmo_pivot", "median") == "individual") return node_world(sc, sel.back()).t;
  DVec3 sum{0, 0, 0};
  int n = 0;
  for (NodeId id : moving_roots()) {
    sum = sum + node_world(sc, id).t;
    ++n;
  }
  return n ? sum * (1.0 / n) : DVec3{};
}

xf::M3 Viewport::gizmo_axes() const {
  if (ed_.settings().str("gizmo_space", "world") != "local" || ed_.selection().empty()) return {};
  const xf::Affine w = node_world(ed_.scene(), ed_.selection().back());
  // 크기를 빼고 직교로 다듬는다
  const xf::Trs t = xf::decompose(w);
  return xf::euler_deg(t.rotation);
}

double Viewport::gizmo_world_size() const {
  const DVec3 c = pivot_point();
  const double depth = xf::dot(c - camera_.eye(), camera_.forward());
  return kGizmoPx * camera_.meters_per_pixel(depth, view_);
}

bool Viewport::to_screen(DVec3 p, ImVec2* out) const {
  float x, y;
  if (!camera_.project(p, view_, &x, &y)) return false;
  *out = {x, y};
  return true;
}

void Viewport::draw_line(ImDrawList* dl, DVec3 a, DVec3 b, ImU32 color, float thickness) const {
  // 눈 앞 평면으로 잘라서 그린다 (뒤로 넘어간 선이 화면을 가로지르지 않게)
  const DVec3 eye = camera_.eye(), f = camera_.forward();
  const double near = camera_.ortho ? -1e9 : std::max(0.05, camera_.distance * 0.001);
  double da = xf::dot(a - eye, f), db = xf::dot(b - eye, f);
  if (da < near && db < near) return;
  if (da < near) a = a + (b - a) * ((near - da) / (db - da));
  else if (db < near) b = b + (a - b) * ((near - db) / (da - db));
  ImVec2 sa, sb;
  if (!to_screen(a, &sa) || !to_screen(b, &sb)) return;
  dl->AddLine(sa, sb, color, thickness);
}

// ---------------- 기즈모 ----------------

int Viewport::gizmo_hit(ImVec2 m) const {
  if (ed_.selection().empty() || tool_ != Tool::Select || selection_locked()) return kNone;
  const DVec3 c = pivot_point();
  ImVec2 sc;
  if (!to_screen(c, &sc)) return kNone;
  const xf::M3 axes = gizmo_axes();
  const double L = gizmo_world_size();
  const float tol = 7.0f;
  if (gizmo_mode_ == GizmoMode::Rotate) {
    int best = kNone;
    float best_d = tol;
    for (int i = 0; i < 3; ++i) {
      const DVec3 u = axes.col((i + 1) % 3), v = axes.col((i + 2) % 3);
      ImVec2 prev;
      bool have = false;
      for (int k = 0; k <= 48; ++k) {
        const double a = k * 2.0 * xf::kPiD / 48;
        ImVec2 p;
        if (!to_screen(c + (u * std::cos(a) + v * std::sin(a)) * L, &p)) {
          have = false;
          continue;
        }
        if (have) {
          const float d = seg_dist(m, prev, p);
          if (d < best_d) {
            best_d = d;
            best = kAxisX + i;
          }
        }
        prev = p;
        have = true;
      }
    }
    if (best != kNone) return best;
    const float r = std::sqrt(dist2(m, sc));
    if (std::abs(r - kGizmoPx * 1.18f) < tol) return kViewRing;
    return kNone;
  }
  if (dist2(m, sc) < 8.0f * 8.0f) return kCenter;
  for (int i = 0; i < 3; ++i) {
    ImVec2 e;
    if (!to_screen(c + axes.col(i) * L, &e)) continue;
    if (seg_dist(m, sc, e) < tol) return kAxisX + i;
  }
  if (gizmo_mode_ == GizmoMode::Move) {
    for (int i = 0; i < 3; ++i) {  // 평면 손잡이: 축 i에 수직인 평면
      const DVec3 u = axes.col((i + 1) % 3), v = axes.col((i + 2) % 3);
      const DVec3 q = c + (u + v) * (L * 0.3);
      ImVec2 p;
      if (to_screen(q, &p) && std::abs(m.x - p.x) < 9 && std::abs(m.y - p.y) < 9) return kPlaneX + i;
    }
  }
  return kNone;
}

void Viewport::gizmo_begin(int handle, ImVec2 m) {
  static const char* kNames[] = {"옮기기", "돌리기", "크기"};
  begin_edit(std::string(kNames[int(gizmo_mode_)]) + (ed_.selection().size() > 1 ? " (노드 " + std::to_string(starts_.size()) + "개)" : ""));
  gizmo_active_ = handle;
  drag_pivot_ = pivot_point();
  drag_axes_ = gizmo_axes();
  press_ = m;
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  if (gizmo_mode_ == GizmoMode::Move) {
    if (handle >= kAxisX && handle <= kAxisZ) {
      drag_s0_ = xf::closest_on_line(ray, drag_pivot_, drag_axes_.col(handle - kAxisX));
    } else {
      const DVec3 n = handle == kCenter ? camera_.forward() : drag_axes_.col(handle - kPlaneX);
      const double t = xf::ray_plane(ray, drag_pivot_, n);
      drag_origin_ = t > 0 ? ray.at(t) : drag_pivot_;
    }
  }
  drag_ = Drag::Gizmo;
}

void Viewport::gizmo_drag(ImVec2 m) {
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  const bool snap = snapping();
  const Json& st = ed_.settings();
  snapped_marker_.reset();
  if (gizmo_mode_ == GizmoMode::Move) {
    DVec3 delta{0, 0, 0};
    if (gizmo_active_ >= kAxisX && gizmo_active_ <= kAxisZ) {
      const DVec3 axis = drag_axes_.col(gizmo_active_ - kAxisX);
      double s = xf::closest_on_line(ray, drag_pivot_, axis) - drag_s0_;
      if (snap) s = xf::snap(s, st.num("snap_move", 1.0));
      delta = axis * s;
    } else {
      const DVec3 n = gizmo_active_ == kCenter ? camera_.forward() : drag_axes_.col(gizmo_active_ - kPlaneX);
      const double t = xf::ray_plane(ray, drag_pivot_, n);
      if (t <= 0) return;
      const DVec3 d = ray.at(t) - drag_origin_;
      // 기즈모 축 좌표로 붙인다
      const xf::M3 inv = drag_axes_.transposed();
      DVec3 local = inv * d;
      if (snap) local = {xf::snap(local.x, st.num("snap_move", 1.0)), xf::snap(local.y, st.num("snap_move", 1.0)),
                         xf::snap(local.z, st.num("snap_move", 1.0))};
      delta = drag_axes_ * local;
      if (st.flag("snap_points", false)) {
        std::set<NodeId> skip;
        for (const Start& s0 : starts_)
          for (NodeId x : ed_.scene().subtree(s0.id)) skip.insert(x);
        if (auto p = snap_point_near(m, skip)) {
          delta = *p - drag_pivot_;
          snapped_marker_ = *p;
        }
      }
    }
    apply_affine([&](const Start& s) { return xf::Affine{s.world.l, s.world.t + delta}; });
    modal_text_ = "이동 " + fmt("%.3f", delta.x) + ", " + fmt("%.3f", delta.y) + ", " + fmt("%.3f", delta.z);
    return;
  }
  ImVec2 c;
  if (!to_screen(drag_pivot_, &c)) return;
  if (gizmo_mode_ == GizmoMode::Rotate) {
    const double a0 = std::atan2(press_.y - c.y, press_.x - c.x), a1 = std::atan2(m.y - c.y, m.x - c.x);
    double deg = std::remainder((a1 - a0) / xf::kDeg, 360.0);
    DVec3 axis = gizmo_active_ == kViewRing ? camera_.forward() * -1.0 : drag_axes_.col(gizmo_active_ - kAxisX);
    // 화면에서 시계 방향 끌기가 보는 쪽에서 시계 방향 회전이 되게
    if (xf::dot(axis, camera_.forward()) > 0) deg = -deg;
    deg = -deg;
    if (snap) deg = xf::snap(deg, st.num("snap_rotate", 15.0));
    drag_angle_ = deg;
    const xf::M3 R = axis_rotation(axis, deg * xf::kDeg);
    const bool each = st.str("gizmo_pivot", "median") == "individual";
    apply_affine([&](const Start& s) {
      const DVec3 p = each ? s.world.t : drag_pivot_;
      return xf::Affine{R * s.world.l, p + R * (s.world.t - p)};
    });
    modal_text_ = "회전 " + fmt("%.1f°", deg);
    return;
  }
  // 크기
  DVec3 f{1, 1, 1};
  if (gizmo_active_ == kCenter) {
    double k = 1.0 + (m.x - press_.x) / 120.0;
    if (snap) k = 1.0 + xf::snap(k - 1.0, st.num("snap_scale", 0.1));
    k = std::max(k, 0.001);
    f = {k, k, k};
  } else {
    const int i = gizmo_active_ - kAxisX;
    ImVec2 e;
    if (!to_screen(drag_pivot_ + drag_axes_.col(i) * gizmo_world_size(), &e)) return;
    const float ax = e.x - c.x, ay = e.y - c.y;
    const float len2 = std::max(1.0f, ax * ax + ay * ay);
    double k = 1.0 + double(((m.x - press_.x) * ax + (m.y - press_.y) * ay) / len2);
    if (snap) k = 1.0 + xf::snap(k - 1.0, st.num("snap_scale", 0.1));
    k = std::max(k, 0.001);
    xf::set(f, i, k);
  }
  drag_scale_ = std::max({f.x, f.y, f.z});
  const xf::M3 G = drag_axes_;
  xf::M3 D;
  D.m[0][0] = f.x;
  D.m[1][1] = f.y;
  D.m[2][2] = f.z;
  const xf::M3 S = G * D * G.transposed();
  const bool each = st.str("gizmo_pivot", "median") == "individual";
  apply_affine([&](const Start& s) {
    const DVec3 p = each ? s.world.t : drag_pivot_;
    return xf::Affine{S * s.world.l, p + S * (s.world.t - p)};
  });
  modal_text_ = "크기 " + fmt("%.3f", f.x) + " × " + fmt("%.3f", f.y) + " × " + fmt("%.3f", f.z);
}

std::optional<DVec3> Viewport::snap_point_near(ImVec2 m, const std::set<NodeId>& skip, ImVec2* screen) const {
  const editor::Scene& sc = ed_.scene();
  float best = kSnapPx * kSnapPx;
  std::optional<DVec3> out;
  // 마우스 근처 노드만 본다: 광선이 닿는 노드 + 화면 상자가 가까운 노드
  for (auto& [id, n] : sc.nodes()) {
    if (skip.count(id) || !node_visible(id)) continue;
    const std::string shape = editor::node_shape(n);
    if (shape.empty()) continue;
    const xf::Box wb = node_world_bounds(sc, id);
    ImVec2 lo{FLT_MAX, FLT_MAX}, hi{-FLT_MAX, -FLT_MAX};
    bool any = false;
    for (const DVec3& c : wb.corners()) {
      ImVec2 p;
      if (!to_screen(c, &p)) continue;
      any = true;
      lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
      hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    if (!any || m.x < lo.x - kSnapPx || m.x > hi.x + kSnapPx || m.y < lo.y - kSnapPx || m.y > hi.y + kSnapPx) continue;
    const xf::Affine w = node_world(sc, id) * editor::shape_local(n);
    const auto& prim = editor::primitive(shape);
    auto consider = [&](DVec3 local) {
      const DVec3 p = w.point(local);
      ImVec2 s;
      if (!to_screen(p, &s)) return;
      const float d = dist2(s, m);
      if (d < best) {
        best = d;
        out = p;
        if (screen) *screen = s;
      }
    };
    // 꼭짓점·모서리 가운데·면 가운데 (구·원기둥은 꼭짓점이 많아 꼭짓점만)
    const auto& P = prim.positions;
    const bool dense = P.size() > 300;
    for (size_t i = 0; i + 2 < P.size(); i += 3) {
      consider(P[i]);
      consider(P[i + 1]);
      consider(P[i + 2]);
      if (!dense) {
        consider((P[i] + P[i + 1]) * 0.5);
        consider((P[i + 1] + P[i + 2]) * 0.5);
        consider((P[i + 2] + P[i]) * 0.5);
      }
    }
    if (!dense) consider(prim.bounds.center());
    // 상자 면 가운데
    const xf::Box& b = prim.bounds;
    const DVec3 c = b.center();
    if (!dense)
      for (int ax = 0; ax < 3; ++ax) {
        DVec3 lo3 = c, hi3 = c;
        xf::set(lo3, ax, xf::get(b.lo, ax));
        xf::set(hi3, ax, xf::get(b.hi, ax));
        consider(lo3);
        consider(hi3);
      }
  }
  return out;
}

// ---------------- 표면 끌기 ----------------

void Viewport::surface_begin(ImVec2 m) {
  begin_edit(ed_.selection().size() > 1 ? "끌어 옮기기 (노드 " + std::to_string(ed_.selection().size()) + "개)" : "끌어 옮기기");
  std::set<NodeId> skip = selected_subtrees();
  surface_p0_ = surface_at(m.x, m.y, skip).point;
  xf::Box box = selection_bounds();
  surface_bottom0_ = box.empty() ? surface_p0_.y : box.lo.y;
  drag_pivot_ = pivot_point();
  drag_ = Drag::Surface;
}

void Viewport::surface_drag(ImVec2 m) {
  const std::set<NodeId> skip = selected_subtrees();
  const SurfacePoint sp = surface_at(m.x, m.y, skip);
  const Json& st = ed_.settings();
  DVec3 delta = sp.point - surface_p0_;
  delta.y = sp.point.y - surface_bottom0_;
  if (snapping()) {
    const double step = st.num("snap_move", 1.0);
    const DVec3 target = drag_pivot_ + delta;
    delta.x = xf::snap(target.x, step) - drag_pivot_.x;
    delta.z = xf::snap(target.z, step) - drag_pivot_.z;
  }
  snapped_marker_.reset();
  if (st.flag("snap_city", false)) {
    // 도로 가운데 선·차로·가장자리·보도에 붙인다 (도시 붙이기 방식)
    const DVec3 target = drag_pivot_ + delta;
    if (auto p = city_snap_at(target, st.str("city_snap_mode", "any"), 8)) {
      delta.x = p->x - drag_pivot_.x;
      delta.z = p->z - drag_pivot_.z;
      snapped_marker_ = DVec3{p->x, target.y, p->z};
    }
  }
  if (st.flag("snap_points", false))
    if (auto p = snap_point_near(m, skip)) {
      delta = *p - drag_pivot_;
      snapped_marker_ = *p;
    }
  const bool align = st.flag("snap_surface", false) && sp.id;
  const xf::M3 R = align ? align_up(sp.normal) : xf::M3{};
  apply_affine([&](const Start& s) {
    if (!align) return xf::Affine{s.world.l, s.world.t + delta};
    // 표면 법선에 세운다: 처음 회전의 y축 방향(요)은 두고 위쪽만 법선으로
    return xf::Affine{R * s.world.l, s.world.t + delta};
  });
  modal_text_ = "표면 위로 " + fmt("%.2f", sp.point.x) + ", " + fmt("%.2f", sp.point.y) + ", " + fmt("%.2f", sp.point.z);
}

// ---------------- G/R/S ----------------

void Viewport::start_modal(Modal m) {
  if (ed_.selection().empty() || modal_ != Modal::None || drag_ != Drag::None) return;
  if (selection_locked()) {
    ed_.notify("warn", "잠긴 노드는 옮길 수 없음 (아웃라이너의 자물쇠를 풀면 됨)", "view");
    return;
  }
  static const char* kNames[] = {"", "옮기기", "돌리기", "크기"};
  begin_edit(std::string(kNames[int(m)]) + " (키)");
  modal_ = m;
  modal_mouse0_ = ImGui::GetIO().MousePos;
  modal_axis_ = -1;
  modal_local_ = false;
  modal_typed_.clear();
  drag_pivot_ = pivot_point();
  gizmo_mode_ = m == Modal::Grab ? GizmoMode::Move : m == Modal::Rotate ? GizmoMode::Rotate : GizmoMode::Scale;
}

void Viewport::modal_update(ImVec2 m) {
  const Json& st = ed_.settings();
  const bool snap = snapping();
  const xf::M3 axes = modal_local_ ? gizmo_axes() : xf::M3{};
  std::optional<double> typed;
  if (!modal_typed_.empty() && modal_typed_ != "-") typed = editor::eval_number_expr(modal_typed_, 0.0);
  const char* axis_names[] = {"X", "Y", "Z"};
  const std::string axis_label = modal_axis_ < 0 ? "" : std::string(" ") + axis_names[modal_axis_] + (modal_local_ ? "(지역)" : "");
  ImVec2 c;
  const bool c_ok = to_screen(drag_pivot_, &c);
  if (modal_ == Modal::Grab) {
    DVec3 delta{0, 0, 0};
    if (typed) {
      delta = modal_axis_ >= 0 ? axes.col(modal_axis_) * *typed : axes.col(0) * *typed;
    } else {
      const double depth = xf::dot(drag_pivot_ - camera_.eye(), camera_.forward());
      const double mpp = camera_.meters_per_pixel(depth, view_);
      DVec3 d = camera_.right() * ((m.x - modal_mouse0_.x) * mpp) + camera_.up() * (-(m.y - modal_mouse0_.y) * mpp);
      if (modal_axis_ >= 0) {
        const DVec3 axis = axes.col(modal_axis_);
        const xf::Ray r0 = camera_.ray(modal_mouse0_.x, modal_mouse0_.y, view_), r1 = camera_.ray(m.x, m.y, view_);
        double s = xf::closest_on_line(r1, drag_pivot_, axis) - xf::closest_on_line(r0, drag_pivot_, axis);
        if (!std::isfinite(s)) s = xf::dot(d, axis);
        if (snap) s = xf::snap(s, st.num("snap_move", 1.0));
        d = axis * s;
      } else if (snap) {
        const double step = st.num("snap_move", 1.0);
        d = {xf::snap(d.x, step), xf::snap(d.y, step), xf::snap(d.z, step)};
      }
      delta = d;
    }
    apply_affine([&](const Start& s) { return xf::Affine{s.world.l, s.world.t + delta}; });
    modal_text_ = "옮기기" + axis_label + ": " + fmt("%.3f", delta.x) + ", " + fmt("%.3f", delta.y) + ", " + fmt("%.3f", delta.z);
  } else if (modal_ == Modal::Rotate) {
    double deg = 0;
    if (typed) deg = *typed;
    else if (c_ok) {
      const double a0 = std::atan2(modal_mouse0_.y - c.y, modal_mouse0_.x - c.x), a1 = std::atan2(m.y - c.y, m.x - c.x);
      deg = -std::remainder((a1 - a0) / xf::kDeg, 360.0);
      if (snap) deg = xf::snap(deg, st.num("snap_rotate", 15.0));
    }
    DVec3 axis = modal_axis_ >= 0 ? axes.col(modal_axis_) : camera_.forward() * -1.0;
    if (!typed && modal_axis_ >= 0 && xf::dot(axis, camera_.forward()) > 0) deg = -deg;
    const xf::M3 R = axis_rotation(axis, deg * xf::kDeg);
    const bool each = st.str("gizmo_pivot", "median") == "individual";
    apply_affine([&](const Start& s) {
      const DVec3 p = each ? s.world.t : drag_pivot_;
      return xf::Affine{R * s.world.l, p + R * (s.world.t - p)};
    });
    modal_text_ = "돌리기" + axis_label + ": " + fmt("%.2f°", deg);
  } else if (modal_ == Modal::Scale) {
    double k = 1.0;
    if (typed) k = *typed;
    else if (c_ok) {
      const float d0 = std::max(4.0f, std::sqrt(dist2(modal_mouse0_, c)));
      k = std::sqrt(dist2(m, c)) / d0;
      if (snap) k = 1.0 + xf::snap(k - 1.0, st.num("snap_scale", 0.1));
    }
    k = std::abs(k) < 1e-4 ? 1e-4 : std::abs(k);
    DVec3 f{k, k, k};
    xf::M3 G = axes;
    if (modal_axis_ >= 0) {
      f = {1, 1, 1};
      xf::set(f, modal_axis_, k);
    }
    xf::M3 D;
    D.m[0][0] = f.x;
    D.m[1][1] = f.y;
    D.m[2][2] = f.z;
    const xf::M3 S = G * D * G.transposed();
    const bool each = st.str("gizmo_pivot", "median") == "individual";
    apply_affine([&](const Start& s) {
      const DVec3 p = each ? s.world.t : drag_pivot_;
      return xf::Affine{S * s.world.l, p + S * (s.world.t - p)};
    });
    modal_text_ = "크기" + axis_label + ": " + fmt("%.3f", k);
  }
  if (!modal_typed_.empty()) modal_text_ += "   [" + modal_typed_ + "]";
  modal_text_ += "   클릭·Enter 확정, Esc 취소, X/Y/Z 축";
}

void Viewport::modal_finish(bool cancel) {
  modal_ = Modal::None;
  modal_typed_.clear();
  modal_text_.clear();
  end_edit(cancel);
}

bool Viewport::key_filter(const std::string& key) {
  if (ed_.playing()) {
    // 플레이: Esc·Alt+P는 끝내기(물어보기), 걷기·날기 중에는 움직이는 키를 플레이어가 쓴다
    if (play_ui_.asking) {
      if (key == "Escape") finish_play_stop("continue");
      return key == "Escape";
    }
    // 게임은 모든 키를 스크립트가 쓴다. 끝내기는 창(에디터의 플레이 단추, 플레이어 앱)이 정한다
    if (ed_.play().mode == "game" && !ed_.play().paused) return true;
    if (key == "Escape" || key == "Alt+P") {
      request_play_stop();
      return true;
    }
    const editor::PlayInfo& pi = ed_.play();
    if ((pi.mode == "walk" || pi.mode == "fly") && !pi.paused) {
      static const std::set<std::string> moves = {"W",       "A",       "S",       "D",       "Q",       "E",
                                                  "Space",   "Shift+W", "Shift+A", "Shift+S", "Shift+D", "Shift+Q",
                                                  "Shift+E", "Shift+Space"};
      if (moves.count(key)) return true;
    }
  }
  if (city_key(key)) return true;
  if (elem_key(key)) return true;
  if (modal_ != Modal::None) {
    if (key == "Escape") {
      modal_finish(true);
      return true;
    }
    if (key == "Enter") {
      modal_finish(false);
      return true;
    }
    if (key == "X" || key == "Y" || key == "Z") {
      const int axis = key[0] - 'X';
      if (modal_axis_ != axis) {
        modal_axis_ = axis;
        modal_local_ = false;
      } else if (!modal_local_) {
        modal_local_ = true;
      } else {
        modal_axis_ = -1;
        modal_local_ = false;
      }
      return true;
    }
    if (key.size() == 1 && (std::isdigit(static_cast<unsigned char>(key[0])) || key == "." || key == "-")) {
      modal_typed_ += key;
      return true;
    }
    if (key == "Backspace") {
      if (!modal_typed_.empty()) modal_typed_.pop_back();
      return true;
    }
    return true;  // 다른 키는 변형 중에 쓰지 않는다
  }
  if (look_active_) {
    // 날기 중: WASD QE와 그 조합은 카메라가 쓴다
    static const std::set<std::string> fly = {"W", "A", "S", "D", "Q", "E", "Shift+W", "Shift+A", "Shift+S", "Shift+D",
                                              "Shift+Q", "Shift+E"};
    if (fly.count(key)) return true;
  }
  if (tool_ != Tool::Select && key == "Escape") {
    tool_ = Tool::Select;
    measure_.clear();
    return true;
  }
  if (!hovered_view_) return false;
  // 책갈피: 숫자는 가기, Ctrl+숫자는 남기기
  if (key.size() == 1 && key[0] >= '1' && key[0] <= '9') {
    if (!go_bookmark(key[0] - '0')) ed_.notify("info", std::string(key) + "번 책갈피가 없음 (Ctrl+" + key + "로 남김)", "view");
    return true;
  }
  if (key.size() == 6 && key.rfind("Ctrl+", 0) == 0 && key[5] >= '1' && key[5] <= '9') {
    save_bookmark(key[5] - '0');
    return true;
  }
  return false;
}

// ---------------- 입력 ----------------

void Viewport::scroll(const ScrollEvent& e) {
  const std::string want = ed_.settings().str("view_pointer", "auto");
  const PointerKind seen = scroll_kind_.feed(e);
  // 마우스로 정해 두어도 작은 Ctrl 휠(벌리기)은 부드럽게 당긴다
  const bool pinch = e.ctrl && seen == PointerKind::Trackpad;
  const bool pad = pinch || want == "trackpad" || (want == "auto" && seen == PointerKind::Trackpad);
  if (!pad || !hovered_view_ || look_active_) {
    ImGui::GetIO().AddMouseWheelEvent(float(-e.dx / 100.0), float(-e.dy / 100.0));
    return;
  }
  const double k = ed_.settings().num("trackpad_speed", 1.0);
  if (e.ctrl) {
    // 벌린 배율 그대로: 거리 × exp(dy/100). 카메라의 한 눈금은 0.88배
    pad_.zoom += e.dy / 100.0 / std::log(0.88) * k;
  } else if (e.shift) {  // 오른쪽 끌기와 같다
    pad_.look_x -= e.dx * k;
    pad_.look_y -= e.dy * k;
  } else {  // 가운데 끌기와 같다: 장면이 손가락을 따라온다
    pad_.pan_x -= e.dx * k;
    pad_.pan_y -= e.dy * k;
  }
}

// 마우스 쪽으로 당긴다: 목표점을 마우스 아래 표면 쪽으로 조금 옮긴다
void Viewport::zoom_at_mouse(double steps) {
  const ImGuiIO& io = ImGui::GetIO();
  const double before = camera_.distance;
  camera_.zoom(steps);
  if (!camera_.ortho && steps > 0) {
    const SurfacePoint sp = surface_at(io.MousePos.x, io.MousePos.y, {});
    const double k = 1.0 - camera_.distance / before;
    camera_.target = camera_.target + (sp.point - camera_.target) * (k * 0.5);
  }
}

void Viewport::look_by(double dx, double dy) {
  const DVec3 eye = camera_.eye();
  camera_.yaw = std::fmod(camera_.yaw - dx * 0.2 + 360.0, 360.0);
  if (camera_.ortho) return;
  camera_.pitch = std::clamp(camera_.pitch + dy * 0.2, -89.0, 89.0);
  camera_.target = eye + camera_.forward() * camera_.distance;
}

void Viewport::camera_input(bool hovered) {
  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 d = io.MouseDelta;
  // 오른쪽 버튼: 둘러보기 + WASD 날기 (Q 아래, E 위). 휠은 날기 빠르기.
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && modal_ == Modal::None) {
    look_active_ = true;
    rmb_used_ = false;
  }
  if (look_active_) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
      look_active_ = false;
    } else {
      const bool dragged = (d.x != 0 || d.y != 0) && io.MouseDragMaxDistanceSqr[1] > kDragPx * kDragPx;
      if (dragged || look_x_ != 0 || look_y_ != 0) {
        look_by((dragged ? d.x : 0.0) + look_x_, (dragged ? d.y : 0.0) + look_y_);
        rmb_used_ = true;
      }
      DVec3 mv{0, 0, 0};
      if (ImGui::IsKeyDown(ImGuiKey_W)) mv.z += 1;
      if (ImGui::IsKeyDown(ImGuiKey_S)) mv.z -= 1;
      if (ImGui::IsKeyDown(ImGuiKey_D)) mv.x += 1;
      if (ImGui::IsKeyDown(ImGuiKey_A)) mv.x -= 1;
      if (ImGui::IsKeyDown(ImGuiKey_E)) mv.y += 1;
      if (ImGui::IsKeyDown(ImGuiKey_Q)) mv.y -= 1;
      if (mv.x != 0 || mv.y != 0 || mv.z != 0) {
        if (camera_.ortho) {  // 평면도에서는 앞뒤가 화면 위아래
          camera_.target = camera_.target + camera_.up() * (mv.z * camera_.fly_meters_per_second() * io.DeltaTime) +
                           camera_.right() * (mv.x * camera_.fly_meters_per_second() * io.DeltaTime);
        } else {
          camera_.fly(mv * (io.KeyShift ? 3.0 : 1.0), io.DeltaTime);
        }
        rmb_used_ = true;
      }
      if (io.MouseWheel != 0) {
        camera_.fly_speed = std::clamp(camera_.fly_speed * std::pow(1.2, double(io.MouseWheel)), 0.02, 50.0);
        rmb_used_ = true;
      }
    }
  } else if (rmb_used_ && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
    rmb_used_ = false;
  }

  // 가운데 버튼: 옮겨 보기. Alt+왼쪽: 돌기, Alt+Shift+왼쪽: 옮겨 보기, Alt+Ctrl+왼쪽: 당기기
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle) && drag_ == Drag::None) drag_ = Drag::Pan2;
  if (drag_ == Drag::Pan2) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) drag_ = Drag::None;
    else camera_.pan(d.x, d.y, view_);
  }
  if (drag_ == Drag::Orbit) camera_.orbit(d.x, d.y);
  if (drag_ == Drag::Pan) camera_.pan(d.x, d.y, view_);
  if (drag_ == Drag::Zoom) camera_.zoom(-d.y * 0.05);
  if ((drag_ == Drag::Orbit || drag_ == Drag::Pan || drag_ == Drag::Zoom) && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
    drag_ = Drag::None;

  // 트랙패드 (scroll이 모아 둔 것): 두 손가락 옮겨 보기, Shift 둘러보기, 벌리기 당기기
  if (pad_.look_x != 0 || pad_.look_y != 0) look_by(pad_.look_x, pad_.look_y);
  if (pad_.pan_x != 0 || pad_.pan_y != 0) camera_.pan(pad_.pan_x, pad_.pan_y, view_);
  if (pad_.zoom != 0) zoom_at_mouse(pad_.zoom);
  pad_ = {};

  // 휠: 당기기 (가로 휠은 돌기)
  if (hovered && !look_active_) {
    if (io.MouseWheel != 0) zoom_at_mouse(io.MouseWheel);
    if (io.MouseWheelH != 0) camera_.orbit(-io.MouseWheelH * 10.0, 0);
  }
}

void Viewport::click_select(NodeId id, bool add, bool toggle) {
  std::vector<NodeId> ids;
  if (add || toggle) ids = ed_.selection();
  if (id) {
    auto it = std::find(ids.begin(), ids.end(), id);
    if (toggle && it != ids.end()) ids.erase(it);
    else {
      if (it != ids.end()) ids.erase(it);
      ids.push_back(id);  // 마지막이 활성
    }
  } else if (add || toggle) {
    return;
  }
  Json arr = Json::array();
  for (NodeId x : ids) arr.push(double(x));
  Json a = Json::object();
  a.set("ids", std::move(arr));
  std::string error;
  ed_.run("selection.set", a, "editor", &error);
}

void Viewport::marquee_select(ImVec2 a, ImVec2 b, bool add, bool remove) {
  const ImVec2 lo{std::min(a.x, b.x), std::min(a.y, b.y)}, hi{std::max(a.x, b.x), std::max(a.y, b.y)};
  std::vector<NodeId> ids = (add || remove) ? ed_.selection() : std::vector<NodeId>{};
  const editor::Scene& sc = ed_.scene();
  std::set<NodeId> inside;
  for (auto& [id, n] : sc.nodes()) {
    if (!accept(n)) continue;
    const xf::Box wb = node_world_bounds(sc, id);
    if (wb.empty()) continue;
    ImVec2 p;
    if (!to_screen(wb.center(), &p)) continue;
    if (p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y) inside.insert(selectable(id));
  }
  for (NodeId id : inside) {
    auto it = std::find(ids.begin(), ids.end(), id);
    if (remove) {
      if (it != ids.end()) ids.erase(it);
    } else if (it == ids.end()) {
      ids.push_back(id);
    }
  }
  Json arr = Json::array();
  for (NodeId x : ids) arr.push(double(x));
  Json args = Json::object();
  args.set("ids", std::move(arr));
  std::string error;
  ed_.run("selection.set", args, "editor", &error);
}

void Viewport::handle_mouse(bool hovered) {
  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 m = io.MousePos;

  if (modal_ != Modal::None) {
    modal_update(m);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) modal_finish(false);
    else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      modal_finish(true);
      rmb_used_ = true;  // 이 클릭으로 메뉴가 뜨지 않게
      look_active_ = false;
    }
    return;
  }

  // 도시 도구 중에는 노드를 고르거나 옮기지 않는다
  if (city_tool_ != CityTool::Off) {
    hovered_ = 0;
    city_mouse(hovered);
    return;
  }
  // 요소 편집 중에는 노드를 고르거나 옮기지 않는다
  if (elem_mode_ != ElemMode::Off) {
    hovered_ = 0;
    elem_mouse(hovered);
    return;
  }

  // 마우스 아래 노드 (끌기 중이 아닐 때)
  if (drag_ == Drag::None) {
    hovered_ = hovered ? pick_at(m.x, m.y) : 0;
    light_hover_ = hovered ? light_hit(m) : 0;
    collider_hover_ = hovered && !light_hover_ ? collider_hit(m) : 0;
    sound_hover_ = hovered && !light_hover_ && !collider_hover_ ? sound_hit(m) : 0;
    bone_hover_ = hovered && !light_hover_ && !collider_hover_ && !sound_hover_ ? bone_hit(m) : 0;
    curve_hover_ = hovered && !light_hover_ && !collider_hover_ && !sound_hover_ && !bone_hover_ ? curve_hit(m) : -1;
    gizmo_hover_ = hovered && !light_hover_ && !collider_hover_ && !sound_hover_ && !bone_hover_ && curve_hover_ < 0 ? gizmo_hit(m) : kNone;
    if (hovered && !light_hover_ && !collider_hover_ && !sound_hover_ && !bone_hover_ && curve_hover_ < 0 && gizmo_hover_ == kNone) lane_hit(m);
    else lane_node_hover_ = lane_edge_hover_ = -1;
  }

  // Shift+오른쪽 클릭: 3D 커서를 표면에 놓는다
  if (hovered && io.KeyShift && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[1] < 16.0f) {
    const SurfacePoint sp = surface_at(m.x, m.y, {});
    Json a = Json::object();
    a.set("position", vec_json(sp.point));
    std::string error;
    ed_.run("cursor.set", a, "editor", &error);
    rmb_used_ = true;
  }

  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && drag_ == Drag::None) {
    press_ = m;
    press_double_ = io.MouseClickedCount[0] >= 2;
    press_shift_ = io.KeyShift;
    press_ctrl_ = io.KeyCtrl;
    if (io.KeyAlt) {
      drag_ = io.KeyShift ? Drag::Pan : io.KeyCtrl ? Drag::Zoom : Drag::Orbit;
      return;
    }
    if (tool_ == Tool::Measure) {
      std::optional<DVec3> p = snap_point_near(m, {});
      const DVec3 q = p ? *p : surface_at(m.x, m.y, {}).point;
      if (measure_.size() >= 2) measure_.clear();
      measure_.push_back(q);
      return;
    }
    if (tool_ == Tool::PivotPick) {
      std::optional<DVec3> p = snap_point_near(m, {});
      if (!p) p = surface_at(m.x, m.y, {}).point;
      Json a = Json::object();
      a.set("mode", "point");
      a.set("point", vec_json(*p));
      std::string error;
      ed_.run("transform.pivot", a, "editor", &error);
      tool_ = Tool::Select;
      return;
    }
    if (light_hover_) {
      light_begin(light_hover_, m);
      return;
    }
    if (collider_hover_) {
      collider_begin(collider_hover_);
      return;
    }
    if (sound_hover_) {
      sound_begin(sound_hover_);
      return;
    }
    if (bone_hover_) {
      bone_begin(bone_hover_);
      return;
    }
    if (curve_hover_ >= 0) {
      curve_begin(curve_hover_);
      return;
    }
    if (lane_node_hover_ >= 0 || lane_edge_hover_ >= 0) {
      lane_begin(m);
      return;
    }
    if (gizmo_hover_ != kNone) {
      gizmo_begin(gizmo_hover_, m);
      return;
    }
    press_node_ = pick_at(m.x, m.y);
    drag_ = Drag::Pending;
  }

  if (drag_ == Drag::Pending) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      // 더블클릭: 고른 그룹 안으로 들어가 그 안의 것을 고른다. 빈 곳 더블클릭은 맨 위로 나온다.
      if (press_double_) {
        const editor::Scene& sc = ed_.scene();
        if (press_node_ && sc.get(press_node_) && !sc.get(press_node_)->children.empty()) {
          entered_ = press_node_;
          Hit h;
          pick_at(press_.x, press_.y, &h);
          press_node_ = selectable(h.id);
        }
      }
      if (!press_node_ && !press_shift_ && !press_ctrl_) entered_ = 0;  // 빈 곳을 누르면 그룹 밖으로
      // 노드가 없는 자리에서 도시를 누르면 도시를 통째로 고른다
      if (!press_node_ && !press_shift_ && !press_ctrl_ && city_hit(press_)) ed_.run("city.select", Json::object());
      else click_select(press_node_, press_shift_, press_ctrl_);
      drag_ = Drag::None;
    } else if (dist2(m, press_) > kDragPx * kDragPx) {
      if (press_node_) {
        // 고르지 않은 것을 끌면 그것을 골라서 옮긴다
        const auto& sel = ed_.selection();
        if (std::find(sel.begin(), sel.end(), press_node_) == sel.end()) click_select(press_node_, press_shift_, false);
        if (selection_locked()) {
          drag_ = Drag::None;  // 잠긴 것은 끌어도 안 움직인다
        } else {
          surface_begin(press_);
          surface_drag(m);
        }
      } else {
        drag_ = Drag::Marquee;
      }
    }
  }
  if (drag_ == Drag::Marquee && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    marquee_select(press_, m, press_shift_, press_ctrl_);
    drag_ = Drag::None;
  }
  if (drag_ == Drag::Gizmo) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      end_edit(false);
      drag_ = Drag::None;
      gizmo_active_ = kNone;
      modal_text_.clear();
    } else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || ImGui::IsKeyPressed(ImGuiKey_LeftCtrl) ||
               ImGui::IsKeyReleased(ImGuiKey_LeftCtrl)) {
      gizmo_drag(m);
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {  // 끌기 중 오른쪽 클릭은 취소
      end_edit(true);
      drag_ = Drag::None;
      gizmo_active_ = kNone;
      modal_text_.clear();
      rmb_used_ = true;
    }
  }
  if (drag_ == Drag::Light) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) light_end(false);
    else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) light_drag(m);
    if (drag_ == Drag::Light && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      light_end(true);
      rmb_used_ = true;
    }
  }
  if (drag_ == Drag::Bone) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) bone_end(false);
    else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) bone_drag(m);
    if (drag_ == Drag::Bone && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      bone_end(true);
      rmb_used_ = true;
    }
  }
  if (drag_ == Drag::Lane) {
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      lane_end(m, true);
      rmb_used_ = true;
    } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      lane_end(m, false);
    }
  }
  if (drag_ == Drag::Curve) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) curve_end(false);
    else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) curve_drag(m, io.KeyShift);
    if (drag_ == Drag::Curve && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      curve_end(true);
      rmb_used_ = true;
    }
  }
  if (drag_ == Drag::Sound) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) sound_end(false);
    else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) sound_drag(m);
    if (drag_ == Drag::Sound && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      sound_end(true);
      rmb_used_ = true;
    }
  }
  if (drag_ == Drag::Collider) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) collider_end(false);
    else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) collider_drag(m);
    if (drag_ == Drag::Collider && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      collider_end(true);
      rmb_used_ = true;
    }
  }
  if (drag_ == Drag::Surface) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      end_edit(false);
      drag_ = Drag::None;
      modal_text_.clear();
    } else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) {
      surface_drag(m);
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      end_edit(true);
      drag_ = Drag::None;
      modal_text_.clear();
      rmb_used_ = true;
    }
  }
}

// 게임을 시작하는 자리: 씬의 첫 카메라 노드. 없으면 3D 뷰의 처음 카메라 그대로
void Viewport::look_through_camera_node() {
  camera_ = ViewCamera{};
  const editor::Scene& sc = ed_.scene();
  for (const NodeId id : sc.with("camera")) {
    const Node& n = *sc.get(id);
    if (!n.components["camera"].is_obj()) continue;
    const xf::Affine w = editor::node_world(sc, id);
    const DVec3 f = w.vector({0, 0, -1});
    if (xf::length(f) < 1e-9) continue;
    const DVec3 d = xf::normalize(f);
    camera_.fov_deg = float(std::clamp(n.components["camera"].num("fov", 60), 10.0, 120.0));
    camera_.pitch = std::clamp(std::asin(std::clamp(-d.y, -1.0, 1.0)) / xf::kDeg, -89.0, 89.0);
    camera_.yaw = std::fmod(std::atan2(-d.x, -d.z) / xf::kDeg + 360.0, 360.0);
    camera_.distance = ViewCamera::kMinDistance;
    camera_.target = w.t + camera_.forward() * camera_.distance;
    return;
  }
}

void Viewport::update(ViewRect view, bool hovered, float display_w, float display_h) {
  view_ = view;
  display_w_ = std::max(1.0f, display_w);
  display_h_ = std::max(1.0f, display_h);
  // 고른 것이 지워지면 선택만 보기도 정리
  for (auto it = isolated_.begin(); it != isolated_.end();)
    it = ed_.scene().get(*it) ? std::next(it) : isolated_.erase(it);
  if (modal_ != Modal::None && ed_.selection().empty()) modal_finish(true);
  // 다른 것을 고르면 요소 편집을 끝낸다
  if (elem_mode_ != ElemMode::Off && (ed_.selection().size() != 1 || ed_.selection()[0] != elem_node_)) set_elem_mode(ElemMode::Off);
  // 월드 셀: 카메라 둘레만 올리고 LOD·원점을 고친다 (C3c)
  editor::World& world = ed_.world();
  world.set_offset(world_origin);
  std::array<DVec3, editor::kPlayViews> eyes{};  // 나눈 화면의 카메라 둘레도 올린다
  const int views = split_views();
  for (int i = 1; i < views; ++i) eyes[size_t(i - 1)] = ed_.play().more[size_t(i - 1)].eye;
  world.update(ed_.scene(), &ed_.city_model(), camera_.target, ed_.settings(), std::span(eyes).first(size_t(views - 1)));
  ed_.view().cell_x = int(world.origin().first);
  ed_.view().cell_z = int(world.origin().second);
  if (world.origin_moves() != origin_moves_seen_) {
    origin_moves_seen_ = world.origin_moves();
    if (ed_.settings().flag("world_origin_notice", true))
      ed_.notify("info", "원점을 셀 " + cell_key(world.origin().first, world.origin().second) + "로 옮김", "world");
  }
  const bool coarse = world.precision_mm() > editor::World::kPrecisionWarnMm;
  if (coarse != precision_warned_) {
    precision_warned_ = coarse;
    if (coarse) {
      char b[160];
      std::snprintf(b, sizeof b, "정밀도 경고: 편집 원점에서 %.0f m 떨어진 셀까지 올라와 정점 위치가 %.2f mm 단위로 거칠다",
                    world.farthest(), world.precision_mm());
      ed_.notify("warn", b, "world");
    }
  }
  // 예산을 넘은 셀·GPU 메모리를 알린다 (425)
  ed_.check_budgets();
  hovered_view_ = hovered || (view.contains(ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y) && drag_ != Drag::None);
  // 플레이 (C3d): 시작하면 카메라를 떠 두고, 끝나면 돌린다. 시작은 명령·키·막대 어디서든 올 수 있다.
  const bool playing = ed_.playing();
  if (playing && !play_ui_.was_active) {
    play_ui_.was_active = true;
    play_ui_.saved = camera_;
    if (modal_ != Modal::None) modal_finish(true);
  } else if (!playing && play_ui_.was_active) {
    play_ui_.was_active = false;
    play_ui_.asking = false;
    camera_ = play_ui_.saved;
  }
  bool person_driving = false;
  if (fly_.active) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) stop_flythrough(false);
    else fly_step(double(ImGui::GetIO().DeltaTime));
  } else if (playing) {
    const editor::PlayInfo& pi = ed_.play();
    person_driving = (pi.mode == "walk" || pi.mode == "fly" || pi.mode == "game") && !pi.paused && !play_ui_.asking;
    play_frame(hovered);
  } else if (!game_mode) {
    camera_input(hovered);
  } else if (ed_.scene().name() != game_scene_) {
    game_scene_ = ed_.scene().name();
    look_through_camera_node();
  }
  pad_ = {};  // 비행 기록처럼 카메라를 쓰지 않는 동안 온 것은 버린다
  look_x_ = look_y_ = 0;
  ed_.view_eye = camera_.eye();
  ed_.view_right = camera_.right();
  ed_.view_forward = camera_.forward();
  ed_.sockets_tick();  // 소켓에 붙은 노드가 겉면(뼈대 포즈)을 따라간다
  ed_.audio_tick();  // 듣는 자리 = 카메라
  ed_.nav_tick(double(ImGui::GetIO().DeltaTime));  // 길 찾기 칸·군중 미리보기
  if (game_mode) return;
  if (!person_driving) handle_mouse(hovered);
  if (overlays_on()) draw_overlays();
  draw_play_bar();
  draw_play_stop_window();
  if (html_chrome) draw_elem_window();
  else draw_toolbar();
  draw_goto_popup();
  draw_shot_popup();
}

// ---------------- 그리기 ----------------

void Viewport::draw_cull_frustum(ImDrawList* dl) const {
  if (!cull_frozen_) return;
  const Camera& c = *cull_frozen_;
  const DVec3 eye = c.eye - world_origin;
  DVec3 f = c.target - c.eye;
  const double fl = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
  if (fl <= 0) return;
  f = {f.x / fl, f.y / fl, f.z / fl};
  const DVec3 up{c.up.x, c.up.y, c.up.z};
  DVec3 r = xf::normalize(xf::cross(f, up));
  const DVec3 u = xf::cross(r, f);
  const double d = std::max(20.0, std::min(400.0, camera_.distance * 1.5));
  const double h = c.ortho ? c.ortho_height * 0.5 : std::tan(double(c.fov_y) * 0.5) * d;
  const double w = h * double(c.view_aspect > 0 ? c.view_aspect : 1.6f);
  const ImU32 col = IM_COL32(255, 150, 40, 230);
  DVec3 corner[4];
  for (int i = 0; i < 4; ++i) {
    const double sx = (i == 0 || i == 3) ? -1 : 1, sy = i < 2 ? 1 : -1;
    const DVec3 base = c.ortho ? eye + r * (w * sx) + u * (h * sy) : eye;
    corner[i] = eye + f * d + r * (w * sx) + u * (h * sy);
    draw_line(dl, base, corner[i], col, 1.5f);
  }
  for (int i = 0; i < 4; ++i) draw_line(dl, corner[i], corner[(i + 1) % 4], col, 1.5f);
}

bool Viewport::overlays_on() const { return !game_mode && !(ed_.play().mode == "game" && !ed_.play().paused); }

std::array<ImU32, 3> Viewport::outline_colors() { return {kHover, kSelected, kActive}; }

NodeId Viewport::hover_shown() const {
  if (!hovered_ || drag_ != Drag::None || modal_ != Modal::None) return 0;
  const auto& sel = ed_.selection();
  return std::find(sel.begin(), sel.end(), hovered_) == sel.end() ? hovered_ : 0;
}

void Viewport::outlined(std::vector<Outlined>& out) const {
  out.clear();
  if (!overlays_on()) return;
  const editor::Scene& sc = ed_.scene();
  const auto& sel = ed_.selection();
  auto add = [&](NodeId root, int kind) {
    for (NodeId id : sc.subtree(root)) out.push_back({id, kind});
  };
  if (const NodeId h = hover_shown()) add(h, 1);
  for (NodeId id : sel) add(id, id == sel.back() ? 3 : 2);
  // 부모와 자식을 같이 골라 겹치면 센 갈래 하나만 남긴다
  std::sort(out.begin(), out.end(), [](const Outlined& a, const Outlined& b) { return a.id != b.id ? a.id < b.id : a.kind > b.kind; });
  out.erase(std::unique(out.begin(), out.end(), [](const Outlined& a, const Outlined& b) { return a.id == b.id; }), out.end());
}

uint64_t Viewport::outline_key() const {
  uint64_t h = 1469598103934665603ull;
  auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
  mix(overlays_on());
  mix(hover_shown());
  for (NodeId id : ed_.selection()) mix(id);
  mix(~0ull);
  for (NodeId id : isolated_) mix(id);
  return h;
}

void Viewport::draw_overlays() {
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  dl->PushClipRect({view_.x, view_.y}, {view_.x + view_.w, view_.y + view_.h}, true);
  draw_cull_frustum(dl);
  const editor::Scene& sc = ed_.scene();
  const Json& st = ed_.settings();

  // 고른 노드의 메시 소켓: 점, 법선 짧은 선, 이름
  for (NodeId id : ed_.selection()) {
    const editor::Node* n = sc.get(id);
    if (!n || !n->components["sockets"].is_obj()) continue;
    for (const auto& s : editor::sockets::world_sockets(sc, id)) {
      if (!s.valid) continue;
      const double len = std::max(0.05, camera_.distance * 0.04);
      draw_line(dl, s.point, s.point + s.normal * len, IM_COL32(123, 147, 255, 230), 2.0f);
      float sx, sy;
      double depth = 0;
      if (!camera_.project(s.point, view_, &sx, &sy, &depth)) continue;
      dl->AddCircleFilled({sx, sy}, 4.0f, IM_COL32(123, 147, 255, 255));
      dl->AddCircle({sx, sy}, 5.5f, IM_COL32(20, 22, 30, 200), 0, 1.5f);
      dl->AddText({sx + 8, sy - 8}, IM_COL32(220, 226, 255, 240), s.name.c_str());
    }
  }

  // 셀 경계와 번호 (땅 위)
  if (st.flag("show_cells", false)) {
    const DVec3 t = camera_.target + world_origin;
    const CellPos c = to_cell(t.x, t.z);
    const int n = int(std::clamp(camera_.distance / kCellSize * 2.0 + 2.0, 2.0, 12.0));
    const double y = -world_origin.y;
    for (int i = -n; i <= n + 1; ++i) {
      const double wx = double(c.cx + i) * kCellSize - world_origin.x;
      const double wz = double(c.cz + i) * kCellSize - world_origin.z;
      const double z0 = double(c.cz - n) * kCellSize - world_origin.z, z1 = double(c.cz + n + 1) * kCellSize - world_origin.z;
      const double x0 = double(c.cx - n) * kCellSize - world_origin.x, x1 = double(c.cx + n + 1) * kCellSize - world_origin.x;
      draw_line(dl, {wx, y, z0}, {wx, y, z1}, IM_COL32(255, 255, 0, 110), 1.5f);
      draw_line(dl, {x0, y, wz}, {x1, y, wz}, IM_COL32(255, 255, 0, 110), 1.5f);
    }
    for (int i = -n; i <= n; ++i)
      for (int j = -n; j <= n; ++j) {
        const DVec3 center{double(c.cx + i) * kCellSize + kCellSize * 0.5 - world_origin.x, y,
                           double(c.cz + j) * kCellSize + kCellSize * 0.5 - world_origin.z};
        ImVec2 p;
        double depth = 0;
        float sx, sy;
        if (!camera_.project(center, view_, &sx, &sy, &depth) || (!camera_.ortho && depth > camera_.distance * 4)) continue;
        p = {sx, sy};
        if (!view_.contains(p.x, p.y)) continue;
        std::string label = cell_key(c.cx + i, c.cz + j);
        ImU32 col = IM_COL32(255, 255, 120, 230);
        auto it = ed_.world().cells().find({c.cx + i, c.cz + j});
        if (it != ed_.world().cells().end()) {
          const editor::WorldCell& wc = it->second;
          if (wc.state == editor::WorldCell::State::Loaded) {
            label += " L" + std::to_string(wc.lod);
            col = wc.lod == 0 ? IM_COL32(120, 235, 130, 240) : wc.lod == 1 ? IM_COL32(240, 220, 90, 240) : IM_COL32(245, 160, 70, 240);
          } else {
            label += wc.state == editor::WorldCell::State::Queued ? " 기다림" : " 내림";
            col = IM_COL32(170, 170, 180, 220);
          }
          if (wc.over_budget) col = IM_COL32(255, 90, 90, 255);
        }
        text_shadowed(dl, p, col, label);
      }
  }

  // 곡선: 선과 조절점 (고른 곡선은 주황)
  for (const NodeId id : sc.with("curve")) {
    const Node& n = *sc.get(id);
    if (!n.components["curve"].is_obj() || !node_visible(id)) continue;
    const xf::Affine w = node_world(sc, id);
    const bool on = std::find(ed_.selection().begin(), ed_.selection().end(), id) != ed_.selection().end();
    const ImU32 col = on ? IM_COL32(255, 170, 40, 255) : IM_COL32(80, 220, 255, 220);
    const auto pts = editor::curve_points(n);
    for (size_t i = 1; i < pts.size(); ++i) draw_line(dl, w.point(pts[i - 1]), w.point(pts[i]), col, on ? 3.0f : 2.0f);
    const Json& cps = n.components["curve"]["points"];
    if (!cps.is_arr()) continue;
    for (auto& q : cps.arr()) {
      if (!q.is_arr() || q.size() != 3) continue;
      ImVec2 sp;
      if (to_screen(w.point({q[0].as_num(), q[1].as_num(), q[2].as_num()}), &sp)) dl->AddCircleFilled(sp, on ? 4.5f : 3.0f, col);
    }
  }

  // 마우스 아래(파랑)와 고른 것(주황)의 테두리는 그리개가 화면에 보이는 모양대로 두른다 (outlined, shaders/outline.wgsl).
  // 그려지는 모양이 없는 노드(빈 노드, 데칼, 방출기…)만 여기서 상자로 자리를 보인다: 직접 고르거나 가리켰고 자식에도 모양이 없을 때
  const auto& sel = ed_.selection();
  std::function<bool(NodeId)> shaped = [&](NodeId id) {  // 이 노드나 아래에 그려지는 모양이 있나 (하나 찾으면 멈춘다)
    const Node* n = sc.get(id);
    return n && (!editor::node_shape(*n).empty() || std::any_of(n->children.begin(), n->children.end(), shaped));
  };
  auto marker = [&](NodeId id, ImU32 color, float thick) {
    const Node* n = sc.get(id);
    if (!n || !node_visible(id) || shaped(id)) return;
    const xf::Affine w = node_world(sc, id);
    const auto c = editor::node_local_bounds(*n).corners();
    static const int kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (auto& e : kEdges) draw_line(dl, w.point(c[size_t(e[0])]), w.point(c[size_t(e[1])]), color, thick);
  };
  if (const NodeId h = hover_shown()) marker(h, kHover, 1.5f);
  for (NodeId id : sel) marker(id, id == sel.back() ? kActive : kSelected, id == sel.back() ? 2.5f : 2.0f);

  if (ed_.city_selected() && city_visible()) {
    if (const xf::Box b = city_bounds(); !b.empty()) {
      const auto c = b.corners();
      static const int kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
      for (auto& e : kEdges) draw_line(dl, c[size_t(e[0])], c[size_t(e[1])], kActive, 2.5f);
    }
  }

  // 치수: 고른 것 전체의 가로(x)·깊이(z)·높이(y)
  if (st.flag("show_dimensions", true) && !sel.empty()) {
    const xf::Box b = selection_bounds();
    if (!b.empty()) {
      const DVec3 s = b.size();
      // 멀리서 보면 세 글자가 한자리에 모인다. 앞서 쓴 글자와 겹치면 그 아래 줄로 내린다
      std::array<ImVec4, 3> used;
      size_t used_n = 0;
      auto label = [&](DVec3 a, DVec3 c, const std::string& text) {
        draw_line(dl, a, c, IM_COL32(255, 255, 255, 120), 1.0f);
        ImVec2 p;
        if (!to_screen((a + c) * 0.5, &p)) return;
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        ImVec2 at{p.x + 3, p.y - 8};
        for (size_t tries = 0; tries < used_n; ++tries)
          for (size_t i = 0; i < used_n; ++i) {
            const ImVec4& u = used[i];
            if (at.x < u.z && at.x + size.x > u.x && at.y < u.w && at.y + size.y > u.y) at.y = u.w;
          }
        if (used_n < used.size()) used[used_n++] = {at.x, at.y, at.x + size.x, at.y + size.y};
        text_shadowed(dl, at, kWhite, text);
      };
      label({b.lo.x, b.lo.y, b.hi.z}, {b.hi.x, b.lo.y, b.hi.z}, "가로 " + fmt("%.2f m", s.x));
      label({b.hi.x, b.lo.y, b.lo.z}, {b.hi.x, b.lo.y, b.hi.z}, "깊이 " + fmt("%.2f m", s.z));
      label({b.hi.x, b.lo.y, b.hi.z}, {b.hi.x, b.hi.y, b.hi.z}, "높이 " + fmt("%.2f m", s.y));
    }
  }

  // 3D 커서
  {
    ImVec2 p;
    if (to_screen(ed_.cursor, &p)) {
      dl->AddCircle(p, 7, IM_COL32(255, 80, 80, 220), 16, 1.5f);
      dl->AddCircle(p, 7, IM_COL32(255, 255, 255, 220), 16, 0.8f);
      dl->AddLine({p.x - 11, p.y}, {p.x - 4, p.y}, kWhite);
      dl->AddLine({p.x + 4, p.y}, {p.x + 11, p.y}, kWhite);
      dl->AddLine({p.x, p.y - 11}, {p.x, p.y - 4}, kWhite);
      dl->AddLine({p.x, p.y + 4}, {p.x, p.y + 11}, kWhite);
    }
  }

  // 거리 재기
  if (tool_ == Tool::Measure || !measure_.empty()) {
    for (const DVec3& q : measure_) {
      ImVec2 p;
      if (to_screen(q, &p)) dl->AddCircleFilled(p, 4, kHot);
    }
    if (measure_.size() == 1 && tool_ == Tool::Measure && hovered_view_) {
      const ImVec2 m = ImGui::GetIO().MousePos;
      std::optional<DVec3> p = snap_point_near(m, {});
      const DVec3 q = p ? *p : surface_at(m.x, m.y, {}).point;
      draw_line(dl, measure_[0], q, IM_COL32(255, 220, 60, 160), 1.5f);
      ImVec2 s;
      if (to_screen(q, &s)) text_shadowed(dl, {s.x + 10, s.y - 18}, kHot, fmt("%.3f m", xf::length(q - measure_[0])));
    }
    if (measure_.size() == 2) {
      draw_line(dl, measure_[0], measure_[1], kHot, 2.0f);
      const DVec3 d = measure_[1] - measure_[0];
      ImVec2 s;
      if (to_screen((measure_[0] + measure_[1]) * 0.5, &s))
        text_shadowed(dl, {s.x + 6, s.y - 18}, kHot,
                      fmt("%.3f m", xf::length(d)) + "  (x " + fmt("%.2f", d.x) + ", y " + fmt("%.2f", d.y) + ", z " +
                          fmt("%.2f", d.z) + ")");
    }
  }
  // 점에 붙음 표시
  if (snapped_marker_) {
    ImVec2 p;
    if (to_screen(*snapped_marker_, &p)) outline_rect(dl, {p.x - 6, p.y - 6}, {p.x + 6, p.y + 6}, kHot, 2.0f);
  } else if ((st.flag("snap_points", false) || tool_ != Tool::Select) && hovered_view_ && drag_ == Drag::None &&
             tool_ != Tool::Select) {
    ImVec2 s;
    if (snap_point_near(ImGui::GetIO().MousePos, {}, &s)) outline_rect(dl, {s.x - 5, s.y - 5}, {s.x + 5, s.y + 5}, kHot, 1.5f);
  }

  // 광원 표시·범위·원뿔·방향 손잡이
  if (elem_mode_ == ElemMode::Off && city_tool_ == CityTool::Off) {
    light_draw(dl);
    volume_draw(dl);
    collider_draw(dl);
    joint_draw(dl);
    sound_draw(dl);
    curve_draw(dl);
    nav_draw(dl);
    bone_draw(dl);
  }

  // 기즈모
  if (!sel.empty() && tool_ == Tool::Select && modal_ == Modal::None && drag_ != Drag::Surface && !selection_locked()) {
    const DVec3 c = pivot_point();
    const xf::M3 axes = gizmo_axes();
    const double L = gizmo_world_size();
    ImVec2 sc2;
    if (to_screen(c, &sc2)) {
      const int hot = drag_ == Drag::Gizmo ? gizmo_active_ : gizmo_hover_;
      if (gizmo_mode_ == GizmoMode::Rotate) {
        for (int i = 0; i < 3; ++i) {
          const DVec3 u = axes.col((i + 1) % 3), v = axes.col((i + 2) % 3);
          const ImU32 col = hot == kAxisX + i ? kHot : kAxisColor[i];
          for (int k = 0; k < 48; ++k) {
            const double a0 = k * 2.0 * xf::kPiD / 48, a1 = (k + 1) * 2.0 * xf::kPiD / 48;
            const DVec3 p0 = c + (u * std::cos(a0) + v * std::sin(a0)) * L, p1 = c + (u * std::cos(a1) + v * std::sin(a1)) * L;
            // 뒤쪽 반은 옅게
            const bool back = xf::dot((p0 + p1) * 0.5 - c, camera_.forward()) > 0;
            draw_line(dl, p0, p1, back ? (col & 0x00FFFFFF) | 0x50000000 : col, hot == kAxisX + i ? 3.0f : 2.0f);
          }
        }
        dl->AddCircle(sc2, kGizmoPx * 1.18f, hot == kViewRing ? kHot : IM_COL32(220, 220, 220, 160), 64, 1.5f);
        if (drag_ == Drag::Gizmo) {
          dl->AddLine(sc2, ImGui::GetIO().MousePos, IM_COL32(255, 255, 255, 140), 1.0f);
          text_shadowed(dl, {sc2.x + 12, sc2.y + 12}, kWhite, fmt("%.1f°", drag_angle_));
        }
      } else {
        for (int i = 0; i < 3; ++i) {
          const DVec3 e = c + axes.col(i) * L;
          const ImU32 col = hot == kAxisX + i ? kHot : kAxisColor[i];
          draw_line(dl, c, e, col, hot == kAxisX + i ? 3.5f : 2.5f);
          ImVec2 se;
          if (!to_screen(e, &se)) continue;
          if (gizmo_mode_ == GizmoMode::Move) {
            const float dx = se.x - sc2.x, dy = se.y - sc2.y, len = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
            const float ux = dx / len, uy = dy / len;
            dl->AddTriangleFilled({se.x + ux * 12, se.y + uy * 12}, {se.x - uy * 5, se.y + ux * 5}, {se.x + uy * 5, se.y - ux * 5}, col);
          } else {
            dl->AddRectFilled({se.x - 5, se.y - 5}, {se.x + 5, se.y + 5}, col);
          }
        }
        if (gizmo_mode_ == GizmoMode::Move)
          for (int i = 0; i < 3; ++i) {
            const DVec3 u = axes.col((i + 1) % 3), v = axes.col((i + 2) % 3);
            ImVec2 p0, p1, p2, p3;
            if (to_screen(c + (u * 0.2 + v * 0.2) * L, &p0) && to_screen(c + (u * 0.4 + v * 0.2) * L, &p1) &&
                to_screen(c + (u * 0.4 + v * 0.4) * L, &p2) && to_screen(c + (u * 0.2 + v * 0.4) * L, &p3)) {
              const ImU32 col = hot == kPlaneX + i ? kHot : ((kAxisColor[i] & 0x00FFFFFF) | 0x90000000);
              dl->AddQuadFilled(p0, p1, p2, p3, col);
            }
          }
        dl->AddCircleFilled(sc2, 6, hot == kCenter ? kHot : IM_COL32(230, 230, 230, 200));
      }
    }
  }
  // 사각형 고르기
  if (drag_ == Drag::Marquee) {
    const ImVec2 m = ImGui::GetIO().MousePos;
    dl->AddRectFilled(press_, m, IM_COL32(90, 150, 255, 40));
    outline_rect(dl, press_, m, IM_COL32(120, 180, 255, 220), 1.0f);
  }
  // 하는 일 글
  if (!modal_text_.empty()) text_shadowed(dl, {view_.x + 12, view_.y + view_.h - 28}, kWhite, modal_text_);
  if (tool_ == Tool::Measure)
    text_shadowed(dl, {view_.x + 12, view_.y + view_.h - 48}, kHot, "거리 재기: 두 점을 클릭 (Esc로 끝)");
  if (tool_ == Tool::PivotPick)
    text_shadowed(dl, {view_.x + 12, view_.y + view_.h - 48}, kHot, "피벗: 꼭짓점이나 표면을 클릭 (Esc로 취소)");
  if (look_active_ && rmb_used_)
    text_shadowed(dl, {view_.x + 12, view_.y + view_.h - 28}, kWhite,
                  "날기 " + fmt("%.0f m/s", camera_.fly_meters_per_second()) + " (휠로 빠르기, Shift 빠르게)");
  // 오른쪽 아래: 카메라 자리 (월드 좌표와 셀). HTML 에디터는 자기 상태 줄에 보인다(view.state)
  if (!html_chrome) {
    const DVec3 w = camera_.target + world_origin;
    const CellPos c = to_cell(w.x, w.z);
    const std::string s = std::string(camera_.ortho ? "평면도  " : "") + "셀 " + cell_key(c.cx, c.cz) + "  월드 " +
                          fmt("%.1f", w.x) + ", " + fmt("%.1f", w.y) + ", " + fmt("%.1f", w.z);
    const ImVec2 size = ImGui::CalcTextSize(s.c_str());
    text_shadowed(dl, {view_.x + view_.w - size.x - 10, view_.y + view_.h - size.y - 8}, IM_COL32(220, 220, 220, 200), s);
  }
  if (elem_mode_ != ElemMode::Off) elem_draw(dl);
  if (city_tool_ != CityTool::Off) city_draw(dl);
  dl->PopClipRect();
}

void Viewport::draw_elem_window() {
  if (elem_mode_ == ElemMode::Off) return;
  ImGui::SetNextWindowPos({view_.x + 8, view_.y + 8});
  ImGui::SetNextWindowBgAlpha(0.9f);
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus;
  if (ImGui::Begin("##elemtools", nullptr, flags)) elem_toolbar();
  ImGui::End();
}

void Viewport::draw_toolbar() {
  ImGui::SetNextWindowPos({view_.x + 8, view_.y + 8});
  ImGui::SetNextWindowSizeConstraints({0, 0}, {std::max(200.0f, view_.w - 16), FLT_MAX});
  ImGui::SetNextWindowBgAlpha(0.78f);
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus;
  if (!ImGui::Begin("##viewtools", nullptr, flags)) {
    ImGui::End();
    return;
  }
  const Json& st = ed_.settings();
  const float limit = std::max(200.0f, view_.w - 40);
  float used = 0;
  auto flow = [&](float w) {  // 다음 칸이 들어가면 같은 줄에
    if (used > 0 && used + w < limit) ImGui::SameLine();
    else used = 0;
    used += w + ImGui::GetStyle().ItemSpacing.x;
  };
  auto set = [&](const char* key, Json v) {
    Json a = Json::object();
    a.set(key, std::move(v));
    std::string error;
    ed_.run("settings.set", a, "editor", &error);
  };
  auto toggle_button = [&](const char* label, bool on, const char* tip) {
    const float w = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
    flow(w);
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool pressed = ImGui::Button(label);
    if (on) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
    return pressed;
  };
  // 기즈모 모드
  if (toggle_button("이동", gizmo_mode_ == GizmoMode::Move, "이동 기즈모 (G: 키로 옮기기)")) gizmo_mode_ = GizmoMode::Move;
  if (toggle_button("회전", gizmo_mode_ == GizmoMode::Rotate, "회전 기즈모 (R: 키로 돌리기)")) gizmo_mode_ = GizmoMode::Rotate;
  if (toggle_button("크기", gizmo_mode_ == GizmoMode::Scale, "크기 기즈모 (S: 키로 키우기)")) gizmo_mode_ = GizmoMode::Scale;
  const bool local = st.str("gizmo_space", "world") == "local";
  if (toggle_button(local ? "축: 지역" : "축: 월드", local, "기즈모 방향: 월드 축 또는 고른 것의 축")) set("gizmo_space", local ? "world" : "local");
  const bool each = st.str("gizmo_pivot", "median") == "individual";
  if (toggle_button(each ? "중심: 각자" : "중심: 가운데", each, "여럿을 돌리고 키울 때: 모두의 가운데 또는 각자 피벗"))
    set("gizmo_pivot", each ? "median" : "individual");
  // 붙이기
  const bool snap = st.flag("snap", false);
  if (toggle_button("붙이기", snap, "격자에 붙이기 (끄는 동안 Ctrl을 누르면 반대로)")) set("snap", !snap);
  auto step = [&](const char* id, const char* key, double def, const char* tip) {
    flow(58);
    ImGui::SetNextItemWidth(58);
    double v = st.num(key, def);
    if (ImGui::InputDouble(id, &v, 0, 0, "%.3g", ImGuiInputTextFlags_EnterReturnsTrue) && v > 0) set(key, v);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
  };
  step("##snap_move", "snap_move", 1.0, "이동 격자 간격 (m)");
  step("##snap_rotate", "snap_rotate", 15.0, "회전 간격 (도)");
  step("##snap_scale", "snap_scale", 0.1, "크기 간격");
  const bool surface = st.flag("snap_surface", false);
  if (toggle_button("표면에 세우기", surface, "끌어 옮길 때 아래 표면의 기울기대로 세운다")) set("snap_surface", !surface);
  const bool points = st.flag("snap_points", false);
  if (toggle_button("점에 붙이기", points, "다른 물체의 꼭짓점·모서리·면 가운데에 붙인다")) set("snap_points", !points);
  const bool colliders = st.flag("show_colliders", false);
  if (toggle_button("충돌체", colliders, "물리 충돌체 선을 보이고, 고른 몸체의 충돌체 크기 손잡이를 준다"))
    set("show_colliders", !colliders);
  const bool road_snap = st.flag("snap_city", false);
  if (toggle_button("도로에 붙이기", road_snap, "끌어 옮길 때 도로 가운데·차로·가장자리·보도에 붙인다 (방식은 도시 패널)"))
    set("snap_city", !road_snap);
  // 고르기
  const bool group = st.str("select_mode", "object") == "group";
  if (toggle_button(group ? "고르기: 그룹" : "고르기: 물체", group, "클릭하면 맨 위 그룹을 고를지, 안쪽 물체를 고를지"))
    set("select_mode", group ? "object" : "group");
  {
    static const char* kFilters[] = {"all", "mesh", "light", "camera", "collider", "sound", "empty"};
    static const char* kFilterNames[] = {"모두", "메시만", "광원만", "카메라만", "충돌체만", "소리만", "빈 노드만"};
    const std::string cur = st.str("pick_filter", "all");
    int idx = 0;
    for (int i = 0; i < 7; ++i)
      if (cur == kFilters[i]) idx = i;
    flow(96);
    ImGui::SetNextItemWidth(96);
    if (ImGui::BeginCombo("##pick", kFilterNames[idx])) {
      for (int i = 0; i < 7; ++i)
        if (ImGui::Selectable(kFilterNames[i], i == idx)) set("pick_filter", kFilters[i]);
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("고를 수 있는 것");
  }
  {
    static const char* kModes[] = {"lit", "unlit", "wireframe", "normals", "lod"};
    static const char* kModeNames[] = {"빛", "빛 없이", "선", "법선", "LOD"};
    const int idx = lod_view() ? 4 : render_mode();
    flow(82);
    ImGui::SetNextItemWidth(82);
    if (ImGui::BeginCombo("##mode", kModeNames[idx])) {
      for (int i = 0; i < 5; ++i)
        if (ImGui::Selectable(kModeNames[i], i == idx)) set("view_mode", kModes[i]);
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("보기 방식");
  }
  const bool cells = st.flag("show_cells", false);
  if (toggle_button("셀", cells, "월드 셀 경계와 번호")) set("show_cells", !cells);
  const bool dims = st.flag("show_dimensions", true);
  if (toggle_button("치수", dims, "고른 것의 가로·깊이·높이")) set("show_dimensions", !dims);
  if (toggle_button("재기", tool_ == Tool::Measure, "두 점 사이 거리 (M)")) {
    tool_ = tool_ == Tool::Measure ? Tool::Select : Tool::Measure;
    measure_.clear();
  }
  if (toggle_button("평면도", camera_.ortho, "위에서 본 평면도 (T)")) camera_.ortho = !camera_.ortho;
  if (toggle_button("고른 것만", !isolated_.empty(), "고른 것만 보기 (Shift+H)")) {
    std::string error;
    ed_.run("view.isolate", Json::object(), "editor", &error);
    if (!error.empty()) ed_.notify("info", error, "view");
  }
  if (toggle_button("가기…", goto_open_, "월드 좌표나 셀 번호로 가기")) goto_open_ = !goto_open_;
  if (toggle_button("화면 저장…", shot_open_, "지금 그림을 정한 해상도로 PNG로 남긴다")) shot_open_ = !shot_open_;
  flow(80);
  elem_toolbar();
  city_toolbar();
  ImGui::End();
}

void Viewport::draw_goto_popup() {
  if (!goto_open_) return;
  ImGui::SetNextWindowPos({view_.x + 8, view_.y + 90}, ImGuiCond_Appearing);
  if (!ImGui::Begin("좌표로 가기", &goto_open_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
    ImGui::End();
    return;
  }
  ImGui::RadioButton("월드 좌표 x, y, z", &goto_kind_, 0);
  ImGui::SameLine();
  ImGui::RadioButton("셀 번호 cx, cz", &goto_kind_, 1);
  ImGui::SetNextItemWidth(260);
  bool go = ImGui::InputText("##goto", goto_text_, sizeof goto_text_, ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  go = ImGui::Button("가기") || go;
  if (go) {
    std::vector<double> nums;
    const char* p = goto_text_;
    while (*p) {
      char* end = nullptr;
      const double v = std::strtod(p, &end);
      if (end != p) {
        nums.push_back(v);
        p = end;
      } else {
        ++p;
      }
    }
    Json a = Json::object();
    Json arr = Json::array();
    if (goto_kind_ == 1 && nums.size() >= 2) {
      arr.push(std::floor(nums[0]));
      arr.push(std::floor(nums[1]));
      a.set("cell", std::move(arr));
    } else if (goto_kind_ == 0 && nums.size() >= 2) {
      arr.push(nums[0]);
      arr.push(nums.size() >= 3 ? nums[1] : 0.0);
      arr.push(nums.size() >= 3 ? nums[2] : nums[1]);
      a.set("world", std::move(arr));
    }
    std::string error;
    if (a.size() == 0) error = goto_kind_ == 1 ? "셀 번호 두 개가 필요" : "좌표 세 개(또는 x, z 두 개)가 필요";
    else ed_.run("view.goto", a, "editor", &error);
    if (!error.empty()) ed_.notify("warn", error, "view");
  }
  const DVec3 w = camera_.target + world_origin;
  const CellPos c = to_cell(w.x, w.z);
  ImGui::TextDisabled("지금: 월드 %.1f, %.1f, %.1f · 셀 %s", w.x, w.y, w.z, cell_key(c.cx, c.cz).c_str());
  ImGui::End();
}

void Viewport::draw_shot_popup() {
  if (!shot_open_) return;
  ImGui::SetNextWindowPos({view_.x + 8, view_.y + 90}, ImGuiCond_Appearing);
  if (!ImGui::Begin("화면 저장", &shot_open_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
    ImGui::End();
    return;
  }
  static const int kPresets[][2] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
  for (auto& p : kPresets) {
    const std::string label = std::to_string(p[0]) + "×" + std::to_string(p[1]);
    if (ImGui::Button(label.c_str())) {
      shot_w_ = p[0];
      shot_h_ = p[1];
    }
    ImGui::SameLine();
  }
  if (ImGui::Button("뷰 크기")) {
    shot_w_ = int(view_.w * ImGui::GetIO().DisplayFramebufferScale.x);
    shot_h_ = int(view_.h * ImGui::GetIO().DisplayFramebufferScale.y);
  }
  ImGui::SetNextItemWidth(90);
  ImGui::InputInt("가로", &shot_w_, 0);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(90);
  ImGui::InputInt("세로", &shot_h_, 0);
  shot_w_ = std::clamp(shot_w_, 16, 8192);
  shot_h_ = std::clamp(shot_h_, 16, 8192);
  if (ImGui::Button("저장")) {
    Json a = Json::object();
    a.set("width", double(shot_w_));
    a.set("height", double(shot_h_));
    std::string error;
    Json r = ed_.run("view.screenshot", a, "editor", &error);
    if (!error.empty()) ed_.notify("warn", error, "view");
    else ed_.notify("info", "화면을 저장함: " + r.str("path"), "view");
  }
  ImGui::End();
}

}  // namespace prism::ui

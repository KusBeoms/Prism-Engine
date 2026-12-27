// 에디터 화면 (Dear ImGui). editor_ui.hpp 머리말 참고.
#include "prism/ui/editor_ui.hpp"

#include "prism/editor/anim.hpp"
#include "prism/editor/expr.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh_io.hpp"
#include "prism/world/origin.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>

#include "ui_common.hpp"

namespace prism::ui {
using namespace uc;
namespace {

std::string type_of(const Json& schema, const Json& value) {
  if (schema["type"].is_str()) return schema["type"].as_str();
  if (schema["type"].is_arr())
    for (auto& t : items(schema["type"]))
      if (t.is_str() && t.as_str() != "null") return t.as_str();
  if (value.is_bool()) return "boolean";
  if (value.is_num()) return "number";
  if (value.is_str()) return "string";
  if (value.is_arr()) return "array";
  if (value.is_obj()) return "object";
  return {};
}

std::string short_json(const Json& v) {
  if (v.is_str()) return v.as_str();
  std::string s = v.stringify();
  if (s.size() > 60) s = s.substr(0, 57) + "...";
  return s;
}

// 이어지는 입력(글자 칸)의 임시 글: 칸을 놓을 때만 값이 바뀐다
std::map<ImGuiID, std::string>& drafts() {
  static std::map<ImGuiID, std::string> d;
  return d;
}

FieldEvents text_like(const char* id, const std::string& current, bool mixed, const std::function<bool(const std::string&)>& commit,
                      float width = -FLT_MIN) {
  FieldEvents ev;
  const ImGuiID key = ImGui::GetID(id);
  auto& d = drafts();
  auto it = d.find(key);
  std::string buf = it != d.end() ? it->second : (mixed ? std::string() : current);
  ImGui::SetNextItemWidth(width);
  const bool enter = input_string(id, &buf, ImGuiInputTextFlags_EnterReturnsTrue, mixed ? "여러 값" : nullptr);
  if (ImGui::IsItemActive()) d[key] = buf;
  ev.activated = ImGui::IsItemActivated();
  ev.deactivated = ImGui::IsItemDeactivated();
  if (enter || ImGui::IsItemDeactivatedAfterEdit()) {
    if (commit(buf)) ev.changed = true;
    d.erase(key);
  } else if (ev.deactivated) {
    d.erase(key);
  }
  return ev;
}

// 숫자 칸: 왼쪽 손잡이를 좌우로 끌면 값이 바뀌고(Shift 곱게, Ctrl 크게), 오른쪽 글 칸에는 값이나 식을 넣는다.
// 식은 "+=2", "*2", "x/2+1", "=5", "pi/4"처럼 지금 값(x)에 대해 쓸 수 있다.
bool number_input(const char* id, const char* grip, double* v, double speed, bool integer, double lo, double hi, bool mixed,
                  float width, FieldEvents& ev) {
  ImGui::PushID(id);
  bool changed = false;
  const ImGuiIO& io = ImGui::GetIO();
  const float grip_w = ImGui::CalcTextSize(grip).x + ImGui::GetStyle().FramePadding.x * 2;
  ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
  ImGui::Button(grip, {grip_w, 0});
  ImGui::PopStyleColor();
  if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    ImGui::SetTooltip("좌우로 끌어 바꾸기 (Shift 곱게, Ctrl 크게)");
  ev.activated = ev.activated || ImGui::IsItemActivated();
  ev.deactivated = ev.deactivated || ImGui::IsItemDeactivated();
  if (ImGui::IsItemActive() && io.MouseDelta.x != 0) {
    const double k = (io.KeyShift ? 0.1 : 1.0) * (io.KeyCtrl ? 10.0 : 1.0);
    double nv = *v + double(io.MouseDelta.x) * speed * k;
    if (integer) nv = std::round(nv);
    *v = std::clamp(nv, lo, hi);
    changed = true;
  }
  ImGui::SameLine(0, 1);
  const ImGuiID key = ImGui::GetID("##text");
  auto& d = drafts();
  auto it = d.find(key);
  char shown[64];
  if (mixed) shown[0] = 0;
  else std::snprintf(shown, sizeof shown, integer ? "%.0f" : "%.4g", *v);
  std::string buf = it != d.end() ? it->second : std::string(shown);
  ImGui::SetNextItemWidth(width > 0 ? std::max(20.0f, width - grip_w - 1) : -FLT_MIN);
  const bool enter = input_string("##text", &buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll,
                                  mixed ? "여러 값" : nullptr);
  if (ImGui::IsItemActive()) d[key] = buf;
  ev.activated = ev.activated || ImGui::IsItemActivated();
  ev.deactivated = ev.deactivated || ImGui::IsItemDeactivated();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    ImGui::SetTooltip("값이나 식: +=2, *2, x/2, =5, pi/4");
  if (enter || ImGui::IsItemDeactivatedAfterEdit()) {
    if (auto r = editor::eval_number_expr(buf, *v)) {
      double nv = integer ? std::round(*r) : *r;
      *v = std::clamp(nv, lo, hi);
      changed = true;
    }
    d.erase(key);
  } else if (ImGui::IsItemDeactivated()) {
    d.erase(key);
  }
  ImGui::PopID();
  return changed;
}

double now_seconds() { return ImGui::GetTime(); }

FileDialog& file_dialog() {
  static FileDialog d;
  return d;
}
std::mutex& picked_mutex() {
  static std::mutex m;
  return m;
}
// 고른 파일: "찾기" 단추의 ImGui id → 경로 (다음에 그 칸을 그릴 때 넣는다)
std::map<ImGuiID, std::string>& picked_paths() {
  static std::map<ImGuiID, std::string> p;
  return p;
}


const char* level_icon(const std::string& level) {
  if (level == "error") return "오류";
  if (level == "warn") return "경고";
  return "알림";
}
ImVec4 level_color(const std::string& level) {
  if (level == "error") return kRed;
  if (level == "warn") return kAmber;
  return ImGui::GetStyleColorVec4(ImGuiCol_Text);
}

}  // namespace

// ---------------------------------------------------------------- 스키마 칸

void set_file_dialog(FileDialog dialog) { file_dialog() = std::move(dialog); }
bool has_file_dialog() { return bool(file_dialog()); }

FieldEvents schema_field(const char* id, const Json& schema, Json& value, bool mixed) {
  FieldEvents ev;
  ImGui::PushID(id);
  const std::string type = type_of(schema, value);
  auto track = [&ev] {
    ev.activated = ev.activated || ImGui::IsItemActivated();
    ev.deactivated = ev.deactivated || ImGui::IsItemDeactivated();
  };
  if (schema["enum"].is_arr()) {
    const std::string cur = mixed ? "여러 값" : short_json(value);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##v", cur.c_str())) {
      for (auto& option : items(schema["enum"])) {
        const bool sel = !mixed && option == value;
        if (ImGui::Selectable(short_json(option).c_str(), sel)) {
          value = option;
          ev.changed = true;
        }
      }
      ImGui::EndCombo();
    }
    track();
  } else if (type == "boolean") {
    bool b = value.is_bool() && value.as_bool();
    if (ImGui::Checkbox(mixed ? "여러 값##v" : "##v", &b)) {
      value = b;
      ev.changed = true;
    }
    track();
  } else if (type == "number" || type == "integer") {
    const bool integer = type == "integer";
    double d = value.is_num() ? value.as_num() : schema.num("default", 0.0);
    double lo = -DBL_MAX, hi = DBL_MAX;
    if (schema["minimum"].is_num()) lo = schema["minimum"].as_num();
    if (schema["exclusiveMinimum"].is_num()) lo = schema["exclusiveMinimum"].as_num() + (integer ? 1.0 : 1e-6);
    if (schema["maximum"].is_num()) hi = schema["maximum"].as_num();
    if (schema["exclusiveMaximum"].is_num()) hi = schema["exclusiveMaximum"].as_num() - (integer ? 1.0 : 1e-6);
    const bool bounded = lo > -DBL_MAX && hi < DBL_MAX;
    const double speed = integer ? 0.2 : bounded ? (hi - lo) / 300.0 : std::max(0.01, std::abs(d) * 0.005);
    if (number_input("##v", "<>", &d, speed, integer, lo, hi, mixed, ImGui::GetContentRegionAvail().x, ev)) {
      value = integer ? std::round(d) : d;
      ev.changed = true;
    }
  } else if (type == "string") {
    const bool file = schema.str("x-widget") == "file" && has_file_dialog();
    const ImGuiID pick_id = ImGui::GetID("##pick");
    if (file) {
      std::lock_guard lock(picked_mutex());
      auto& picked = picked_paths();
      if (auto it = picked.find(pick_id); it != picked.end()) {
        if (!it->second.empty()) {
          value = it->second;
          ev.changed = true;
        }
        picked.erase(it);
      }
    }
    const float button = file ? ImGui::CalcTextSize("찾기").x + ImGui::GetStyle().FramePadding.x * 2 : 0.0f;
    const float width = file ? ImGui::GetContentRegionAvail().x - button - ImGui::GetStyle().ItemInnerSpacing.x : -FLT_MIN;
    auto e = text_like("##v", value.is_str() ? value.as_str() : std::string(), mixed, [&](const std::string& s) {
      value = s;
      return true;
    }, width);
    if (file) {
      ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
      if (ImGui::Button("찾기")) {
        file_dialog()(schema.flag("x-save", false), value.is_str() ? value.as_str() : std::string(), [pick_id](std::string path) {
          std::lock_guard lock(picked_mutex());
          picked_paths()[pick_id] = std::move(path);
        });
      }
    }
    ev.changed = ev.changed || e.changed;
    ev.activated = e.activated;
    ev.deactivated = e.deactivated;
  } else if (type == "array" && schema.str("x-widget") == "color") {
    float c[3] = {0.8f, 0.8f, 0.8f};
    if (value.is_arr())
      for (size_t i = 0; i < 3 && i < value.size(); ++i)
        if (value[i].is_num()) c[i] = float(value[i].as_num());
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::ColorEdit3("##v", c, ImGuiColorEditFlags_Float | (mixed ? ImGuiColorEditFlags_NoInputs : 0))) {
      Json a = Json::array();
      for (float x : c) a.push(double(std::clamp(x, 0.0f, 1.0f)));
      value = std::move(a);
      ev.changed = true;
    }
    track();
  } else if (type == "array" && (schema["items"]["type"].str("type") == "number" || schema["items"].str("type") == "number" ||
                                 schema["items"].str("type") == "integer") &&
             schema["minItems"].is_num() && schema["minItems"] == schema["maxItems"] && schema.num("minItems", 0) >= 2 &&
             schema.num("minItems", 0) <= 4) {
    const int n = int(schema.num("minItems", 3));
    double v[4] = {0, 0, 0, 0};
    if (value.is_arr())
      for (int i = 0; i < n && size_t(i) < value.size(); ++i)
        if (value[size_t(i)].is_num()) v[i] = value[size_t(i)].as_num();
    const bool integer = schema["items"].str("type") == "integer";
    static const char* kGrips[4] = {"X", "Y", "Z", "W"};
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float each = (ImGui::GetContentRegionAvail().x - spacing * float(n - 1)) / float(n);
    bool any = false;
    for (int i = 0; i < n; ++i) {
      if (i > 0) ImGui::SameLine(0, spacing);
      const std::string sub = "##c" + std::to_string(i);
      const double speed = std::max(0.01, std::abs(v[i]) * 0.005);
      any = number_input(sub.c_str(), kGrips[i], &v[i], speed, integer, -DBL_MAX, DBL_MAX, mixed, each, ev) || any;
    }
    if (any) {
      Json a = Json::array();
      for (int i = 0; i < n; ++i) a.push(integer ? std::round(v[i]) : v[i]);
      value = std::move(a);
      ev.changed = true;
    }
  } else if (type == "array" && schema["items"].str("type") == "array" && schema["items"]["items"].str("type") == "number" &&
             schema["items"].num("minItems", 0) == 3 && !mixed) {
    // 점 목록 (곡선): 줄마다 x·y·z, 지우기 단추, 끝에 점 더하기
    std::vector<std::array<double, 3>> pts;
    if (value.is_arr())
      for (auto& q : items(value))
        if (q.is_arr() && q.size() == 3) pts.push_back({q[0].as_num(), q[1].as_num(), q[2].as_num()});
    const size_t min_n = size_t(schema.num("minItems", 0));
    bool any = false;
    int remove = -1;
    static const char* kGrips[3] = {"X", "Y", "Z"};
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float del_w = ImGui::GetFrameHeight();
    for (size_t r = 0; r < pts.size(); ++r) {
      ImGui::PushID(int(r));
      const float each = (ImGui::GetContentRegionAvail().x - del_w - spacing * 3) / 3.0f;
      for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine(0, spacing);
        const std::string sub = "##p" + std::to_string(i);
        double& x = pts[r][size_t(i)];
        any = number_input(sub.c_str(), kGrips[i], &x, std::max(0.01, std::abs(x) * 0.005), false, -DBL_MAX, DBL_MAX, false, each, ev) || any;
      }
      ImGui::SameLine(0, spacing);
      ImGui::BeginDisabled(pts.size() <= min_n);
      if (ImGui::Button("x", {del_w, 0})) remove = int(r);
      ImGui::EndDisabled();
      ImGui::PopID();
    }
    if (ImGui::SmallButton("+ 점")) {
      std::array<double, 3> next = pts.empty() ? std::array<double, 3>{0, 0, 0} : pts.back();
      if (pts.size() >= 2)
        for (size_t i = 0; i < 3; ++i) next[i] += pts.back()[i] - pts[pts.size() - 2][i];
      else next[0] += 1;
      pts.push_back(next);
      any = true;
      ev.activated = ev.deactivated = true;
    }
    if (remove >= 0) {
      pts.erase(pts.begin() + remove);
      any = true;
      ev.activated = ev.deactivated = true;
    }
    if (any) {
      Json a = Json::array();
      for (auto& q : pts) a.push(Json::numbers(q.begin(), q.end()));
      value = std::move(a);
      ev.changed = true;
    }
  } else if (type == "array" && schema["items"].str("type") == "string") {
    std::string joined;
    if (value.is_arr())
      for (auto& x : items(value)) joined += (joined.empty() ? "" : ", ") + (x.is_str() ? x.as_str() : x.stringify());
    auto e = text_like("##v", joined, mixed, [&](const std::string& s) {
      Json a = Json::array();
      size_t start = 0;
      for (size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == ',') {
          std::string part = s.substr(start, i - start);
          while (!part.empty() && part.front() == ' ') part.erase(part.begin());
          while (!part.empty() && part.back() == ' ') part.pop_back();
          if (!part.empty()) a.push(part);
          start = i + 1;
        }
      value = std::move(a);
      return true;
    });
    ev.changed = e.changed;
    ev.activated = e.activated;
    ev.deactivated = e.deactivated;
  } else if (type == "object" && schema["properties"].is_obj() && !mixed) {
    if (!value.is_obj()) value = editor::schema_defaults(schema);
    if (ImGui::TreeNodeEx("##obj", ImGuiTreeNodeFlags_DefaultOpen, "%s", schema.str("title", "값").c_str())) {
      for (auto& [k, ps] : members(schema["properties"])) {
        ImGui::TextUnformatted(ps.str("title", k).c_str());
        help_marker(ps.str("description"));
        Json sub = value.has(k) ? value[k] : ps["default"];
        auto e = schema_field(k.c_str(), ps, sub);
        if (e.changed) {
          value.set(k, std::move(sub));
          ev.changed = true;
        }
        ev.activated = ev.activated || e.activated;
        ev.deactivated = ev.deactivated || e.deactivated;
      }
      ImGui::TreePop();
    }
  } else {
    // 그 밖: JSON 글로 고친다
    auto e = text_like("##v", value.is_null() ? std::string() : value.stringify(), mixed, [&](const std::string& s) {
      if (s.empty()) {
        value = nullptr;
        return true;
      }
      if (!Json::valid(s)) return false;
      value = Json::parse(s);
      return true;
    });
    ev.changed = e.changed;
    ev.activated = e.activated;
    ev.deactivated = e.deactivated;
  }
  ImGui::PopID();
  return ev;
}

bool schema_form(const Json& schema, Json& value, std::map<std::string, std::vector<editor::SchemaIssue>>* issues) {
  bool changed = false;
  if (!value.is_obj()) value = Json::object();
  if (!schema["properties"].is_obj() || schema["properties"].size() == 0) {
    ImGui::TextColored(kDim, "인자가 없는 명령");
    return false;
  }
  std::set<std::string> required;
  if (schema["required"].is_arr())
    for (auto& r : items(schema["required"]))
      if (r.is_str()) required.insert(r.as_str());
  if (ImGui::BeginTable("##form", 2, ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("이름", ImGuiTableColumnFlags_WidthFixed, 150.0f);
    ImGui::TableSetupColumn("값", ImGuiTableColumnFlags_WidthStretch);
    for (auto& [k, ps] : members(schema["properties"])) {
      if (k == "confirm") continue;  // 확인 창이 채운다
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      std::string title = ps.str("title", k);
      if (required.count(k)) title += " *";
      ImGui::TextUnformatted(title.c_str());
      std::string tip = k;
      if (ps.has("description")) tip += "\n" + ps.str("description");
      if (k == "ids") tip += "\n비우면 지금 고른 노드";
      help_marker(tip);
      ImGui::TableNextColumn();
      Json v = value.has(k) ? value[k] : ps["default"];
      if (schema_field(k.c_str(), ps, v).changed) {
        if (v.is_null()) value.erase(k);
        else value.set(k, std::move(v));
        changed = true;
      }
      if (issues)
        for (auto& [path, list] : *issues) {
          const bool mine = path == k || path.rfind(k + "[", 0) == 0 || path.rfind(k + ".", 0) == 0;
          if (!mine) continue;
          for (auto& i : list) ImGui::TextColored(kRed, "%s", i.reason.c_str());
        }
    }
    ImGui::EndTable();
  }
  return changed;
}

// ---------------------------------------------------------------- EditorUi

EditorUi::EditorUi(editor::Editor& editor) : ed_(editor) {
  panels_ = {{"status", true}};
  for (auto& e : ed_.log()) log_seen_ = std::max(log_seen_, e.seq);
  register_commands();
  register_panels();
  sync_plugin_panels();
  if (!load_layout(ed_.settings().str("layout", "편집"))) load_layout("편집");
  layout_ready_ = true;
}

EditorUi::~EditorUi() { ed_.kernel().commands().remove_plugin("prism.ui"); }

namespace {
// 화면 명령: 등록된 동안 살아 있는 함수. 결과 JSON을 돌려주고, 실패면 error를 채운다.
using UiFn = std::function<Json(const Json& args, std::string* error)>;
int32_t ui_cmd(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* fn = static_cast<UiFn*>(user);
  const std::string text = args && *args ? args : "{}";
  Json a = Json::valid(text) ? Json::parse(text) : Json::object();
  if (!a.is_obj()) a = Json::object();
  std::string error;
  Json r = (*fn)(a, &error);
  if (!error.empty()) {
    detail::command_error(ctx, error.c_str());
    return 1;
  }
  detail::command_result(ctx, (r.is_null() ? Json::object() : r).stringify().c_str());
  return 0;
}
}  // namespace

void EditorUi::register_commands() {
  static std::vector<std::unique_ptr<UiFn>> keep;  // 등록된 동안 살아 있어야 한다
  auto add = [&](const char* name, const char* desc, const char* schema, UiFn fn) {
    keep.push_back(std::make_unique<UiFn>(std::move(fn)));
    ed_.kernel().commands().add({name, desc, schema, ui_cmd, keep.back().get()}, "prism.ui");
  };
  add("ui.palette", "명령 팔레트를 연다: 모든 명령을 이름으로 찾아 실행한다",
      R"J({"type":"object","title":"명령 팔레트","x-history":false,"x-human-only":true,"x-group":"ui","additionalProperties":false,
          "properties":{"query":{"type":"string","title":"찾을 말"}}})J",
      [this](const Json& a, std::string*) {
        open_palette(a.str("query"));
        return Json();
      });
  add("ui.help", "도움말 창을 연다. command를 주면 그 명령의 도움말, panel을 주면 그 패널의 도움말(? 단추)",
      R"J({"type":"object","title":"도움말","x-history":false,"x-human-only":true,"x-group":"help","additionalProperties":false,
          "properties":{"command":{"type":"string","title":"명령 이름"},"panel":{"type":"string","title":"패널"}}})J",
      [this](const Json& a, std::string*) {
        if (a.has("panel")) open_panel_help(a.str("panel"));
        else open_help(a.str("command"));
        return Json();
      });
  add("ui.panel", "패널을 보이거나 숨긴다 (outliner, inspector, history, log, mcp, plugins, help, settings, status, bottom은 아래 자리 전부). region을 주면 그 자리로 옮긴다",
      R"J({"type":"object","title":"패널 보이기","x-history":false,"x-human-only":true,"x-group":"ui","additionalProperties":false,
          "required":["name"],"properties":{"name":{"type":"string","minLength":1,"title":"패널"},
          "shown":{"type":"boolean","title":"보이기"},
          "region":{"type":"string","enum":["left","right","bottom","float"],"title":"자리 (왼쪽, 오른쪽, 아래, 띄우기)"}}})J",
      [this](const Json& a, std::string* error) {
        const std::string name = a.str("name");
        if (name != "bottom" && name != "status" && !panel(name)) {
          *error = "없는 패널: " + name;
          return Json();
        }
        if (a.has("region")) move_panel(name, a.str("region"));
        else show_panel(name, a.flag("shown", !panel_shown(name)));
        return layout_json();
      });
  add("ui.layout.list", "패널 배치 이름들 (편집·도시·조명과 저장한 것)과 지금 배치",
      R"J({"type":"object","title":"배치 목록","x-readonly":true,"x-human-only":true,"x-group":"ui","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        Json names = Json::array();
        for (auto& n : layout_names()) names.push(n);
        Json r = Json::object();
        r.set("layouts", std::move(names));
        r.set("current", ed_.settings().str("layout", "편집"));
        r.set("layout", layout_json());
        return r;
      });
  add("ui.layout.load", "이름 있는 패널 배치로 바꾼다 (편집, 도시, 조명, 저장한 것)",
      R"J({"type":"object","title":"배치 바꾸기","x-history":false,"x-human-only":true,"x-group":"ui","additionalProperties":false,
          "required":["name"],"properties":{"name":{"type":"string","minLength":1,"title":"배치 이름"}}})J",
      [this](const Json& a, std::string* error) {
        if (!load_layout(a.str("name"), error)) return Json();
        return layout_json();
      });
  add("ui.layout.save", "지금 패널 배치를 이름을 붙여 남긴다 (설정에 저장, 보기 > 배치에 나온다)",
      R"J({"type":"object","title":"배치 저장","x-history":false,"x-human-only":true,"x-group":"ui","additionalProperties":false,
          "required":["name"],"properties":{"name":{"type":"string","minLength":1,"maxLength":40,"title":"배치 이름"}}})J",
      [this](const Json& a, std::string* error) {
        if (!save_layout(a.str("name"), error)) return Json();
        return layout_json();
      });
  add("ui.layout.reset", "지금 배치를 처음 모양으로 (편집·도시·조명은 기본값으로, 저장한 배치는 지운다)",
      R"J({"type":"object","title":"배치 처음대로","x-history":false,"x-human-only":true,"x-group":"ui","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        std::string name = ed_.settings().str("layout", "편집");
        Json layouts = ed_.settings()["layouts"].is_obj() ? ed_.settings()["layouts"] : Json::object();
        Json kept = Json::object();
        for (auto& [k, v] : members(layouts))
          if (k != name) kept.set(k, v);
        if (!builtin_layout(name).is_obj()) name = "편집";
        Json a = Json::object();
        a.set("layouts", std::move(kept));
        a.set("layout", name);
        ed_.run("settings.set", a, "editor");
        load_layout(name);
        return layout_json();
      });
  add("ui.focus.next", "다음 패널로 키보드 초점을 옮긴다 (왼쪽, 3D 뷰, 오른쪽, 아래, 띄운 것 순서)",
      R"J({"type":"object","title":"다음 패널로","x-history":false,"x-human-only":true,"x-group":"ui","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        focus_next(false);
        Json r = Json::object();
        r.set("panel", focused_);
        return r;
      });
  add("ui.focus.prev", "앞 패널로 키보드 초점을 옮긴다",
      R"J({"type":"object","title":"앞 패널로","x-history":false,"x-human-only":true,"x-group":"ui","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string*) {
        focus_next(true);
        Json r = Json::object();
        r.set("panel", focused_);
        return r;
      });
  add("ui.rename", "고른 노드의 이름을 아웃라이너에서 바로 고친다 (F2, 두 번 누르기)",
      R"J({"type":"object","title":"이름 바꾸기","x-history":false,"x-human-only":true,"x-group":"outliner","additionalProperties":false,"properties":{}})J",
      [this](const Json&, std::string* error) {
        if (ed_.selection().empty()) {
          *error = "이름을 바꿀 노드를 먼저 고르세요";
          return Json();
        }
        start_rename(ed_.selection().back());
        return Json();
      });
  ed_.set_default_keys("ui.focus.next", {"F6"});
  ed_.set_default_keys("ui.focus.prev", {"Shift+F6"});
  ed_.set_default_keys("ui.rename", {"F2"});
}

Json EditorUi::run(std::string_view name, const Json& args) {
  std::string error;
  Json r = ed_.run(name, args, "editor", &error);
  if (!error.empty() && r.is_null()) {
    // 에디터가 알림에 남기지 않은 실패만 여기서 남긴다
    bool logged = !ed_.log().empty() && ed_.log().back().message.find(error) != std::string::npos;
    if (!logged) ed_.notify("error", error, std::string(name));
  }
  return r;
}

Json EditorUi::invoke(std::string_view command, const Json& args) {
  auto m = ed_.meta(command);
  if (!m) {
    ed_.notify("error", "없는 명령: " + std::string(command), "ui");
    return nullptr;
  }
  Json a = args.is_obj() ? args : Json::object();
  // 노드 하나를 받는 명령(id)은 고른 노드로 채운다
  if (m->schema["properties"].has("id") && !a.has("id") && ed_.selection().size() == 1)
    a.set("id", double(ed_.selection()[0]));
  // 필요한 인자가 빠졌으면 폼을 연다
  bool missing = false;
  if (m->schema["required"].is_arr())
    for (auto& r : items(m->schema["required"]))
      if (r.is_str() && !a.has(r.as_str())) missing = true;
  if (missing) {
    form_cmd_ = m->name;
    form_args_ = editor::schema_defaults(m->schema);
    for (auto& [k, v] : members(a)) form_args_.set(k, v);
    form_error_.clear();
    form_open_ = true;
    palette_open_ = false;
    return nullptr;
  }
  if (!m->irreversible.empty() && !a.flag("confirm", false)) {
    confirm_cmd_ = m->name;
    confirm_args_ = a;
    confirm_reason_ = m->irreversible;
    confirm_open_ = true;
    palette_open_ = false;
    return nullptr;
  }
  return run(m->name, a);
}

void EditorUi::open_form(const std::string& command, const Json& args) {
  auto m = ed_.meta(command);
  if (!m) return;
  form_cmd_ = command;
  form_args_ = editor::schema_defaults(m->schema);
  for (auto& [k, v] : members(args)) form_args_.set(k, v);
  form_error_.clear();
  form_open_ = true;
  palette_open_ = false;
}

void EditorUi::drop_file(const std::string& path, const std::optional<DVec3>& point) {
  std::string ext = std::filesystem::path(path).extension().string();
  for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
  Json a = Json::object();
  a.set("path", path);
  if (ext == ".prism" || ext == ".pscene" || ext == ".pworld") {
    run("file.open", a);
    return;
  }
  if (editor::model_format(path).empty()) {
    ed_.notify("warn", "가져올 수 없는 파일: " + std::filesystem::path(path).filename().string() +
                           " (glTF·GLB·FBX·OBJ·USD·USDZ·STL·PLY·DAE·3DS, 씬 파일)", "drop");
    return;
  }
  if (point) {
    Json p = Json::array();
    p.push(point->x);
    p.push(point->y);
    p.push(point->z);
    a.set("position", p);
  }
  if (ed_.settings().flag("import_ask", true)) open_form("file.import", a);
  else run("file.import", a);
}

bool EditorUi::submit_form() {
  if (form_cmd_.empty()) return false;
  auto m = ed_.meta(form_cmd_);
  if (!m) return false;
  auto issues = editor::check_schema(m->schema, form_args_);
  if (!issues.empty()) {
    form_error_ = editor::issues_text(issues);
    return false;
  }
  const std::string cmd = form_cmd_;
  form_cmd_.clear();
  form_open_ = false;
  std::string error;
  if (!m->irreversible.empty() && !form_args_.flag("confirm", false)) {
    invoke(cmd, form_args_);
    return true;
  }
  Json r = ed_.run(cmd, form_args_, "editor", &error);
  if (r.is_null() && !error.empty()) {
    // 실패하면 폼을 다시 열어 이유를 보인다
    form_cmd_ = cmd;
    form_open_ = true;
    form_error_ = error;
    return false;
  }
  return true;
}

bool EditorUi::confirm(bool yes) {
  if (confirm_cmd_.empty()) return false;
  const std::string cmd = confirm_cmd_;
  Json a = confirm_args_;
  confirm_cmd_.clear();
  confirm_open_ = false;
  if (!yes) return true;
  a.set("confirm", true);
  run(cmd, a);
  return true;
}

void EditorUi::open_palette(std::string query) {
  palette_open_ = true;
  palette_focus_ = true;
  palette_query_ = std::move(query);
  palette_cursor_ = 0;
}

void EditorUi::close_popups() {
  palette_open_ = false;
  form_open_ = false;
  form_cmd_.clear();
  confirm_open_ = false;
  confirm_cmd_.clear();
  context_open_ = false;
}

void EditorUi::open_help(std::string command) {
  if (command.empty() && !palette_open_) {
    // 고른 것이 없으면 전체 문서
    help_cmd_.clear();
    Json r = ed_.run("help.docs", Json::object());
    help_text_ = r.str("markdown");
  } else {
    help_cmd_ = command;
    Json args = Json::object();
    args.set("name", command);
    Json r = ed_.run("help.command", args);
    help_text_ = r.is_obj() ? r.str("markdown") : "없는 명령: " + command;
  }
  help_panel_.clear();
  focus_panel("help");
}


std::string EditorUi::key_name(ImGuiKey key, bool ctrl, bool shift, bool alt) {
  std::string k;
  if (key >= ImGuiKey_A && key <= ImGuiKey_Z) k = std::string(1, char('A' + (key - ImGuiKey_A)));
  else if (key >= ImGuiKey_0 && key <= ImGuiKey_9) k = std::string(1, char('0' + (key - ImGuiKey_0)));
  else if (key >= ImGuiKey_F1 && key <= ImGuiKey_F12) k = "F" + std::to_string(1 + (key - ImGuiKey_F1));
  else {
    switch (key) {
      case ImGuiKey_Delete: k = "Delete"; break;
      case ImGuiKey_Backspace: k = "Backspace"; break;
      case ImGuiKey_Enter: case ImGuiKey_KeypadEnter: k = "Enter"; break;
      case ImGuiKey_Escape: k = "Escape"; break;
      case ImGuiKey_Tab: k = "Tab"; break;
      case ImGuiKey_Space: k = "Space"; break;
      case ImGuiKey_UpArrow: k = "Up"; break;
      case ImGuiKey_DownArrow: k = "Down"; break;
      case ImGuiKey_LeftArrow: k = "Left"; break;
      case ImGuiKey_RightArrow: k = "Right"; break;
      case ImGuiKey_Home: k = "Home"; break;
      case ImGuiKey_End: k = "End"; break;
      case ImGuiKey_PageUp: k = "PageUp"; break;
      case ImGuiKey_PageDown: k = "PageDown"; break;
      case ImGuiKey_Insert: k = "Insert"; break;
      case ImGuiKey_Slash: k = "/"; break;
      case ImGuiKey_LeftBracket: k = "["; break;
      case ImGuiKey_RightBracket: k = "]"; break;
      case ImGuiKey_Comma: k = ","; break;
      case ImGuiKey_Period: k = "."; break;
      case ImGuiKey_Equal: k = "="; break;
      case ImGuiKey_Minus: k = "-"; break;
      case ImGuiKey_GraveAccent: k = "`"; break;
      case ImGuiKey_Semicolon: k = ";"; break;
      case ImGuiKey_Apostrophe: k = "'"; break;
      case ImGuiKey_Backslash: k = "\\"; break;
      default: return {};
    }
  }
  std::string out;
  if (ctrl) out += "Ctrl+";
  if (alt) out += "Alt+";
  if (shift) out += "Shift+";
  return out + k;
}

bool EditorUi::press_key(std::string_view key) {
  const std::string k = editor::Editor::normalize_key(key);
  if (k.empty()) return false;
  const std::string cmd = ed_.command_for_key(k);
  if (cmd.empty()) return false;
  invoke(cmd);
  return true;
}

void EditorUi::select_node(NodeId id, bool add) {
  if (!id || !ed_.scene().get(id)) return;
  Json ids = Json::array();
  if (add)
    for (NodeId s : ed_.selection())
      if (s != id) ids.push(double(s));
  ids.push(double(id));
  Json a = Json::object();
  a.set("ids", std::move(ids));
  run("selection.set", a);
}

void EditorUi::tooltip_for(const std::string& command) {
  if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) return;
  if (!ed_.settings().flag("show_tooltips", true)) return;
  auto m = ed_.meta(command);
  if (!m) return;
  ImGui::BeginTooltip();
  ImGui::TextUnformatted(m->title.c_str());
  ImGui::SameLine();
  ImGui::TextColored(kDim, "%s", m->name.c_str());
  auto keys = ed_.keys_for(command);
  if (!keys.empty()) {
    std::string k;
    for (auto& x : keys) k += (k.empty() ? "" : ", ") + x;
    ImGui::TextColored(kAmber, "단축키: %s", k.c_str());
  }
  ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
  ImGui::TextUnformatted(m->description.c_str());
  ImGui::PopTextWrapPos();
  ImGui::TextColored(kDim, "F1: 도움말");
  ImGui::EndTooltip();
  if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) open_help(command);
}

bool EditorUi::command_item(const std::string& name, const char* label, bool menu) {
  auto m = ed_.meta(name);
  const std::string text = label ? label : m ? m->title : name;
  auto keys = ed_.keys_for(name);
  const std::string shortcut = keys.empty() ? "" : keys[0];
  bool pressed = menu ? ImGui::MenuItem(text.c_str(), shortcut.empty() ? nullptr : shortcut.c_str(), false, m.has_value())
                      : ImGui::Button(text.c_str());
  tooltip_for(name);
  if (pressed) invoke(name);
  return pressed;
}

void EditorUi::handle_shortcuts() {
  ImGuiIO& io = ImGui::GetIO();
  if (io.WantTextInput) return;
  const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
  for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
    const ImGuiKey key = ImGuiKey(k);
    if (!ImGui::IsKeyPressed(key, false)) continue;
    const std::string name = key_name(key, io.KeyCtrl, io.KeyShift, io.KeyAlt);
    if (name.empty()) continue;
    if (!keymap_capture_.empty()) {
      if (name == "Escape") {
        keymap_capture_.clear();
        keymap_message_.clear();
        return;
      }
      Json a = Json::object();
      a.set("command", keymap_capture_);
      Json keys = Json::array();
      keys.push(name);
      a.set("keys", std::move(keys));
      Json r = run("keymap.set", a);
      keymap_message_.clear();
      if (r.is_obj() && r["conflicts"].size())
        for (auto& c : items(r["conflicts"])) keymap_message_ += "겹침: " + c.str("key") + " → " + c.str("command") + "\n";
      keymap_capture_.clear();
      return;
    }
    if (popup) continue;  // 창이 떠 있으면 그 창이 키를 쓴다
    if (key_filter && key_filter(name)) continue;  // 3D 뷰가 먼저 쓴 키 (G/R/S 중 축·숫자, 날기, 책갈피)
    press_key(name);
  }
}

void EditorUi::pump_log() {
  for (auto& e : ed_.log()) {
    if (e.seq <= log_seen_) continue;
    log_seen_ = e.seq;
    Toast t;
    t.level = e.level;
    t.message = e.message;
    t.node = e.node;
    t.until = time_ + (e.level == "info" ? 2.5 : 5.0);
    toasts_.push_back(std::move(t));
  }
  std::erase_if(toasts_, [&](const Toast& t) { return t.until < time_; });
  if (toasts_.size() > 5) toasts_.erase(toasts_.begin(), toasts_.end() - 5);
}

// ---------------------------------------------------------------- 그리기

void EditorUi::draw() {
  time_ = now_seconds();
  ImGuiIO& io = ImGui::GetIO();
  apply_style();
  if (game_mode) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    view_ = {vp->WorkPos.x, vp->WorkPos.y, std::max(1.0f, vp->WorkSize.x), std::max(1.0f, vp->WorkSize.y)};
    view_hovered_ = view_.contains(io.MousePos.x, io.MousePos.y);
    anim_tick(io.DeltaTime);
    return;
  }
  sync_plugin_panels();
  pump_log();
  handle_shortcuts();
  ed_.autosave_tick();
  ed_.texlib_tick();
  anim_tick(io.DeltaTime);  // 애니메이션 재생 (패널이 닫혀도 돈다)

  const ImGuiViewport* vp = ImGui::GetMainViewport();
  if (host_mode) {
    // 바깥 HTML 에디터가 메뉴·패널·상태 줄·알림을 그린다. 여기서는 캔버스 전체가 3D 뷰다.
    view_ = {vp->WorkPos.x, vp->WorkPos.y, std::max(1.0f, vp->WorkSize.x), std::max(1.0f, vp->WorkSize.y)};
    const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    view_hovered_ = view_.contains(io.MousePos.x, io.MousePos.y) &&
                    !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) && !popup;
    if (view_hovered_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[1] < 16.0f &&
        !io.KeyShift && !(busy && busy())) {
      open_view_menu();
    }
    finish_asset_drag();
    draw_ai_overlay();
    draw_view_overlay();
    draw_context_menu();
    draw_form();
    draw_confirm();
    return;
  }
  if (debug_only) {
    // 런타임 디버그 화면: 캔버스 전체가 3D 뷰이고, 성능·알림 창만 띄운다 (편집은 editor-app)
    view_ = {vp->WorkPos.x, vp->WorkPos.y, std::max(1.0f, vp->WorkSize.x), std::max(1.0f, vp->WorkSize.y)};
    view_hovered_ = view_.contains(io.MousePos.x, io.MousePos.y) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);
    draw_view_overlay();
    draw_debug();
    draw_toasts();
    return;
  }
  draw_menu();
  const float top = vp->WorkPos.y;
  const float status_h = panel_shown("status") ? ImGui::GetFrameHeight() + 6.0f : 0.0f;
  const float bottom = vp->WorkPos.y + vp->WorkSize.y - status_h;
  draw_panels(top, bottom);
  const ImGuiWindowFlags fixed = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
  if (status_h > 0) {
    ImGui::SetNextWindowPos({vp->WorkPos.x, bottom});
    ImGui::SetNextWindowSize({vp->WorkSize.x, status_h});
    if (ImGui::Begin("##status", nullptr, fixed | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar))
      draw_status();
    ImGui::End();
  }

  // 3D 뷰 위: 마우스가 어느 패널에도 없을 때만 뷰가 받는다
  const bool any_popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
  view_hovered_ = view_.contains(io.MousePos.x, io.MousePos.y) &&
                  !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) && !any_popup;
  if (view_hovered_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[1] < 16.0f &&
      !io.KeyShift && !(busy && busy())) {
    open_view_menu();
  }
  finish_asset_drag();
  draw_ai_overlay();
  draw_view_overlay();
  draw_context_menu();
  draw_palette();
  draw_form();
  draw_confirm();
  draw_recovery();
  draw_toasts();
}

void EditorUi::draw_debug() {
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  const float w = std::min(380.0f, vp->WorkSize.x * 0.4f);
  ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x - w - 8, vp->WorkPos.y + 8}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({w, 300}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.85f);
  if (ImGui::Begin(tr("성능 (디버그)"), nullptr, ImGuiWindowFlags_NoSavedSettings)) draw_perf();
  ImGui::End();
  ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x - w - 8, vp->WorkPos.y + 316}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({w, 200}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.85f);
  if (ImGui::Begin(tr("알림 (디버그)"), nullptr, ImGuiWindowFlags_NoSavedSettings)) draw_log();
  ImGui::End();
  ImGui::SetNextWindowPos({vp->WorkPos.x + 8, vp->WorkPos.y + vp->WorkSize.y - 34});
  ImGui::SetNextWindowBgAlpha(0.6f);
  if (ImGui::Begin("##debug_hint", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                                ImGuiWindowFlags_NoNav))
    ImGui::TextDisabled("%s", tr("디버그 화면. 편집은 Prism 에디터(editor-app), 예전 편집 화면은 --edit-panels"));
  ImGui::End();
}

void EditorUi::draw_menu() {
  if (!ImGui::BeginMainMenuBar()) return;
  draw_file_menu();
  if (ImGui::BeginMenu(tr("편집"))) {
    command_item("edit.undo");
    command_item("edit.redo");
    ImGui::Separator();
    command_item("scene.copy");
    command_item("scene.paste");
    command_item("scene.duplicate");
    command_item("scene.delete");
    command_item("scene.copyto");
    ImGui::Separator();
    command_item("scene.group");
    command_item("scene.ungroup");
    command_item("node.hide");
    command_item("node.unhide.all");
    command_item("node.lock");
    command_item("ui.rename");
    ImGui::Separator();
    command_item("selection.clear");
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(tr("메시"))) {
    command_item("view.elements", tr("요소 편집 (점·선·면)"));
    ImGui::Separator();
    if (ImGui::MenuItem(tr("떨어진 덩어리로 나누기"))) invoke("mesh.separate", Json::object());
    if (ImGui::MenuItem(tr("재질별로 나누기"))) {
      Json a = Json::object();
      a.set("by", "material");
      invoke("mesh.separate", a);
    }
    command_item("mesh.merge", tr("하나로 합치기"));
    command_item("mesh.unmerge", tr("합친 것 풀기"));
    command_item("mesh.batch", tr("셀·재질로 묶기..."));
    ImGui::Separator();
    command_item("mesh.flip", tr("법선 뒤집기"));
    command_item("mesh.info", tr("메시 정보"));
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(tr("배치"))) {
    auto with = [](std::initializer_list<std::pair<const char*, Json>> kv) {
      Json a = Json::object();
      for (auto& [k, v] : kv) a.set(k, v);
      return a;
    };
    command_item("layout.make", tr("오토 레이아웃으로 묶기"));
    if (ImGui::BeginMenu(tr("배열 만들기"))) {
      static const std::pair<const char*, const char*> kModes[] = {
          {"linear", "줄로 복제..."}, {"grid", "격자로 복제..."}, {"radial", "둥글게 복제..."},
          {"path", "곡선 따라 놓기..."}, {"scatter", "영역에 흩뿌리기..."}};
      for (auto& [mode, label] : kModes)
        if (ImGui::MenuItem(tr(label))) open_form("array.make", with({{"mode", mode}}));
      ImGui::EndMenu();
    }
    command_item("array.apply", tr("배열 다시 만들기"));
    command_item("array.bake", tr("규칙 굽기 (보통 노드로)"));
    ImGui::Separator();
    static const char* kAxes[] = {"x", "y", "z"};
    if (ImGui::BeginMenu(tr("맞추기"))) {
      static const std::pair<const char*, const char*> kTo[] = {{"min", "작은 쪽"}, {"center", "가운데"}, {"max", "큰 쪽"}};
      for (const char* ax : kAxes)
        for (auto& [to, label] : kTo) {
          const std::string item = std::string(ax) + " " + tr(label);
          if (ImGui::MenuItem(item.c_str())) invoke("align.nodes", with({{"axis", ax}, {"to", to}}));
        }
      ImGui::Separator();
      if (ImGui::MenuItem(tr("자세히..."))) open_form("align.nodes", Json::object());
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("간격 똑같이"))) {
      for (const char* ax : kAxes)
        if (ImGui::MenuItem((std::string(ax) + tr(" 축")).c_str())) invoke("align.distribute", with({{"axis", ax}}));
      if (ImGui::MenuItem(tr("간격을 숫자로..."))) open_form("align.distribute", with({{"gap", 1.0}}));
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("거울 복사"))) {
      for (const char* ax : kAxes)
        if (ImGui::MenuItem((std::string(ax) + tr(" 축")).c_str())) invoke("transform.mirror", with({{"axis", ax}}));
      if (ImGui::MenuItem(tr("자세히..."))) open_form("transform.mirror", Json::object());
      ImGui::EndMenu();
    }
    if (ImGui::MenuItem(tr("같은 자리 교체..."))) open_form("scene.replace", Json::object());
    ImGui::Separator();
    if (ImGui::BeginMenu(tr("프리팹"))) {
      if (ImGui::MenuItem(tr("고른 것을 프리팹으로..."))) open_form("prefab.create", Json::object());
      command_item("prefab.apply", tr("원본에 반영"));
      command_item("prefab.revert", tr("원본대로 되돌리기"));
      command_item("prefab.unpack", tr("프리팹 풀기"));
      ImGui::Separator();
      if (ImGui::MenuItem(tr("에셋 브라우저"))) {
        show_panel("assets", true);
        focus_panel("assets");
      }
      if (ImGui::MenuItem(tr("재질 라이브러리 (온라인)"))) {
        show_panel("texlib", true);
        focus_panel("texlib");
      }
      ImGui::EndMenu();
    }
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(tr("만들기"))) {
    if (ImGui::MenuItem(tr("빈 노드"))) {
      Json a = Json::object();
      a.set("name", "노드");
      invoke("scene.create", a);
    }
    ImGui::Separator();
    static const std::pair<const char*, const char*> kShapes[] = {
        {"box", "상자"}, {"sphere", "구"}, {"cylinder", "원기둥"}, {"plane", "판"}, {"cone", "원뿔"},
        {"stairs", "계단"}, {"ramp", "경사로"}, {"block", "회색 블록"}, {"light", "광원"}, {"camera", "카메라"},
        {"curve", "곡선"}, {"decal", "데칼"}, {"post_volume", "후처리 구역"}, {"probe_volume", "프로브 볼륨"}, {"weather_zone", "날씨 구역"}, {"particle_emitter", "입자 방출기"}, {"water", "물"}, {"fire", "불 영역"}, {"cloth", "천"}, {"rope", "밧줄"}};
    for (auto& [shape, label] : kShapes)
      if (ImGui::MenuItem(tr(label))) {
        Json a = Json::object();
        a.set("shape", shape);
        invoke("scene.create", a);
      }
    if (ImGui::MenuItem(tr("거울"))) invoke("scene.create", Json::parse(kMirrorCreate));
    ImGui::Separator();
    command_item("scene.create", tr("이름과 함께 만들기..."));
    command_item("file.import", tr("파일에서 가져오기..."));
    command_item("layer.add");
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(tr("보기"))) {
    for (auto& p : panel_list_) {
      if (p.id.rfind("cmd:", 0) == 0) continue;
      bool shown = panel_shown(p.id);
      if (ImGui::MenuItem(tr(p.title.c_str()), nullptr, &shown)) show_panel(p.id, shown);
    }
    bool status = panel_shown("status");
    if (ImGui::MenuItem(tr("상태 막대"), nullptr, &status)) show_panel("status", status);
    // 플러그인이 명령 스키마에 x-panel을 달면 여기 저절로 나온다
    bool any_plugin = false;
    for (auto& p : panel_list_) any_plugin = any_plugin || p.id.rfind("cmd:", 0) == 0;
    if (ImGui::BeginMenu(tr("플러그인 패널"), any_plugin)) {
      for (auto& p : panel_list_) {
        if (p.id.rfind("cmd:", 0) != 0) continue;
        bool shown = panel_shown(p.id);
        const std::string label = p.title + "  (" + p.plugin + ")";
        if (ImGui::MenuItem(label.c_str(), nullptr, &shown)) show_panel(p.id, shown);
      }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::BeginMenu(tr("배치"))) {
      const std::string now = ed_.settings().str("layout", "편집");
      for (auto& n : layout_names())
        if (ImGui::MenuItem(tr(n.c_str()), nullptr, n == now)) {
          Json a = Json::object();
          a.set("name", n);
          run("ui.layout.load", a);
        }
      ImGui::Separator();
      command_item("ui.layout.save", tr("지금 배치를 새 이름으로..."));
      command_item("ui.layout.reset", tr("이 배치를 처음대로"));
      ImGui::EndMenu();
    }
    command_item("ui.focus.next");
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(tr("도구"))) {
    command_item("ui.palette");
    ImGui::Separator();
    if (ImGui::MenuItem("MCP")) focus_panel("mcp");
    if (ImGui::MenuItem(tr("플러그인"))) focus_panel("plugins");
    if (ImGui::MenuItem(tr("설정·단축키"))) focus_panel("settings");
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(tr("도움말"))) {
    if (ImGui::MenuItem(tr("모든 명령 문서"), "F1")) open_help();
    command_item("help.docs", tr("MCP 도구 문서와 같은 글"));
    ImGui::EndMenu();
  }
  // 오른쪽 끝: MCP 상태 한눈에
  const auto& mcp = ed_.mcp();
  std::string badge = !mcp.enabled ? "MCP 꺼짐" : mcp.readonly ? "MCP 읽기만" : mcp.approval ? "MCP 확인 뒤 적용" : "MCP 켜짐";
  if (!ed_.pending().empty()) badge += " · 기다림 " + std::to_string(ed_.pending().size());
  ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(badge.c_str()).x - 16.0f);
  ImGui::TextColored(mcp.enabled ? kAi : kDim, "%s", badge.c_str());
  ImGui::EndMainMenuBar();
}

void EditorUi::draw_inspector() {
  Json info = ed_.run("inspector.get", Json::object());
  if (!info.is_obj() || info.num("count", 0) == 0) {
    ImGui::TextColored(kDim, "고른 것이 없음");
    return;
  }
  const int count = int(info.num("count", 0));
  // 이름
  {
    const bool mixed = info["name"].is_obj();
    std::string name = mixed ? std::string() : info.str("name");
    ImGui::TextUnformatted("이름");
    ImGui::SameLine(80.0f);
    text_like("##name", name, mixed, [&](const std::string& s) {
      if (s.empty()) return false;
      // 여러 노드면 기록 하나로 묶는다
      if (count > 1) {
        Json g = Json::object();
        g.set("label", "노드 " + std::to_string(count) + "개 이름 바꿈: " + s);
        run("edit.group.begin", g);
      }
      bool ok = true;
      for (auto& id : items(info["ids"])) {
        Json a = Json::object();
        a.set("id", id);
        a.set("name", s);
        ok = !run("scene.rename", a).is_null() && ok;
      }
      if (count > 1) run("edit.group.end");
      return ok;
    });
    if (count > 1) ImGui::TextColored(kDim, "노드 %d개", count);
  }
  // 프리팹 복사본이면: 원본 이름, 반영·되돌리기·풀기, 덮어쓴 칸
  std::set<std::string> overridden;  // "컴포넌트.칸" (칸이 비면 컴포넌트 통째)
  if (count == 1) {
    const NodeId id = NodeId(items(info["ids"]).empty() ? 0 : items(info["ids"])[0].as_num());
    const editor::Scene& sc = ed_.scene();
    NodeId inst = 0;
    for (NodeId at = id; at && sc.get(at);) {
      if (sc.get(at)->components["prefab"].is_obj()) {
        inst = at;
        break;
      }
      at = sc.get(at)->parent;
    }
    if (inst) {
      Json q = Json::object();
      q.set("id", double(id));
      const Json ov = ed_.run("prefab.overrides", q);
      if (ov.is_obj()) {
        for (auto& o : items(ov["overrides"]))
          if (NodeId(o.num("id", 0)) == id) overridden.insert(o.str("component") + "." + o.str("key"));
        ImGui::TextColored(kAi, "%s: %s", tr("프리팹 복사본"), ov.str("name").c_str());
        if (!items(ov["overrides"]).empty()) {
          ImGui::SameLine();
          ImGui::TextColored(kDim, "(%s %d)", tr("덮어쓴 칸"), int(items(ov["overrides"]).size()));
        }
        Json a = Json::object();
        a.set("id", double(id));
        if (ImGui::SmallButton(tr("원본에 반영"))) run("prefab.apply", a);
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("원본대로"))) run("prefab.revert", a);
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("풀기"))) {
          Json u = Json::object();
          Json ids = Json::array();
          ids.push(double(id));
          u.set("ids", std::move(ids));
          run("prefab.unpack", u);
        }
      } else {
        ImGui::TextColored(kAmber, "%s", tr("프리팹 원본을 찾지 못함"));
      }
    }
  }
  ImGui::Separator();
  for (auto& comp : items(info["components"])) {
    const std::string cname = comp.str("name");
    ImGui::PushID(cname.c_str());
    const bool open = ImGui::CollapsingHeader(comp.str("title", cname).c_str(), ImGuiTreeNodeFlags_DefaultOpen);
    if (ImGui::BeginPopupContextItem("##comp")) {
      if (ImGui::MenuItem("컴포넌트 떼기")) {
        Json a = Json::object();
        a.set("component", cname);
        run("component.remove", a);
      }
      ImGui::EndPopup();
    }
    if (open && ImGui::BeginTable("##fields", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("이름", ImGuiTableColumnFlags_WidthFixed, 110.0f);
      ImGui::TableSetupColumn("값", ImGuiTableColumnFlags_WidthStretch);
      for (auto& f : items(comp["fields"])) {
        const std::string key = f.str("key");
        if (f["schema"].flag("x-hidden", false)) continue;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const bool bad = f["issues"].size() > 0;
        const bool over = overridden.count(cname + "." + key) || overridden.count(cname + ".");
        if (bad) ImGui::TextColored(kRed, "%s", f.str("title", key).c_str());
        else if (over) ImGui::TextColored(kAi, "%s *", f.str("title", key).c_str());
        else ImGui::TextUnformatted(f.str("title", key).c_str());
        if (over && ImGui::BeginPopupContextItem(("##over_" + key).c_str())) {
          if (ImGui::MenuItem(tr("원본 값으로"))) {
            Json a = Json::object();
            a.set("id", items(info["ids"])[0]);
            a.set("component", cname);
            a.set("key", key);
            run("prefab.revert", a);
          }
          ImGui::EndPopup();
        }
        if (over) help_marker(tr("프리팹 원본과 다르게 바꾼 칸. 오른쪽 클릭으로 원본 값으로 되돌린다"));
        help_marker(f["schema"].str("description"));
        if (cname == "transform") draw_key_button(info, key);
        ImGui::TableNextColumn();
        const bool mixed = f.flag("mixed", false);
        Json value = mixed ? f["values"][0] : f["value"];
        auto ev = schema_field(key.c_str(), f["schema"], value, mixed);
        // 끌기 한 번은 기록 하나: 잡을 때 묶음을 열고 놓을 때 닫는다
        if (ev.activated && !editing_) {
          Json a = Json::object();
          a.set("label", (count == 1 ? info.str("name") : "노드 " + std::to_string(count) + "개") + "의 " + cname + "." + key + " 바꿈");
          editing_ = !run("edit.group.begin", a).is_null();
        }
        if (ev.changed) {
          auto issues = f["schema"].is_obj() ? editor::check_schema(f["schema"], value) : std::vector<editor::SchemaIssue>{};
          if (issues.empty()) {
            Json a = Json::object();
            a.set("component", cname);
            a.set("key", key);
            a.set("value", value);
            run("scene.set", a);
          } else {
            ed_.notify("warn", cname + "." + key + ": " + editor::issues_text(issues), "inspector");
          }
        }
        if (ev.deactivated && editing_ && !ImGui::IsAnyItemActive()) {
          run("edit.group.end");
          editing_ = false;
        }
        for (auto& i : items(f["issues"])) {
          ImGui::TextColored(kRed, "%s", i.str("reason").c_str());
          if (count > 1 && ImGui::IsItemHovered()) ImGui::SetTooltip("노드 id %.0f", i.num("id", 0));
        }
      }
      ImGui::EndTable();
    }
    if (open && cname == "transform") draw_transform_extras(info);
    ImGui::PopID();
  }
  if (info["partial"].size() > 0) {
    std::string p;
    for (auto& x : items(info["partial"])) p += (p.empty() ? "" : ", ") + x.as_str();
    ImGui::TextColored(kDim, "일부만 가진 컴포넌트: %s", p.c_str());
  }
  // 컴포넌트 붙이기: 이름으로 찾기
  ImGui::Separator();
  ImGui::SetNextItemWidth(-FLT_MIN);
  input_string("##addcomp", &add_component_query_, 0, "컴포넌트 붙이기 (이름으로 찾기)");
  const bool searching = ImGui::IsItemActive() || !add_component_query_.empty();
  if (searching) {
    std::string q = add_component_query_;
    std::transform(q.begin(), q.end(), q.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    int shown = 0;
    for (auto& [name, type] : ed_.component_types()) {
      std::string hay = name + " " + type.title + " " + type.description;
      std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) { return char(std::tolower(c)); });
      if (!q.empty() && hay.find(q) == std::string::npos) continue;
      bool has = false;
      for (auto& c : items(info["components"])) has = has || c.str("name") == name;
      if (has) continue;
      const std::string label = type.title + "  (" + name + ")";
      if (ImGui::Selectable(label.c_str())) {
        Json a = Json::object();
        a.set("component", name);
        run("component.add", a);
        add_component_query_.clear();
      }
      help_marker(type.description);
      if (++shown >= 8) break;
    }
    if (shown == 0) ImGui::TextColored(kDim, "맞는 컴포넌트가 없음");
  }
}

// 변형 컴포넌트 아래: 기본값으로 버튼과 셀 번호·셀 안 좌표·월드 좌표 줄
void EditorUi::draw_transform_extras(const Json& info) {
  auto reset = [&](const char* label, const char* part, const char* tip) {
    if (ImGui::SmallButton(label)) {
      Json a = Json::object();
      Json parts = Json::array();
      if (std::strcmp(part, "all") == 0) {
        parts.push("position");
        parts.push("rotation");
        parts.push("scale");
      } else {
        parts.push(part);
      }
      a.set("parts", std::move(parts));
      run("transform.reset", a);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
  };
  ImGui::TextColored(kDim, "기본값으로");
  ImGui::SameLine();
  reset("위치", "position", "위치를 0으로 (Alt+G)");
  ImGui::SameLine();
  reset("회전", "rotation", "회전을 0으로 (Alt+R)");
  ImGui::SameLine();
  reset("크기", "scale", "크기를 1로 (Alt+S)");
  ImGui::SameLine();
  reset("모두", "all", "위치·회전·크기 모두");
  // 맨 마지막에 고른 노드의 월드 자리
  const Json& ids = info["ids"];
  if (!ids.is_arr() || ids.size() == 0) return;
  const NodeId id = NodeId(ids[ids.size() - 1].as_num());
  if (!ed_.scene().get(id)) return;
  const DVec3 w = editor::node_world(ed_.scene(), id).t + world_origin;
  const CellPos c = to_cell(w.x, w.z);
  ImGui::TextColored(kDim, "셀 %s · 셀 안 %.2f, %.2f", cell_key(c.cx, c.cz).c_str(), c.x, c.z);
  ImGui::TextColored(kDim, "월드 %.2f, %.2f, %.2f", w.x, w.y, w.z);
  if (ids.size() > 1) ImGui::TextColored(kDim, "(마지막에 고른 것 기준)");
}

void EditorUi::draw_history() {
  command_item("edit.undo", "되돌리기", false);
  ImGui::SameLine();
  command_item("edit.redo", "다시 하기", false);
  ImGui::SameLine();
  ImGui::TextColored(kDim, "누르면 그 시점으로. 보라색은 AI(MCP)가 한 일");
  Json h = ed_.run("edit.history", Json::object());
  if (!h.is_obj()) return;
  ImGui::BeginChild("##hist", {0, 0}, kChildBorder);
  const double position = h.num("position", 0);
  if (ImGui::Selectable("처음 상태", position == 0)) {
    Json a = Json::object();
    a.set("index", -1);
    run("edit.jump", a);
  }
  for (auto& e : items(h["entries"])) {
    const int index = int(e.num("index", 0));
    const bool applied = e.flag("applied", false);
    const bool ai = e.str("origin") == "mcp";
    ImGui::PushID(index);
    const bool current = double(index) + 1 == position;
    if (!applied) ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    else if (ai) ImGui::PushStyleColor(ImGuiCol_Text, kAi);
    std::string row = std::string(ai ? "[AI] " : "") + e.str("label");
    if (ImGui::Selectable(row.c_str(), current)) {
      Json a = Json::object();
      a.set("index", index);
      run("edit.jump", a);
    }
    if (!applied || ai) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
      ImGui::SetTooltip("%s\n%s · %.0f초 전 · 노드 %zu개", e.str("command").c_str(), ai ? "AI(MCP)" : "사람",
                        e.num("seconds_ago", 0), e["nodes"].size());
    ImGui::PopID();
  }
  if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
  ImGui::EndChild();
}

void EditorUi::draw_log() {
  if (ImGui::Button("지우기")) run("log.clear");
  ImGui::SameLine();
  ImGui::TextColored(kDim, "누르면 원인 오브젝트를 고른다");
  ImGui::BeginChild("##log", {0, 0}, kChildBorder);
  for (auto& e : ed_.log()) {
    ImGui::PushID(static_cast<int>(e.seq));
    ImGui::TextColored(level_color(e.level), "%s", level_icon(e.level));
    ImGui::SameLine();
    const std::string row = e.message + (e.source.empty() ? "" : "  · " + e.source);
    if (ImGui::Selectable(row.c_str(), false) && e.node) {
      if (!e.scene.empty() && e.scene != ed_.active_scene()) {
        Json a = Json::object();
        a.set("name", e.scene);
        run("scene.open", a);
      }
      select_node(e.node);
    }
    ImGui::PopID();
  }
  if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
  ImGui::EndChild();
}

void EditorUi::draw_mcp() {
  Json s = ed_.run("mcp.status", Json::object());
  if (!s.is_obj()) return;
  bool enabled = s.flag("enabled", false), readonly = s.flag("readonly", false), approval = s.flag("approval", false);
  auto set = [&](const char* key, bool v) {
    Json a = Json::object();
    a.set(key, v);
    run("mcp.set", a);
  };
  if (ImGui::Checkbox("MCP 켜기", &enabled)) set("enabled", enabled);
  tooltip_for("mcp.set");
  ImGui::SameLine();
  ImGui::TextColored(kGreen, "localhost 전용");
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("이 컴퓨터 안의 AI 클라이언트만 연결한다 (stdio 또는 브라우저 안 다리)");
  ImGui::SameLine();
  if (ImGui::Checkbox("AI는 읽기만", &readonly)) set("readonly", readonly);
  ImGui::SameLine();
  if (ImGui::Checkbox("AI 명령은 내가 확인한 뒤 적용", &approval)) set("approval", approval);
  size_t tools = 0;
  for (auto& m : ed_.commands()) tools += !m.human_only;
  ImGui::TextColored(kDim, "연결: %s%s · 도구 %zu개 · 받은 호출 %.0f", s.str("transport").c_str(),
                     s.str("client").empty() ? "" : (" (" + s.str("client") + ")").c_str(), tools, s.num("calls", 0));

  Json p = ed_.run("mcp.pending", Json::object());
  if (p.is_obj() && p["pending"].size()) {
    ImGui::SeparatorText("확인을 기다리는 AI 요청");
    for (auto& r : items(p["pending"])) {
      ImGui::PushID(int(r.num("id", 0)));
      ImGui::TextColored(kAi, "%s", r.str("title").c_str());
      ImGui::SameLine();
      ImGui::TextColored(kDim, "%s", short_json(r["args"]).c_str());
      ImGui::SameLine();
      Json a = Json::object();
      a.set("id", r["id"]);
      if (ImGui::SmallButton("적용")) run("mcp.approve", a);
      ImGui::SameLine();
      if (ImGui::SmallButton("거절")) run("mcp.reject", a);
      ImGui::PopID();
    }
  }
  Json act = ed_.run("mcp.activity", Json::object());
  if (act.is_obj() && act["nodes"].size()) {
    ImGui::SeparatorText("AI가 지금 바꾸는 오브젝트");
    for (auto& n : items(act["nodes"])) {
      const std::string row = n.str("name") + "  (" + short_json(n["seconds_ago"]) + "초 전)";
      if (ImGui::Selectable(row.c_str())) select_node(NodeId(n.num("id", 0)));
    }
  }
}

void EditorUi::draw_plugins() {
  Json r = ed_.run("plugin.list", Json::object());
  if (!r.is_obj()) return;
  command_item("plugin.scaffold", "새 플러그인 만들기...", false);
  ImGui::SameLine();
  ImGui::TextColored(kDim, r.flag("hot_reload", false) ? "다시 불러오기: 공유 라이브러리 다시 열기" : "다시 불러오기: 등록만 새로");
  if (!ImGui::BeginTable("##plugins", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY)) return;
  ImGui::TableSetupColumn("켜짐", ImGuiTableColumnFlags_WidthFixed, 40.0f);
  ImGui::TableSetupColumn("이름");
  ImGui::TableSetupColumn("버전", ImGuiTableColumnFlags_WidthFixed, 60.0f);
  ImGui::TableSetupColumn("의존");
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 110.0f);
  ImGui::TableHeadersRow();
  for (auto& p : items(r["plugins"])) {
    const std::string name = p.str("name");
    ImGui::PushID(name.c_str());
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    bool on = p.flag("enabled", false);
    if (ImGui::Checkbox("##on", &on)) {
      Json a = Json::object();
      a.set("name", name);
      a.set("enabled", on);
      run("plugin.enable", a);
    }
    ImGui::TableNextColumn();
    if (p.flag("active", false)) ImGui::TextUnformatted(name.c_str());
    else ImGui::TextColored(kDim, "%s", name.c_str());
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
      std::string cmds;
      for (auto& c : items(p["commands"])) cmds += c.as_str() + "\n";
      ImGui::SetTooltip("%s\n명령 %zu개\n%s", p.str("source").c_str(), p["commands"].size(), cmds.c_str());
    }
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(p.str("version").c_str());
    ImGui::TableNextColumn();
    std::string deps;
    for (auto& d : items(p["depends"])) deps += (deps.empty() ? "" : ", ") + d.as_str();
    ImGui::TextUnformatted(deps.empty() ? "-" : deps.c_str());
    ImGui::TableNextColumn();
    if (ImGui::SmallButton("다시 불러오기")) {
      Json a = Json::object();
      a.set("name", name);
      run("plugin.reload", a);
    }
    tooltip_for("plugin.reload");
    ImGui::PopID();
  }
  ImGui::EndTable();
}

void EditorUi::draw_help() {
  if (help_text_.empty()) {
    Json r = ed_.run("help.docs", Json::object());
    help_text_ = r.str("markdown");
  }
  if (!help_cmd_.empty()) {
    if (ImGui::SmallButton("모든 명령")) open_help();
    ImGui::SameLine();
    if (ImGui::SmallButton("실행")) invoke(help_cmd_);
  }
  ImGui::BeginChild("##help", {0, 0}, kChildBorder);
  // 마크다운을 줄마다 간단히 보인다 (# 제목은 밝게, 코드 줄은 흐리게)
  size_t start = 0;
  while (start <= help_text_.size()) {
    size_t end = help_text_.find('\n', start);
    if (end == std::string::npos) end = help_text_.size();
    const std::string line = help_text_.substr(start, end - start);
    if (line.rfind("#", 0) == 0) {
      const size_t text_at = line.find_first_not_of("# ");
      ImGui::TextColored(kAmber, "%s", text_at == std::string::npos ? "" : line.c_str() + text_at);
    } else if (line.rfind("    ", 0) == 0 || line.rfind("```", 0) == 0) {
      ImGui::TextColored(kDim, "%s", line.c_str());
    } else {
      ImGui::TextWrapped("%s", line.c_str());
    }
    start = end + 1;
  }
  ImGui::EndChild();
}

void EditorUi::draw_settings() {
  Json r = ed_.run("settings.get", Json::object());
  if (!r.is_obj()) return;
  if (ImGui::BeginTable("##settings", 2, ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("이름", ImGuiTableColumnFlags_WidthFixed, 150.0f);
    ImGui::TableSetupColumn("값");
    for (auto& [k, ps] : members(r["schema"]["properties"])) {
      if (k == "keymap" || ps.flag("x-hidden", false)) continue;
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(ps.str("title", k).c_str());
      help_marker(ps.str("description"));
      ImGui::TableNextColumn();
      Json v = r["settings"].has(k) ? r["settings"][k] : ps["default"];
      if (schema_field(k.c_str(), ps, v).changed) {
        Json a = Json::object();
        a.set(k, v);
        run("settings.set", a);
      }
    }
    ImGui::EndTable();
  }
  ImGui::SeparatorText("단축키");
  if (!keymap_capture_.empty()) ImGui::TextColored(kAmber, "%s: 새 키를 누르세요 (Esc는 취소)", keymap_capture_.c_str());
  if (!keymap_message_.empty()) ImGui::TextColored(kAmber, "%s", keymap_message_.c_str());
  ImGui::SameLine();
  if (ImGui::SmallButton("모두 기본값")) run("keymap.reset");
  // 모든 명령 (키가 있는 것 먼저)
  auto keymap = ed_.keymap();
  std::map<std::string, int> key_count;
  for (auto& [c, ks] : keymap)
    for (auto& k : ks) ++key_count[k];
  if (!ImGui::BeginTable("##keys", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, {0, 0})) return;
  ImGui::TableSetupColumn("명령");
  ImGui::TableSetupColumn("키", ImGuiTableColumnFlags_WidthFixed, 160.0f);
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 110.0f);
  auto cmds = ed_.commands();
  std::stable_sort(cmds.begin(), cmds.end(), [&](auto& a, auto& b) { return keymap.count(a.name) > keymap.count(b.name); });
  for (auto& m : cmds) {
    ImGui::PushID(m.name.c_str());
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(m.title.c_str());
    tooltip_for(m.name);
    ImGui::TableNextColumn();
    auto it = keymap.find(m.name);
    if (it != keymap.end()) {
      for (size_t i = 0; i < it->second.size(); ++i) {
        if (i) ImGui::SameLine();
        const std::string& k = it->second[i];
        if (key_count[k] > 1) ImGui::TextColored(kRed, "%s (겹침)", k.c_str());
        else ImGui::TextUnformatted(k.c_str());
      }
    }
    ImGui::TableNextColumn();
    if (ImGui::SmallButton("바꾸기")) {
      keymap_capture_ = m.name;
      keymap_message_.clear();
    }
    if (it != keymap.end()) {
      ImGui::SameLine();
      if (ImGui::SmallButton("빼기")) {
        Json a = Json::object();
        a.set("command", m.name);
        a.set("keys", Json::array());
        run("keymap.set", a);
      }
    }
    ImGui::PopID();
  }
  ImGui::EndTable();
}

void EditorUi::draw_status() {
  Json s = ed_.status();
  std::string text = "고름 " + short_json(s["selection"]) + " · 노드 " + short_json(s["nodes"]) + " · 폴리곤 " +
                     short_json(s["triangles"]) + " · 셀 (" + short_json(s["cell"][0]) + ", " + short_json(s["cell"][1]) +
                     ")";
  ImGui::TextUnformatted(text.c_str());
  ImGui::SameLine();
  const std::string ms = "· " + short_json(s["frame_ms"]) + " ms";
  ImGui::TextColored(s.num("frame_ms", 0) > ed_.frame_budget_ms() ? kAmber : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s",
                     ms.c_str());
  if (ImGui::IsItemClicked()) {
    show_panel("perf", true);
    focus_panel("perf");
  }
  if (s.flag("shader_errors", false)) {
    ImGui::SameLine();
    ImGui::TextColored(kRed, "· %s", tr("셰이더 오류"));
    if (ImGui::IsItemClicked()) {
      show_panel("shaders", true);
      focus_panel("shaders");
    }
  }
  ImGui::SameLine();
  ImGui::TextColored(s.flag("dirty", false) ? kAmber : kGreen, "· %s", s.str("saved").c_str());
  const double warns = s.num("warnings", 0), errors = s.num("errors", 0);
  if (warns + errors > 0) {
    ImGui::SameLine();
    ImGui::TextColored(errors > 0 ? kRed : kAmber, "· 오류 %.0f 경고 %.0f", errors, warns);
    if (ImGui::IsItemClicked()) {
      focus_panel("log");
    }
  }
  const std::string scene = "씬 " + s.str("scene");
  ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(scene.c_str()).x - 16.0f);
  ImGui::TextColored(kDim, "%s", scene.c_str());
}

void EditorUi::draw_palette() {
  if (palette_open_ && !ImGui::IsPopupOpen("##palette")) ImGui::OpenPopup("##palette");
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + 60.0f}, ImGuiCond_Always, {0.5f, 0.0f});
  ImGui::SetNextWindowSize({std::min(620.0f, vp->WorkSize.x - 40.0f), 0});
  if (!ImGui::BeginPopup("##palette")) {
    palette_open_ = false;
    return;
  }
  if (!palette_open_) {
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return;
  }
  if (palette_focus_) {
    ImGui::SetKeyboardFocusHere();
    palette_focus_ = false;
  }
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (input_string("##q", &palette_query_, 0, "명령 이름으로 찾기")) palette_cursor_ = 0;
  Json args = Json::object();
  args.set("query", palette_query_);
  args.set("limit", 12);
  Json r = ed_.run("palette.search", args);
  const auto& list = r.is_obj() ? r["commands"] : Json::array();
  const int n = int(list.size());
  if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) palette_cursor_ = std::min(n - 1, palette_cursor_ + 1);
  if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) palette_cursor_ = std::max(0, palette_cursor_ - 1);
  std::string chosen;
  for (int i = 0; i < n; ++i) {
    const Json& c = list[size_t(i)];
    ImGui::PushID(i);
    std::string keys;
    for (auto& k : items(c["keys"])) keys += (keys.empty() ? "" : ", ") + k.as_str();
    std::string row = c.str("title") + (c.flag("needs_args", false) ? " ..." : "");
    if (ImGui::Selectable(row.c_str(), i == palette_cursor_)) chosen = c.str("name");
    tooltip_for(c.str("name"));
    ImGui::SameLine(ImGui::GetWindowWidth() * 0.55f);
    ImGui::TextColored(kDim, "%s", c.str("name").c_str());
    if (!keys.empty()) {
      ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(keys.c_str()).x - 20.0f);
      ImGui::TextColored(kAmber, "%s", keys.c_str());
    }
    ImGui::PopID();
  }
  if (n == 0) ImGui::TextColored(kDim, "맞는 명령이 없음");
  if (n > 0 && ImGui::IsKeyPressed(ImGuiKey_Enter)) chosen = list[size_t(std::clamp(palette_cursor_, 0, n - 1))].str("name");
  if (n > 0 && ImGui::IsKeyPressed(ImGuiKey_F1, false)) open_help(list[size_t(std::clamp(palette_cursor_, 0, n - 1))].str("name"));
  if (ImGui::IsKeyPressed(ImGuiKey_Escape)) palette_open_ = false;
  if (!chosen.empty()) {
    palette_open_ = false;
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    invoke(chosen);
    return;
  }
  ImGui::EndPopup();
}

void EditorUi::draw_form() {
  if (form_open_ && !ImGui::IsPopupOpen("명령 실행###form")) ImGui::OpenPopup("명령 실행###form");
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.35f}, ImGuiCond_Appearing, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({std::min(560.0f, vp->WorkSize.x - 40.0f), 0}, ImGuiCond_Appearing);
  if (!ImGui::BeginPopupModal("명령 실행###form", nullptr, ImGuiWindowFlags_NoSavedSettings)) return;
  if (!form_open_) {
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return;
  }
  auto m = ed_.meta(form_cmd_);
  if (!m) {
    form_open_ = false;
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return;
  }
  ImGui::TextUnformatted(m->title.c_str());
  ImGui::SameLine();
  ImGui::TextColored(kDim, "%s", m->name.c_str());
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextColored(kDim, "%s", m->description.c_str());
  ImGui::PopTextWrapPos();
  ImGui::Separator();
  // 명령 스키마로 칸을 만든다: MCP 도구가 받는 인자와 같다
  std::map<std::string, std::vector<editor::SchemaIssue>> issues;
  for (auto& i : editor::check_schema(m->schema, form_args_)) issues[i.path].push_back(i);
  schema_form(m->schema, form_args_, &issues);
  if (auto top = issues.find(""); top != issues.end())
    for (auto& i : top->second) ImGui::TextColored(kRed, "%s", i.reason.c_str());
  if (!form_error_.empty()) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(kRed, "%s", form_error_.c_str());
    ImGui::PopTextWrapPos();
  }
  ImGui::Separator();
  const bool ok = issues.empty();
  ImGui::BeginDisabled(!ok);
  const bool go = ImGui::Button("실행") || (ok && ImGui::IsKeyPressed(ImGuiKey_Enter) && !ImGui::IsAnyItemActive());
  ImGui::EndDisabled();
  ImGui::SameLine();
  const bool cancel = ImGui::Button("취소") || ImGui::IsKeyPressed(ImGuiKey_Escape);
  ImGui::SameLine();
  if (ImGui::Button("도움말")) open_help(form_cmd_);
  if (go) submit_form();
  if (cancel) {
    form_open_ = false;
    form_cmd_.clear();
  }
  if (!form_open_) ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

void EditorUi::draw_confirm() {
  if (confirm_open_ && !ImGui::IsPopupOpen("되돌리기 어려운 명령###confirm")) ImGui::OpenPopup("되돌리기 어려운 명령###confirm");
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f}, ImGuiCond_Appearing, {0.5f, 0.5f});
  if (!ImGui::BeginPopupModal("되돌리기 어려운 명령###confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    return;
  if (!confirm_open_) {
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return;
  }
  auto m = ed_.meta(confirm_cmd_);
  ImGui::TextUnformatted(m ? m->title.c_str() : confirm_cmd_.c_str());
  ImGui::TextColored(kAmber, "%s", confirm_reason_.c_str());
  ImGui::TextColored(kDim, "실행 취소(Ctrl+Z)로 되돌릴 수 없습니다.");
  if (confirm_args_.size()) ImGui::TextColored(kDim, "%s", short_json(confirm_args_).c_str());
  if (ImGui::Button("실행")) confirm(true);
  ImGui::SameLine();
  if (ImGui::Button("취소") || ImGui::IsKeyPressed(ImGuiKey_Escape)) confirm(false);
  if (!confirm_open_) ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

void EditorUi::open_view_menu() {
  if (context_request && context_request()) return;
  context_open_ = true;
  context_cmds_ = ed_.run("context.commands", Json::object());
  ImGui::OpenPopup("##context");
}

void EditorUi::draw_context_menu() {
  if (!ImGui::BeginPopup("##context")) return;
  if (context_cmds_.is_obj()) {
    ImGui::TextColored(kDim, "%s", context_cmds_.str("on") == "node" ? "고른 노드" : "씬");
    ImGui::Separator();
    for (auto& c : items(context_cmds_["commands"])) {
      const std::string name = c.str("name");
      std::string label = c.str("title") + (c.flag("needs_args", false) ? "..." : "");
      std::string keys = c["keys"].size() ? c["keys"][0].as_str() : "";
      if (ImGui::MenuItem(label.c_str(), keys.empty() ? nullptr : keys.c_str())) {
        context_open_ = false;
        invoke(name);
      }
      tooltip_for(name);
    }
  }
  ImGui::Separator();
  if (ImGui::MenuItem("명령 팔레트...", "Ctrl+K")) open_palette();
  ImGui::EndPopup();
}

void EditorUi::draw_toasts() {
  if (toasts_.empty()) return;
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  (void)dl;
  float y = view_.y + view_.h - 12.0f;
  for (size_t i = toasts_.size(); i-- > 0;) {
    Toast& t = toasts_[i];
    const std::string text = std::string(level_icon(t.level)) + "  " + t.message;
    const ImVec2 size = ImGui::CalcTextSize(text.c_str(), nullptr, false, 360.0f);
    const float h = size.y + 16.0f;
    y -= h;
    ImGui::SetNextWindowPos({view_.x + view_.w - 12.0f, y}, ImGuiCond_Always, {1.0f, 0.0f});
    ImGui::SetNextWindowBgAlpha(0.92f);
    const std::string id = "##toast" + std::to_string(i);
    if (ImGui::Begin(id.c_str(), nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
      ImGui::PushTextWrapPos(360.0f);
      ImGui::TextColored(level_color(t.level), "%s", text.c_str());
      ImGui::PopTextWrapPos();
      if (ImGui::IsWindowHovered()) {
        t.until = std::max(t.until, time_ + 1.0);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
          if (t.node) select_node(t.node);
          focus_panel("log");
          t.until = 0;
        }
      }
    }
    ImGui::End();
    y -= 6.0f;
  }
}

void EditorUi::draw_ai_overlay() {
  auto active = ed_.ai_activity(4.0);
  if (active.empty()) return;
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const ImU32 col = ImGui::GetColorU32(kAi);
  std::string names;
  for (auto& [id, ago] : active) {
    const editor::Node* n = ed_.scene().get(id);
    if (!n) continue;
    float sx = 0, sy = 0;
    if (project && project(id, &sx, &sy) && view_.contains(sx, sy)) {
      // 맥박처럼 커졌다 작아지는 고리
      const float pulse = 10.0f + 4.0f * float(std::sin(time_ * 6.0));
      dl->AddCircle({sx, sy}, pulse, col, 24, 2.5f);
      dl->AddText({sx + pulse + 4.0f, sy - 8.0f}, col, ("AI · " + n->name).c_str());
    }
    names += (names.empty() ? "" : ", ") + n->name;
  }
  if (names.empty()) return;
  const std::string text = "AI가 바꾸는 중: " + names;
  const ImVec2 pos{view_.x + 12.0f, view_.y + 10.0f};
  const ImVec2 size = ImGui::CalcTextSize(text.c_str());
  dl->AddRectFilled({pos.x - 6, pos.y - 4}, {pos.x + size.x + 6, pos.y + size.y + 4}, IM_COL32(30, 20, 50, 200), 4.0f);
  dl->AddText(pos, col, text.c_str());
}

// 인스펙터 변형 칸 옆 ◆ (328): 애니메이터 아래 관절이면 그 속성 키를 재생 헤드에 찍는다.
// 그 시각에 키가 있으면 빨간 ◆, 없으면 흐린 ◇.
void EditorUi::draw_key_button(const Json& info, const std::string& key) {
  if (key != "position" && key != "rotation" && key != "scale") return;
  const auto& ids = items(info["ids"]);
  if (ids.empty()) return;
  const editor::Scene& sc = ed_.scene();
  const NodeId id = NodeId(ids[0].as_num());
  const NodeId root = editor::anim::animator_of(sc, id);
  if (!root) return;
  const editor::anim::Animator an = editor::anim::parse(sc.get(root)->components["animator"]);
  const editor::anim::KeyTarget kt = editor::anim::key_target(an);
  bool has = false;
  if (kt.clip >= 0 && size_t(kt.clip) < an.clips.size())
    if (auto prop = editor::anim::prop_of(key))
      if (const auto* ch = an.clips[size_t(kt.clip)].find(editor::anim::path_of(sc, root, id), *prop))
        for (const auto& k : ch->keys) has = has || std::abs(k.t - kt.t) < 1e-4;
  ImGui::SameLine();
  ImGui::PushID(("key_" + key).c_str());
  ImGui::PushStyleColor(ImGuiCol_Text, has ? kRed : kDim);
  const bool press = ImGui::SmallButton(has ? "\xE2\x97\x86" : "\xE2\x97\x87");
  ImGui::PopStyleColor();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    ImGui::SetTooltip("%s", tr("재생 헤드 자리에 이 속성 키를 찍는다"));
  if (press) {
    Json a = Json::object();
    a.set("id", double(root));
    a.set("nodes", info["ids"]);
    Json props = Json::array();
    props.push(key);
    a.set("props", std::move(props));
    run("anim.key.set", a);
  }
  ImGui::PopID();
}

}  // namespace prism::ui

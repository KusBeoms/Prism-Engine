// ui 플러그인: 게임의 2D 화면(HTML·CSS·TS 페이지)을 다룬다 (에디터 재구성 계획서 7단계).
//
// - 2D 화면 목록: 이름, 진입 파일(화면 폴더 안 상대 경로), 보이는지. 앱(prism_app)은 "ui.screen" 토픽을 받아
//   웹뷰에 그 화면을 띄우거나 숨긴다. 에디터(사람)와 MCP(AI)가 같은 명령으로 목록을 바꾸고, 되돌리기 기록 하나를 같이 쓴다.
// - 게임 상태 값: 게임 코드가 ui.state.set으로 값(점수, 체력 등)을 넣으면 "ui.state" 토픽으로 나간다. 토픽은 버스가
//   프레임 끝에 한 번에 전달하고, 앱은 프레임마다 바뀐 값만 묶어 페이지에 한 번 보낸다. 게임 로직은 엔진에,
//   페이지는 보여 주기와 입력만 맡는다.
//
// 토픽 메시지는 JSON 글이다(명령이 불릴 때만 만든다. 프레임마다 만들지 않는다).
//   ui.screen: {"name","entry","visible"} 또는 {"name","removed":true}
//   ui.state:  {"key","value"}
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/plugin_abi.h"

namespace {

using prism::city::Json;

struct Screen {
  std::string name, entry;
  bool visible = false;
};

struct Ui {
  const PrismHostApiV1* host = nullptr;
  std::vector<Screen> screens;
  Json values = Json::object();  // 게임 상태 값 (키 → 값)
  uint32_t t_screen = 0, t_state = 0;

  Screen* find(const std::string& name) {
    for (auto& s : screens)
      if (s.name == name) return &s;
    return nullptr;
  }
  void publish(uint32_t topic, const Json& msg) const {
    const std::string text = msg.stringify();
    host->publish(host->host, topic, text.data(), uint32_t(text.size()));
  }
  void announce(const Screen& s) const {
    Json m = Json::object();
    m.set("name", s.name);
    m.set("entry", s.entry);
    m.set("visible", s.visible);
    publish(t_screen, m);
  }
  void announce_removed(const std::string& name) const {
    Json m = Json::object();
    m.set("name", name);
    m.set("removed", true);
    publish(t_screen, m);
  }
  Json list() const {
    Json a = Json::array();
    for (const auto& s : screens) {
      Json o = Json::object();
      o.set("name", s.name);
      o.set("entry", s.entry);
      o.set("visible", s.visible);
      a.arr().push_back(std::move(o));
    }
    Json r = Json::object();
    r.set("screens", std::move(a));
    return r;
  }
};

// 인자 JSON. 에디터 코어가 스키마로 먼저 검사하지만, 플러그인은 날것 C ABI로도 불리므로 다시 본다.
bool parse(const char* args, Json* out, PrismCommandCtx* ctx, const PrismHostApiV1* host) {
  const std::string text = args && *args ? args : "{}";
  if (!Json::valid(text)) {
    host->command_error(ctx, "인자가 JSON이 아님");
    return false;
  }
  *out = Json::parse(text);
  if (!out->is_obj()) {
    host->command_error(ctx, "인자는 객체여야 함");
    return false;
  }
  return true;
}

// 이름: 소문자·숫자·- 만 (1~40자). 진입 파일: 화면 폴더 밖으로 못 나가는 상대 경로.
bool valid_name(const std::string& n) {
  if (n.empty() || n.size() > 40) return false;
  for (char c : n)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  return true;
}
bool valid_entry(const std::string& e) {
  if (e.empty() || e.size() > 200 || e[0] == '/' || e[0] == '\\' || e.find(':') != std::string::npos) return false;
  if (e.find('\\') != std::string::npos) return false;
  size_t start = 0;
  while (start <= e.size()) {
    const size_t end = e.find('/', start);
    const std::string part = e.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (part.empty() || part == "..") return false;
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return true;
}

void ok(const Ui* u, PrismCommandCtx* ctx, const Json& r) { u->host->command_result(ctx, r.stringify().c_str()); }

int32_t screen_list(void* user, const char*, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  ok(u, ctx, u->list());
  return 0;
}

int32_t screen_add(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const std::string name = a.str("name"), entry = a.has("entry") ? a.str("entry") : "index.html";
  if (!valid_name(name)) return u->host->command_error(ctx, "이름은 소문자·숫자·- 1~40자"), 1;
  if (!valid_entry(entry)) return u->host->command_error(ctx, "진입 파일은 화면 폴더 안의 상대 경로여야 함 (.. 이나 / 로 시작 안 됨)"), 1;
  if (u->find(name)) return u->host->command_error(ctx, ("이미 있는 화면: " + name).c_str()), 1;
  Screen s{name, entry, a["visible"].is_bool() ? a["visible"].as_bool() : true};
  u->screens.push_back(s);
  u->announce(s);
  ok(u, ctx, u->list());
  return 0;
}

int32_t screen_remove(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const std::string name = a.str("name");
  for (size_t i = 0; i < u->screens.size(); ++i)
    if (u->screens[i].name == name) {
      u->screens.erase(u->screens.begin() + std::ptrdiff_t(i));
      u->announce_removed(name);
      ok(u, ctx, u->list());
      return 0;
    }
  u->host->command_error(ctx, ("없는 화면: " + name).c_str());
  return 1;
}

int32_t screen_show(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  Screen* s = u->find(a.str("name"));
  if (!s) return u->host->command_error(ctx, ("없는 화면: " + a.str("name")).c_str()), 1;
  s->visible = a["visible"].is_bool() ? a["visible"].as_bool() : true;
  u->announce(*s);
  ok(u, ctx, u->list());
  return 0;
}

// 되돌리기용 날것: 목록을 통째로 읽고 쓴다
int32_t ui_get(void* user, const char*, PrismCommandCtx* ctx) { return screen_list(user, nullptr, ctx); }

int32_t ui_put(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  if (!a["screens"].is_arr()) return u->host->command_error(ctx, "screens가 배열이 아님"), 1;
  std::vector<Screen> next;
  for (const auto& o : a["screens"].arr()) {
    if (!o.is_obj() || !valid_name(o.str("name")) || !valid_entry(o.str("entry")))
      return u->host->command_error(ctx, "screens 항목이 맞지 않음"), 1;
    next.push_back({o.str("name"), o.str("entry"), o["visible"].is_bool() && o["visible"].as_bool()});
  }
  for (const auto& old : u->screens) {
    bool kept = false;
    for (const auto& n : next) kept = kept || n.name == old.name;
    if (!kept) u->announce_removed(old.name);
  }
  u->screens = std::move(next);
  for (const auto& s : u->screens) u->announce(s);
  ok(u, ctx, u->list());
  return 0;
}

int32_t state_set(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const std::string key = a.str("key");
  if (key.empty() || key.size() > 64) return u->host->command_error(ctx, "key는 1~64자"), 1;
  const Json value = a.has("value") ? a["value"] : Json();
  u->values.set(key, value);
  Json m = Json::object();
  m.set("key", key);
  m.set("value", value);
  u->publish(u->t_state, m);
  Json r = Json::object();
  r.set("key", key);
  r.set("value", value);
  ok(u, ctx, r);
  return 0;
}

int32_t state_get(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  Json r = Json::object();
  if (a.has("key")) {
    const std::string key = a.str("key");
    r.set("key", key);
    r.set("value", u->values[key]);
  } else {
    r.set("values", u->values);
  }
  ok(u, ctx, r);
  return 0;
}

constexpr const char* kScreenItem =
    R"J({"type":"object","additionalProperties":false,"required":["name","entry","visible"],"properties":{"name":{"type":"string","title":"이름"},"entry":{"type":"string","title":"진입 파일"},"visible":{"type":"boolean","title":"보이기"}}})J";

std::string list_result() {
  return std::string(R"J("x-result":{"type":"object","additionalProperties":false,"required":["screens"],"properties":{"screens":{"type":"array","title":"화면","items":)J") +
         kScreenItem + "}}}";
}

constexpr const char* kName =
    R"J("name":{"type":"string","title":"이름","pattern":"^[a-z0-9-]{1,40}$","maxLength":40,"description":"소문자·숫자·- (예: hud, main-menu)"})J";
constexpr const char* kUndo = R"J("x-undo":{"read":"ui.get","write":"ui.put"})J";

int32_t reg(const PrismHostApiV1* host, void** out) {
  auto* u = new Ui;
  u->host = host;
  u->t_screen = host->topic_id(host->host, "ui.screen");
  u->t_state = host->topic_id(host->host, "ui.state");
  const std::string R = list_result();
  const std::string s_list = R"J({"type":"object","title":"2D 화면 목록","x-readonly":true,"x-group":"ui","x-panel":"2D 화면","additionalProperties":false,"properties":{},)J" + R + "}";
  const std::string s_add = std::string(R"J({"type":"object","title":"2D 화면 만들기","x-group":"ui","x-panel":"2D 화면 만들기",)J") + kUndo +
                            R"J(,"additionalProperties":false,"required":["name"],"properties":{)J" + kName +
                            R"J(,"entry":{"type":"string","title":"진입 파일","maxLength":200,"default":"index.html","description":"화면 폴더 안 상대 경로"},"visible":{"type":"boolean","title":"바로 보이기","default":true}},)J" + R + "}";
  const std::string s_remove = std::string(R"J({"type":"object","title":"2D 화면 빼기","x-group":"ui","x-panel":"2D 화면 빼기",)J") + kUndo +
                               R"J(,"additionalProperties":false,"required":["name"],"properties":{)J" + kName + "}," + R + "}";
  const std::string s_show = std::string(R"J({"type":"object","title":"2D 화면 보이기·숨기기","x-group":"ui","x-panel":"2D 화면 보이기",)J") + kUndo +
                             R"J(,"additionalProperties":false,"required":["name"],"properties":{)J" + kName +
                             R"J(,"visible":{"type":"boolean","title":"보이기","default":true}},)J" + R + "}";
  const std::string s_get = R"J({"type":"object","title":"2D 화면 표 읽기","x-readonly":true,"x-group":"ui","additionalProperties":false,"properties":{},)J" + R + "}";
  const std::string s_put = std::string(R"J({"type":"object","title":"2D 화면 표 쓰기","x-history":false,"x-group":"ui","x-ui":"none","x-ui-why":"되돌리기 기록이 부르는 날것 쓰기 (사람은 만들기·빼기·보이기를 쓴다)","additionalProperties":false,"required":["screens"],"properties":{"screens":{"type":"array","title":"화면","items":)J") +
                            kScreenItem + "}}," + R + "}";
  const std::string s_sset =
      R"J({"type":"object","title":"게임 상태 값 넣기","x-history":false,"x-group":"ui","x-panel":"게임 상태 값","additionalProperties":false,"required":["key"],"properties":{"key":{"type":"string","title":"키","minLength":1,"maxLength":64},"value":{"title":"값","description":"아무 JSON 값 (점수, 체력, 문구 등)"}},"x-result":{"type":"object","additionalProperties":false,"required":["key"],"properties":{"key":{"type":"string"},"value":{}}}})J";
  const std::string s_sget =
      R"J({"type":"object","title":"게임 상태 값 읽기","x-readonly":true,"x-group":"ui","additionalProperties":false,"properties":{"key":{"type":"string","title":"키 (비우면 전부)","maxLength":64}},"x-result":{"type":"object","properties":{"key":{"type":"string","title":"키"},"value":{"title":"값"},"values":{"type":"object","title":"값 전부"}}}})J";
  const PrismCommandDesc cmds[] = {
      {"ui.screen.list", "게임의 2D 화면(HTML·CSS·TS 페이지) 목록: 이름, 진입 파일, 보이는지", s_list.c_str(), screen_list, u},
      {"ui.screen.add", "2D 화면을 목록에 더한다. 진입 파일은 화면 폴더 안 상대 경로(기본 index.html). 앱은 보이는 화면을 웹뷰에 띄운다",
       s_add.c_str(), screen_add, u},
      {"ui.screen.remove", "2D 화면을 목록에서 뺀다 (파일은 지우지 않는다)", s_remove.c_str(), screen_remove, u},
      {"ui.screen.show", "2D 화면을 보이거나 숨긴다", s_show.c_str(), screen_show, u},
      {"ui.get", "2D 화면 표 전체 (되돌리기용 날것)", s_get.c_str(), ui_get, u},
      {"ui.put", "2D 화면 표를 통째로 쓴다 (되돌리기용 날것, 기록 안 함)", s_put.c_str(), ui_put, u},
      {"ui.state.set", "게임 상태 값을 넣는다. 2D 화면은 prism.on('state')로 바뀐 값을 프레임마다 한 번 묶어 받는다 (되돌리기 기록 없음)",
       s_sset.c_str(), state_set, u},
      {"ui.state.get", "게임 상태 값을 읽는다 (key가 없으면 전부)", s_sget.c_str(), state_get, u},
  };
  for (const auto& c : cmds)
    if (host->register_command(host->host, &c) != 0) {
      delete u;
      return 1;
    }
  // 다시 불러오기를 넘어 화면 표를 지킨다
  if (host->struct_size >= offsetof(PrismHostApiV1, state_get) + sizeof(host->state_get))
    if (const char* v = host->state_get(host->host, "screens"); v && Json::valid(v)) {
      const Json j = Json::parse(v);
      if (j.is_arr())
        for (const auto& o : j.arr())
          if (o.is_obj() && valid_name(o.str("name")) && valid_entry(o.str("entry")))
            u->screens.push_back({o.str("name"), o.str("entry"), o["visible"].is_bool() && o["visible"].as_bool()});
    }
  *out = u;
  return 0;
}

void shutdown(void* state) {
  auto* u = static_cast<Ui*>(state);
  if (u->host->struct_size >= offsetof(PrismHostApiV1, state_get) + sizeof(u->host->state_get))
    u->host->state_put(u->host->host, "screens", u->list()["screens"].stringify().c_str());
  delete u;
}

const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.ui", "0.1.0", 2, nullptr, 0, reg, shutdown};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_plugin_ui) { return &kDesc; }

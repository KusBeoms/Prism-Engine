// game 플러그인: 프로젝트를 앱으로 내보낼 때 쓰는 설정과, AI가 내보내기를 부탁하는 길.
//
// - game.settings.get/set: 이름, 앱 id, 버전, 첫 씬, 창 크기, 전체 화면, 아이콘. 프로젝트 파일(.prism)의 project.json "game" 칸에
//   저장된다(engine/src/editor/project_file.cpp). 에디터와 MCP가 같은 명령을 부르고 되돌리기가 된다.
// - game.export: 내보내기는 디스크에 앱을 쓰는 일이라 엔진이 하지 않는다. 여기 부탁을 남기면 에디터가 내보내기 창을 열고,
//   사람이 폴더를 고른다. 되어 가는 모습은 에디터가 game.export.report로 적고 game.export.status로 읽는다.
//
// 이름이 비면 프로젝트 파일 이름을, 첫 씬이 비면 저장할 때 보던 씬을 쓴다(editor-app/src/export).
#include <cstdint>
#include <string>

#include "prism/city/json.hpp"
#include "prism/plugin_abi.h"

namespace {

using prism::city::Json;

struct Game {
  const PrismHostApiV1* host = nullptr;
  Json settings;
  uint64_t request = 0;
  Json targets = Json::array();
  std::string state = "none", message;
};

Json defaults() {
  Json s = Json::object();
  s.set("name", "");
  s.set("id", "");
  s.set("version", "1.0.0");
  s.set("scene", "");
  s.set("width", 1280);
  s.set("height", 720);
  s.set("fullscreen", false);
  s.set("icon", "");
  return s;
}

int32_t fail(const Game* g, PrismCommandCtx* ctx, const std::string& why) {
  g->host->command_error(ctx, why.c_str());
  return 1;
}
void ok(const Game* g, PrismCommandCtx* ctx, const Json& r) { g->host->command_result(ctx, r.stringify().c_str()); }

bool parse(const Game* g, const char* args, Json* out, PrismCommandCtx* ctx) {
  const std::string text = args && *args ? args : "{}";
  if (Json::valid(text)) *out = Json::parse(text);
  if (out->is_obj()) return true;
  fail(g, ctx, "인자는 JSON 객체여야 함");
  return false;
}

// 앱 id: com.example.game 꼴. 맥 번들 id와 저장 폴더 이름이 된다
bool valid_id(const std::string& s) {
  if (s.size() > 100 || s.find('.') == std::string::npos) return false;
  bool start = true;
  for (const char c : s) {
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (start ? !letter : !(letter || (c >= '0' && c <= '9') || c == '-' || c == '.')) return false;
    start = c == '.';
  }
  return !start;
}
// 1.2.3 꼴 (칸마다 0~65535: 윈도우 실행 파일의 버전 칸이 16비트다)
bool valid_version(const std::string& s) {
  int parts = 0;
  size_t i = 0;
  while (i <= s.size()) {
    size_t end = s.find('.', i);
    if (end == std::string::npos) end = s.size();
    if (end == i || end - i > 5 || (end - i > 1 && s[i] == '0')) return false;
    long v = 0;
    for (size_t k = i; k < end; ++k) {
      if (s[k] < '0' || s[k] > '9') return false;
      v = v * 10 + (s[k] - '0');
    }
    if (v > 65535) return false;
    ++parts;
    i = end + 1;
  }
  return parts == 3;
}
bool png(const std::string& s) {
  return s.size() > 4 && (s.ends_with(".png") || s.ends_with(".PNG"));
}

// 준 칸만 바꾼다. 틀린 값이 하나라도 있으면 아무것도 바꾸지 않는다
bool merge(const Json& a, Json* s, std::string* why) {
  for (const char* k : {"name", "id", "version", "scene", "icon"}) {
    if (!a.has(k)) continue;
    if (!a[k].is_str()) return *why = std::string(k) + "는 글이어야 함", false;
    s->set(k, a[k].as_str());
  }
  for (const char* k : {"width", "height"}) {
    if (!a.has(k)) continue;
    const double v = a.num(k, 0);
    if (!(v >= 320 && v <= 7680)) return *why = "창 크기는 320~7680", false;
    s->set(k, double(int(v)));
  }
  if (a.has("fullscreen")) {
    if (!a["fullscreen"].is_bool()) return *why = "fullscreen은 참·거짓", false;
    s->set("fullscreen", a["fullscreen"].as_bool());
  }
  const std::string name = s->str("name"), id = s->str("id"), icon = s->str("icon");
  for (const char c : name)
    if (static_cast<unsigned char>(c) < 32 || c == 127 || std::string("/\\:*?\"<>|").find(c) != std::string::npos)
      return *why = "이름에 / \\ : * ? \" < > | 는 쓸 수 없음", false;
  if (name.size() > 100) return *why = "이름이 너무 김 (100바이트까지)", false;
  if (!name.empty() && (name[0] == '.' || name[0] == '-' || name[0] == ' ' || name.back() == '.' || name.back() == ' '))
    return *why = "이름은 점·빈칸·-로 시작하거나 점·빈칸으로 끝날 수 없음", false;
  if (!id.empty() && !valid_id(id)) return *why = "앱 id는 com.example.game 꼴 (영문자로 시작, 영문자·숫자·-)", false;
  if (!valid_version(s->str("version"))) return *why = "버전은 1.2.3 꼴 (칸마다 65535까지)", false;
  if (!icon.empty() && !png(icon)) return *why = "아이콘은 PNG 파일이어야 함", false;
  return true;
}

int32_t settings_get(void* user, const char*, PrismCommandCtx* ctx) {
  const auto* g = static_cast<Game*>(user);
  ok(g, ctx, g->settings);
  return 0;
}
int32_t settings_set(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* g = static_cast<Game*>(user);
  Json a;
  if (!parse(g, args, &a, ctx)) return 1;
  Json next = g->settings;
  std::string why;
  if (!merge(a, &next, &why)) return fail(g, ctx, why);
  g->settings = std::move(next);
  ok(g, ctx, g->settings);
  return 0;
}
// 통째로 바꾼다: 되돌리기와 프로젝트 열기. 없는 칸은 기본값
int32_t settings_put(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* g = static_cast<Game*>(user);
  Json a;
  if (!parse(g, args, &a, ctx)) return 1;
  Json next = defaults();
  std::string why;
  if (!merge(a, &next, &why)) return fail(g, ctx, why);
  g->settings = std::move(next);
  ok(g, ctx, g->settings);
  return 0;
}

Json status(const Game* g) {
  Json r = Json::object();
  r.set("id", double(g->request));
  r.set("state", g->state);
  r.set("targets", g->targets);
  r.set("message", g->message);
  return r;
}
int32_t export_ask(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* g = static_cast<Game*>(user);
  Json a;
  if (!parse(g, args, &a, ctx)) return 1;
  if (g->state == "running") return fail(g, ctx, "이미 내보내는 중");
  ++g->request;
  g->targets = a["targets"].is_arr() ? a["targets"] : Json::array();
  g->state = "asked";
  g->message = "에디터의 내보내기 창에서 사람이 폴더를 고르고 시작해야 함";
  ok(g, ctx, status(g));
  return 0;
}
int32_t export_status(void* user, const char*, PrismCommandCtx* ctx) {
  const auto* g = static_cast<Game*>(user);
  ok(g, ctx, status(g));
  return 0;
}
int32_t export_report(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* g = static_cast<Game*>(user);
  Json a;
  if (!parse(g, args, &a, ctx)) return 1;
  g->state = a.str("state");
  g->message = a.str("message");
  ok(g, ctx, status(g));
  return 0;
}

constexpr const char* kFields =
    R"J("name":{"type":"string","title":"게임 이름","maxLength":100,"default":"","description":"창 제목과 앱 파일 이름. 비우면 프로젝트 파일 이름"},
"id":{"type":"string","title":"앱 id","maxLength":100,"default":"","description":"com.example.game 꼴. 저장 자료가 이 이름의 자리에 남으니 한 번 내면 바꾸지 않는다. 비우면 프로젝트마다 저절로 정한다"},
"version":{"type":"string","title":"버전","maxLength":17,"default":"1.0.0","description":"1.2.3 꼴"},
"scene":{"type":"string","title":"첫 씬","maxLength":400,"default":"","description":"켜면 처음 여는 씬 이름. 비우면 저장할 때 보던 씬"},
"width":{"type":"integer","title":"창 너비","minimum":320,"maximum":7680,"default":1280},
"height":{"type":"integer","title":"창 높이","minimum":320,"maximum":7680,"default":720},
"fullscreen":{"type":"boolean","title":"전체 화면으로 시작","default":false},
"icon":{"type":"string","title":"아이콘 (PNG)","maxLength":1000,"default":"","description":"정사각형 PNG 파일 경로 (512×512 권장). 비우면 Prism 아이콘"})J";
constexpr const char* kTarget = R"J({"type":"string","enum":["mac-arm64","mac-x64","win-x64","linux-x64","web"]})J";

std::string obj(const char* title, const std::string& flags, const std::string& props, const std::string& result) {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"game",)J" + flags +
         R"J("additionalProperties":false,"properties":{)J" + props + R"J(},"x-result":{"type":"object","properties":{)J" + result + "}}}";
}

int32_t reg(const PrismHostApiV1* host, void** out) {
  auto* g = new Game;
  g->host = host;
  g->settings = defaults();
  const std::string st = std::string(R"J("id":{"type":"integer","title":"요청 번호"},"state":{"type":"string","title":"상태","enum":["none","asked","running","done","failed","cancelled"]},"targets":{"type":"array","title":"대상","items":)J") +
                         kTarget + R"J(},"message":{"type":"string","title":"안내"})J";
  const std::string get = obj("게임 설정", R"J("x-readonly":true,)J", "", kFields);
  const std::string set = obj("게임 설정", R"J("x-panel":"게임 설정","x-undo":{"read":"game.settings.get","write":"game.settings.put"},)J", kFields, kFields);
  const std::string put = obj("게임 설정 통째로 쓰기", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"되돌리기와 프로젝트 열기가 부르는 날것 쓰기 (사람은 game.settings.set을 쓴다)",)J", kFields, kFields);
  const std::string ask = obj("앱으로 내보내기", R"J("x-history":false,"x-panel":"앱으로 내보내기",)J",
                              std::string(R"J("targets":{"type":"array","title":"대상","maxItems":5,"uniqueItems":true,"items":)J") + kTarget + "}", st);
  const std::string stat = obj("내보내기 상태", R"J("x-readonly":true,)J", "", st);
  const std::string rep = obj("내보내기 상태 적기", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"에디터가 내보내며 저절로 적는다",)J",
                              R"J("state":{"type":"string","title":"상태","enum":["none","running","done","failed","cancelled"]},"message":{"type":"string","title":"안내","maxLength":4000})J", st);
  const PrismCommandDesc cmds[] = {
      {"game.settings.get", "앱으로 내보낼 때 쓰는 게임 설정: 이름, 앱 id, 버전, 첫 씬, 창 크기, 전체 화면, 아이콘", get.c_str(), settings_get, g},
      {"game.settings.set", "게임 설정을 바꾼다. 준 칸만 바뀌고 프로젝트 파일(.prism)에 저장된다", set.c_str(), settings_set, g},
      {"game.settings.put", "게임 설정을 통째로 쓴다 (되돌리기용 날것, 기록 안 함)", put.c_str(), settings_put, g},
      {"game.export", "프로젝트를 에디터 없이 켜지는 앱으로 내보내기를 부탁한다. 에디터에 내보내기 창이 열리고, 폴더를 고르고 시작하는 것은 사람이 한다. game.export.status로 결과를 본다", ask.c_str(), export_ask, g},
      {"game.export.status", "앱으로 내보내기의 상태: asked(사람을 기다림), running, done, failed, cancelled", stat.c_str(), export_status, g},
      {"game.export.report", "에디터가 내보내기 상태를 적는다", rep.c_str(), export_report, g},
  };
  for (const auto& c : cmds)
    if (host->register_command(host->host, &c) != 0) {
      delete g;
      return 1;
    }
  *out = g;
  return 0;
}

void shutdown(void* state) { delete static_cast<Game*>(state); }

const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.game", "0.1.0", 2, nullptr, 0, reg, shutdown};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_plugin_game) { return &kDesc; }

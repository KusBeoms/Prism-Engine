// ui 플러그인: 게임의 2D 화면(HTML·CSS·TS 페이지)을 다룬다 (에디터 재구성 계획서 7·8단계).
//
// - 2D 화면 목록: 이름, 진입 파일(화면 폴더 안 상대 경로), 보이는지. 앱(prism_app)은 "ui.screen" 토픽을 받아
//   웹뷰에 그 화면을 띄우거나 숨긴다. 에디터(사람)와 MCP(AI)가 같은 명령으로 목록을 바꾸고, 되돌리기 기록 하나를 같이 쓴다.
// - 화면 파일(8단계): 화면마다 글 파일(HTML·CSS·TS·JS·JSON·SVG)을 갖는다. ui.file.*로 읽고 쓰며 되돌리기가 된다.
//   화면 폴더(ui.root.set)가 정해져 있으면 바뀔 때마다 <폴더>/screens.json과 <폴더>/<화면>/<파일>에 쓴다.
//   에디터는 씬 파일 옆 <씬>.assets/ui를 화면 폴더로 정해 씬과 같이 저장한다. 파일을 지우는 명령은 없다.
//   TS는 에디터가 JS로 바꿔 ui.file.compiled로 넣는다(앱 웹뷰는 JS만 읽는다).
// - 미리보기 그림(8단계): ui.preview.capture가 요청을 남기면 에디터가 미리보기를 그려 ui.preview.put으로 돌려주고,
//   ui.preview.get이 PNG를 MCP 그림으로 낸다 (view.screenshot과 같은 꼴). 에디터 창이 없으면 그림은 오지 않는다.
// - 게임 상태 값: 게임 코드가 ui.state.set으로 값(점수, 체력 등)을 넣으면 "ui.state" 토픽으로 나간다. 토픽은 버스가
//   프레임 끝에 한 번에 전달하고, 앱은 프레임마다 바뀐 값만 묶어 페이지에 한 번 보낸다. 게임 로직은 엔진에,
//   페이지는 보여 주기와 입력만 맡는다.
//
// 토픽 메시지는 JSON 글이다(명령이 불릴 때만 만든다. 프레임마다 만들지 않는다).
//   ui.screen: {"name","entry","visible"} (+ 파일이 바뀌었으면 "changed":true) 또는 {"name","removed":true}
//   ui.state:  {"key","value"}
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/plugin_abi.h"

namespace {

using prism::city::Json;
namespace fs = std::filesystem;

constexpr size_t kMaxFile = 512 * 1024;     // 화면 파일 하나
constexpr size_t kMaxFiles = 64;            // 화면 하나의 파일 수
constexpr size_t kMaxPreview = 8u << 20;    // 미리보기 PNG(base64 글) 하나

struct Screen {
  std::string name, entry;
  bool visible = false;
  std::map<std::string, std::string> files;  // 화면 폴더 안 상대 경로 → 글
};

struct Shot {
  uint64_t id = 0;
  std::string name;
  int width = 1280, height = 720;
  std::string data;  // base64 PNG (비면 아직)
};

struct Ui {
  const PrismHostApiV1* host = nullptr;
  std::vector<Screen> screens;
  Json values = Json::object();  // 게임 상태 값 (키 → 값)
  uint32_t t_screen = 0, t_state = 0;
  std::string root;              // 화면 폴더 (비면 메모리에만)
  std::vector<Shot> shots;       // 미리보기 요청과 그림 (화면마다 마지막 것)
  uint64_t next_shot = 1;

  Screen* find(const std::string& name) {
    for (auto& s : screens)
      if (s.name == name) return &s;
    return nullptr;
  }
  void publish(uint32_t topic, const Json& msg) const {
    const std::string text = msg.stringify();
    host->publish(host->host, topic, text.data(), uint32_t(text.size()));
  }
  void announce(const Screen& s, bool changed = false) const {
    Json m = Json::object();
    m.set("name", s.name);
    m.set("entry", s.entry);
    m.set("visible", s.visible);
    if (changed) m.set("changed", true);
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
  // 되돌리기용: 파일 글까지
  Json full() const {
    Json a = Json::array();
    for (const auto& s : screens) {
      Json o = Json::object();
      o.set("name", s.name);
      o.set("entry", s.entry);
      o.set("visible", s.visible);
      Json f = Json::object();
      for (const auto& [p, t] : s.files) f.set(p, t);
      o.set("files", std::move(f));
      a.push(std::move(o));
    }
    Json r = Json::object();
    r.set("screens", std::move(a));
    return r;
  }

  // ---- 화면 폴더에 쓰기 (실패는 알림으로 남기고 메모리 값은 그대로)
  bool write_text(const fs::path& p, const std::string& text, std::string* why) const {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    if (!o) {
      *why = "쓸 수 없음: " + p.generic_string();
      return false;
    }
    o.write(text.data(), std::streamsize(text.size()));
    return bool(o);
  }
  bool save_list(std::string* why) const {
    if (root.empty()) return true;
    return write_text(fs::path(root) / "screens.json", list()["screens"].stringify(), why);
  }
  bool save_file(const Screen& s, const std::string& path, std::string* why) const {
    if (root.empty()) return true;
    return write_text(fs::path(root) / s.name / path, s.files.at(path), why);
  }
  bool save_all(std::string* why) const {
    if (!save_list(why)) return false;
    for (const auto& s : screens)
      for (const auto& [p, t] : s.files)
        if (!save_file(s, p, why)) return false;
    return true;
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
std::string ext_of(const std::string& p) {
  const size_t dot = p.find_last_of('.');
  return dot == std::string::npos ? std::string() : p.substr(dot + 1);
}
// 화면 파일로 둘 수 있는 글 파일
bool valid_file(const std::string& p) {
  if (!valid_entry(p)) return false;
  static const char* kExt[] = {"html", "css", "ts", "js", "json", "svg", "txt", "md"};
  const std::string e = ext_of(p);
  for (const char* k : kExt)
    if (e == k) return true;
  return false;
}

void ok(const Ui* u, PrismCommandCtx* ctx, const Json& r) { u->host->command_result(ctx, r.stringify().c_str()); }
int32_t fail(const Ui* u, PrismCommandCtx* ctx, const std::string& why) {
  u->host->command_error(ctx, why.c_str());
  return 1;
}
void warn(const Ui* u, const std::string& why) {
  if (u->host->log) u->host->log(u->host->host, PRISM_LOG_WARN, "prism.ui", why.c_str());
}

// 새 화면의 처음 파일: 진입 HTML, 스타일, TS. 앱 웹뷰는 app.js를 읽고, 에디터가 app.ts를 바꿔 넣는다.
void template_files(Screen& s) {
  const std::string title = s.name;
  s.files[s.entry] =
      "<!doctype html>\n<html lang=\"ko\">\n<head>\n  <meta charset=\"utf-8\">\n  <title>" + title +
      "</title>\n  <link rel=\"stylesheet\" href=\"style.css\">\n</head>\n<body>\n  <main id=\"hud\">\n"
      "    <div class=\"score\">점수 <span id=\"score\">0</span></div>\n  </main>\n"
      "  <script type=\"module\" src=\"app.js\"></script>\n</body>\n</html>\n";
  s.files["style.css"] =
      "/* 3D 화면 위에 겹친다: 배경은 투명하게 둔다 */\nhtml, body { margin: 0; background: transparent; }\n"
      "#hud { position: fixed; top: 16px; left: 16px; font: 600 18px system-ui, sans-serif; color: #fff;\n"
      "  text-shadow: 0 1px 2px rgba(0, 0, 0, 0.6); }\n.score { padding: 6px 12px; border-radius: 8px; background: rgba(0, 0, 0, 0.35); }\n";
  s.files["app.ts"] =
      "// 게임 상태 값(ui.state.set)을 받아 보여 준다. prism 객체는 앱(웹뷰)과 에디터 미리보기가 넣는다.\n"
      "// 엔진 명령도 부를 수 있다: prism.call('scene.create', {shape: 'box'})\n\n"
      "const score = document.getElementById('score')!;\nprism.on('state', (values) => {\n"
      "  if (typeof values.score === 'number') score.textContent = String(values.score);\n});\n";
  s.files["app.js"] =
      "const score = document.getElementById('score');\nprism.on('state', (values) => {\n"
      "  if (typeof values.score === 'number') score.textContent = String(values.score);\n});\n";
}

// 휴대폰·태블릿의 조작 화면: 왼쪽 스틱, 오른쪽 둘러보기와 단추. 스크립트가 없고 속성만 있다 (engine/apps/app/touch.js가 읽는다)
void touch_files(Screen& s) {
  s.files[s.entry] =
      "<!doctype html>\n<html lang=\"ko\">\n<head>\n  <meta charset=\"utf-8\">\n  <title>" + s.name +
      "</title>\n  <link rel=\"stylesheet\" href=\"style.css\">\n</head>\n<body>\n"
      "  <!-- 터치 기기에서만 보인다. 이름은 입력 표의 동작이다. 스틱은 왼쪽·오른쪽·위·아래 순서 -->\n"
      "  <main data-touch>\n    <div class=\"look\" data-look=\"1.5\"></div>\n"
      "    <div class=\"stick\" data-stick=\"left right forward back\"><i></i></div>\n    <div class=\"buttons\">\n"
      "      <button data-action=\"use\">쓰기</button>\n      <button data-action=\"run\">뛰기</button>\n"
      "      <button data-action=\"jump\">점프</button>\n    </div>\n  </main>\n</body>\n</html>\n";
  s.files["style.css"] =
      "html, body { margin: 0; background: transparent; }\n.look { position: fixed; inset: 0 0 0 45%; }\n"
      ".stick { position: fixed; left: max(24px, env(safe-area-inset-left)); bottom: max(24px, env(safe-area-inset-bottom)); width: 132px; height: 132px;\n"
      "  border-radius: 50%; background: rgba(0, 0, 0, 0.3); border: 2px solid rgba(255, 255, 255, 0.5); box-sizing: border-box; }\n"
      "/* --x --y는 스틱을 민 만큼 (-1~1) */\n"
      ".stick i { position: absolute; left: 50%; top: 50%; width: 56px; height: 56px; margin: -28px; border-radius: 50%; background: rgba(255, 255, 255, 0.8);\n"
      "  transform: translate(calc(var(--x, 0) * 36px), calc(var(--y, 0) * 36px)); }\n"
      ".buttons { position: fixed; right: max(24px, env(safe-area-inset-right)); bottom: max(24px, env(safe-area-inset-bottom)); display: flex; gap: 12px; }\n"
      ".buttons button { width: 68px; height: 68px; border-radius: 50%; border: 2px solid rgba(255, 255, 255, 0.5); background: rgba(0, 0, 0, 0.4); color: #fff;\n"
      "  font: 600 15px system-ui, sans-serif; }\n.buttons button.held { background: rgba(255, 255, 255, 0.45); }\n";
}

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
  if (!valid_name(name)) return fail(u, ctx, "이름은 소문자·숫자·- 1~40자");
  if (!valid_entry(entry)) return fail(u, ctx, "진입 파일은 화면 폴더 안의 상대 경로여야 함 (.. 이나 / 로 시작 안 됨)");
  if (u->find(name)) return fail(u, ctx, "이미 있는 화면: " + name);
  Screen s{name, entry, a["visible"].is_bool() ? a["visible"].as_bool() : true, {}};
  if (!a["template"].is_bool() || a["template"].as_bool()) {
    if (ext_of(entry) != "html") return fail(u, ctx, "처음 파일을 만들려면 진입 파일이 .html이어야 함 (template:false면 상관없음)");
    if (a.str("kind") == "touch") touch_files(s);
    else template_files(s);
  }
  u->screens.push_back(s);
  std::string why;
  if (!u->save_list(&why)) warn(u, why);
  for (const auto& [p, t] : s.files)
    if (!u->save_file(s, p, &why)) warn(u, why);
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
      std::string why;
      if (!u->save_list(&why)) warn(u, why);
      u->announce_removed(name);
      ok(u, ctx, u->list());
      return 0;
    }
  return fail(u, ctx, "없는 화면: " + name);
}

int32_t screen_show(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  Screen* s = u->find(a.str("name"));
  if (!s) return fail(u, ctx, "없는 화면: " + a.str("name"));
  s->visible = a["visible"].is_bool() ? a["visible"].as_bool() : true;
  std::string why;
  if (!u->save_list(&why)) warn(u, why);
  u->announce(*s);
  ok(u, ctx, u->list());
  return 0;
}

// 되돌리기용 날것: 표를 파일 글까지 통째로 읽고 쓴다
int32_t ui_get(void* user, const char*, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  ok(u, ctx, u->full());
  return 0;
}

int32_t ui_put(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  if (!a["screens"].is_arr()) return fail(u, ctx, "screens가 배열이 아님");
  std::vector<Screen> next;
  for (const auto& o : a["screens"].arr()) {
    if (!o.is_obj() || !valid_name(o.str("name")) || !valid_entry(o.str("entry"))) return fail(u, ctx, "screens 항목이 맞지 않음");
    Screen s{o.str("name"), o.str("entry"), o["visible"].is_bool() && o["visible"].as_bool(), {}};
    if (o["files"].is_obj())
      for (const auto& [p, t] : o["files"].obj()) {
        if (!valid_file(p) || !t.is_str() || t.as_str().size() > kMaxFile) return fail(u, ctx, "screens 파일이 맞지 않음: " + p);
        s.files[p] = t.as_str();
      }
    next.push_back(std::move(s));
  }
  for (const auto& old : u->screens) {
    bool kept = false;
    for (const auto& n : next) kept = kept || n.name == old.name;
    if (!kept) u->announce_removed(old.name);
  }
  // 글이 달라진 화면은 앱이 다시 읽게 알린다
  std::vector<bool> changed(next.size(), false);
  for (size_t i = 0; i < next.size(); ++i) {
    const Screen* old = u->find(next[i].name);
    changed[i] = !old || old->files != next[i].files;
  }
  u->screens = std::move(next);
  std::string why;
  if (!u->save_all(&why)) warn(u, why);
  for (size_t i = 0; i < u->screens.size(); ++i) u->announce(u->screens[i], changed[i]);
  ok(u, ctx, u->list());
  return 0;
}

Json file_list(const Screen& s) {
  Json files = Json::array();
  for (const auto& [p, t] : s.files) {
    Json f = Json::object();
    f.set("path", p);
    f.set("size", double(t.size()));
    files.push(std::move(f));
  }
  Json r = Json::object();
  r.set("name", s.name);
  r.set("entry", s.entry);
  r.set("files", std::move(files));
  return r;
}

int32_t file_list_cmd(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const Screen* s = u->find(a.str("name"));
  if (!s) return fail(u, ctx, "없는 화면: " + a.str("name"));
  ok(u, ctx, file_list(*s));
  return 0;
}

int32_t file_get(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const Screen* s = u->find(a.str("name"));
  if (!s) return fail(u, ctx, "없는 화면: " + a.str("name"));
  const auto it = s->files.find(a.str("path"));
  if (it == s->files.end()) return fail(u, ctx, "없는 파일: " + a.str("path") + " (ui.file.list로 찾는다)");
  Json r = Json::object();
  r.set("name", s->name);
  r.set("path", it->first);
  r.set("text", it->second);
  ok(u, ctx, r);
  return 0;
}

// 파일 쓰기 (compiled면 TS를 바꾼 JS: 기록에 안 남고, 짝 .ts가 있어야 한다)
int32_t file_write(Ui* u, const char* args, PrismCommandCtx* ctx, bool compiled) {
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  Screen* s = u->find(a.str("name"));
  if (!s) return fail(u, ctx, "없는 화면: " + a.str("name"));
  const std::string path = a.str("path");
  if (!valid_file(path)) return fail(u, ctx, "파일 경로는 화면 폴더 안 상대 경로이고 html·css·ts·js·json·svg·txt·md여야 함: " + path);
  if (!a["text"].is_str()) return fail(u, ctx, "text가 글이 아님");
  const std::string& text = a["text"].as_str();
  if (text.size() > kMaxFile) return fail(u, ctx, "파일이 너무 큼 (512KB까지)");
  if (compiled) {
    if (ext_of(path) != "js") return fail(u, ctx, "compiled는 .js 파일만");
    if (!s->files.count(path.substr(0, path.size() - 2) + "ts")) return fail(u, ctx, "짝 .ts 파일이 없음: " + path);
  }
  if (!s->files.count(path) && s->files.size() >= kMaxFiles) return fail(u, ctx, "화면 하나에 파일은 64개까지");
  const bool same = s->files.count(path) && s->files[path] == text;
  s->files[path] = text;
  std::string why;
  if (!same && !u->save_file(*s, path, &why)) warn(u, why);
  if (!same) u->announce(*s, true);
  Json r = Json::object();
  r.set("name", s->name);
  r.set("path", path);
  r.set("size", double(text.size()));
  r.set("changed", !same);
  ok(u, ctx, r);
  return 0;
}
int32_t file_set(void* user, const char* args, PrismCommandCtx* ctx) { return file_write(static_cast<Ui*>(user), args, ctx, false); }
int32_t file_compiled(void* user, const char* args, PrismCommandCtx* ctx) { return file_write(static_cast<Ui*>(user), args, ctx, true); }

// 화면 폴더: load면 폴더의 screens.json과 파일을 읽어 표를 바꾸고, 아니면 지금 표를 폴더에 쓴다
int32_t root_set(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const std::string path = a.str("path");
  const bool load = !a["load"].is_bool() || a["load"].as_bool();
  u->root = path;
  Json r = Json::object();
  r.set("path", path);
  if (path.empty()) {
    r.set("loaded", false);
    ok(u, ctx, r);
    return 0;
  }
  const fs::path list = fs::path(path) / "screens.json";
  std::error_code ec;
  if (load && fs::exists(list, ec)) {
    std::ifstream in(list, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    if (!Json::valid(ss.str())) return fail(u, ctx, "screens.json이 맞지 않음: " + list.generic_string());
    // arr()는 이 값 안을 가리킨다: 임시 값을 그대로 돌면 사라진 뒤를 읽는다(C++23 전 컴파일러)
    const Json parsed = Json::parse(ss.str());
    if (!parsed.is_arr()) return fail(u, ctx, "screens.json이 맞지 않음: " + list.generic_string());
    std::vector<Screen> next;
    for (const auto& o : parsed.arr()) {
      if (!o.is_obj() || !valid_name(o.str("name")) || !valid_entry(o.str("entry"))) continue;
      Screen s{o.str("name"), o.str("entry"), o["visible"].is_bool() && o["visible"].as_bool(), {}};
      const fs::path dir = fs::path(path) / s.name;
      if (fs::is_directory(dir, ec))
        for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
          if (!it->is_regular_file(ec)) continue;
          const std::string rel = fs::relative(it->path(), dir, ec).generic_string();
          if (ec || !valid_file(rel) || it->file_size(ec) > kMaxFile || s.files.size() >= kMaxFiles) continue;
          std::ifstream f(it->path(), std::ios::binary);
          std::stringstream t;
          t << f.rdbuf();
          s.files[rel] = t.str();
        }
      next.push_back(std::move(s));
    }
    for (const auto& old : u->screens) u->announce_removed(old.name);
    u->screens = std::move(next);
    for (const auto& s : u->screens) u->announce(s, true);
    r.set("loaded", true);
  } else if (load) {
    // 읽을 표가 없는 폴더(화면 없는 씬): 빈 표로
    for (const auto& old : u->screens) u->announce_removed(old.name);
    u->screens.clear();
    r.set("loaded", false);
  } else {
    std::string why;
    if (!u->save_all(&why)) return fail(u, ctx, why);
    r.set("loaded", false);
  }
  r.set("screens", double(u->screens.size()));
  ok(u, ctx, r);
  return 0;
}

int32_t root_get(void* user, const char*, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json r = Json::object();
  r.set("path", u->root);
  ok(u, ctx, r);
  return 0;
}

// ---- 미리보기 그림
Shot* shot_of(Ui* u, const std::string& name) {
  for (auto& s : u->shots)
    if (s.name == name) return &s;
  return nullptr;
}

int32_t preview_capture(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const std::string name = a.str("name");
  if (!u->find(name)) return fail(u, ctx, "없는 화면: " + name);
  Shot* s = shot_of(u, name);
  if (!s) {
    u->shots.push_back({});
    s = &u->shots.back();
  }
  s->id = u->next_shot++;
  s->name = name;
  s->width = int(a.num("width", 1280));
  s->height = int(a.num("height", 720));
  s->data.clear();
  Json r = Json::object();
  r.set("id", double(s->id));
  r.set("name", name);
  r.set("note", "에디터가 미리보기를 그리면 ui.preview.get으로 받는다 (ready가 거짓이면 조금 뒤 다시)");
  ok(u, ctx, r);
  return 0;
}

int32_t preview_pending(void* user, const char*, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json list = Json::array();
  for (const auto& s : u->shots)
    if (s.data.empty()) {
      Json o = Json::object();
      o.set("id", double(s.id));
      o.set("name", s.name);
      o.set("width", double(s.width));
      o.set("height", double(s.height));
      list.push(std::move(o));
    }
  Json r = Json::object();
  r.set("requests", std::move(list));
  ok(u, ctx, r);
  return 0;
}

int32_t preview_put(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const uint64_t id = uint64_t(a.num("id", 0));
  const std::string data = a.str("data");
  if (data.size() > kMaxPreview) return fail(u, ctx, "그림이 너무 큼");
  if (data.rfind("iVBORw0KGgo", 0) != 0) return fail(u, ctx, "PNG(base64)가 아님");
  for (auto& s : u->shots)
    if (s.id == id) {
      s.data = data;
      Json r = Json::object();
      r.set("id", double(id));
      r.set("name", s.name);
      ok(u, ctx, r);
      return 0;
    }
  return fail(u, ctx, "없는 요청: " + std::to_string(id));
}

int32_t preview_get(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const Shot* s = shot_of(u, a.str("name"));
  if (!s) return fail(u, ctx, "그 화면의 미리보기 요청이 없음 (ui.preview.capture를 먼저 부른다)");
  Json r = Json::object();
  r.set("id", double(s->id));
  r.set("name", s->name);
  r.set("width", double(s->width));
  r.set("height", double(s->height));
  r.set("ready", !s->data.empty());
  if (!s->data.empty()) {
    r.set("mimeType", "image/png");
    r.set("data", s->data);
  } else {
    r.set("note", "아직 그림이 없음. 에디터 창이 열려 있어야 그린다");
  }
  ok(u, ctx, r);
  return 0;
}

int32_t state_set(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* u = static_cast<Ui*>(user);
  Json a;
  if (!parse(args, &a, ctx, u->host)) return 1;
  const std::string key = a.str("key");
  if (key.empty() || key.size() > 64) return fail(u, ctx, "key는 1~64자");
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
    R"J({"type":"object","additionalProperties":false,"required":["name","entry","visible"],"properties":{"name":{"type":"string","title":"이름"},"entry":{"type":"string","title":"진입 파일"},"visible":{"type":"boolean","title":"보이기"},"files":{"type":"object","title":"파일 (경로 → 글)","additionalProperties":{"type":"string"}}}})J";

std::string list_result() {
  return std::string(R"J("x-result":{"type":"object","additionalProperties":false,"required":["screens"],"properties":{"screens":{"type":"array","title":"화면","items":)J") +
         kScreenItem + "}}}";
}

constexpr const char* kName =
    R"J("name":{"type":"string","title":"이름","pattern":"^[a-z0-9-]{1,40}$","maxLength":40,"description":"소문자·숫자·- (예: hud, main-menu)"})J";
constexpr const char* kPath =
    R"J("path":{"type":"string","title":"파일","minLength":1,"maxLength":200,"description":"화면 폴더 안 상대 경로 (예: index.html, style.css, app.ts)"})J";
constexpr const char* kUndo = R"J("x-undo":{"read":"ui.get","write":"ui.put"})J";

std::string obj(const char* title, const std::string& flags, const std::string& props, const std::string& tail = "") {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"ui",)J" + flags +
         R"J("additionalProperties":false,"properties":{)J" + props + "}" + (tail.empty() ? "" : "," + tail) + "}";
}

int32_t reg(const PrismHostApiV1* host, void** out) {
  auto* u = new Ui;
  u->host = host;
  u->t_screen = host->topic_id(host->host, "ui.screen");
  u->t_state = host->topic_id(host->host, "ui.state");
  const std::string R = list_result();
  const std::string undo = std::string(kUndo) + ",";
  const std::string s_list = obj("2D 화면 목록", R"J("x-readonly":true,"x-panel":"2D 화면",)J", "", R);
  const std::string s_add = obj("2D 화면 만들기", R"J("x-panel":"2D 화면 만들기",)J" + undo,
                                std::string(kName) +
                                    R"J(,"entry":{"type":"string","title":"진입 파일","maxLength":200,"default":"index.html","description":"화면 폴더 안 상대 경로"},"visible":{"type":"boolean","title":"바로 보이기","default":true},"template":{"type":"boolean","title":"처음 파일 만들기","default":true,"description":"진입 HTML·style.css·app.ts(와 바꾼 app.js)"},"kind":{"type":"string","title":"처음 파일의 종류","enum":["basic","touch"],"default":"basic","description":"touch: 휴대폰·태블릿의 스틱과 단추 (data-stick·data-action·data-look)"})J",
                                R"J("required":["name"],)J" + R);
  const std::string s_remove = obj("2D 화면 빼기", R"J("x-panel":"2D 화면 빼기",)J" + undo, kName, R"J("required":["name"],)J" + R);
  const std::string s_show = obj("2D 화면 보이기·숨기기", R"J("x-panel":"2D 화면 보이기",)J" + undo,
                                 std::string(kName) + R"J(,"visible":{"type":"boolean","title":"보이기","default":true})J",
                                 R"J("required":["name"],)J" + R);
  const std::string s_get = obj("2D 화면 표 읽기", R"J("x-readonly":true,)J", "", R);
  const std::string s_put = obj("2D 화면 표 쓰기", R"J("x-history":false,"x-ui":"none","x-ui-why":"되돌리기 기록이 부르는 날것 쓰기 (사람은 만들기·빼기·보이기·파일 고치기를 쓴다)",)J",
                                std::string(R"J("screens":{"type":"array","title":"화면","items":)J") + kScreenItem + "}",
                                R"J("required":["screens"],)J" + R);
  const std::string file_item = R"J({"type":"object","properties":{"path":{"type":"string","title":"파일"},"size":{"type":"integer","title":"크기(바이트)"}}})J";
  const std::string s_flist = obj("2D 화면 파일 목록", R"J("x-readonly":true,)J", kName,
                                  R"J("required":["name"],"x-result":{"type":"object","properties":{"name":{"type":"string","title":"화면"},"entry":{"type":"string","title":"진입 파일"},"files":{"type":"array","title":"파일","items":)J" +
                                      file_item + "}}}");
  const std::string s_fget = obj("2D 화면 파일 읽기", R"J("x-readonly":true,)J", std::string(kName) + "," + kPath,
                                 R"J("required":["name","path"],"x-result":{"type":"object","properties":{"name":{"type":"string","title":"화면"},"path":{"type":"string","title":"파일"},"text":{"type":"string","title":"글"}}})J");
  const std::string write_result =
      R"J("x-result":{"type":"object","properties":{"name":{"type":"string","title":"화면"},"path":{"type":"string","title":"파일"},"size":{"type":"integer","title":"크기(바이트)"},"changed":{"type":"boolean","title":"바뀜"}}})J";
  const std::string text = R"J(,"text":{"type":"string","title":"글","maxLength":524288,"x-multiline":true})J";
  const std::string s_fset = obj("2D 화면 파일 쓰기", R"J("x-panel":"2D 화면 파일",)J" + undo, std::string(kName) + "," + kPath + text,
                                 R"J("required":["name","path","text"],)J" + write_result);
  const std::string s_fcomp = obj("TS를 바꾼 JS 넣기", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"에디터가 .ts를 고칠 때 저절로 바꿔 넣는다",)J",
                                  std::string(kName) + "," + kPath + text, R"J("required":["name","path","text"],)J" + write_result);
  const std::string s_rset = obj("2D 화면 폴더", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"에디터가 씬을 열고 저장할 때 씬 옆 폴더로 정한다",)J",
                                 R"J("path":{"type":"string","title":"폴더","maxLength":1000},"load":{"type":"boolean","title":"폴더에서 읽기","default":true})J",
                                 R"J("required":["path"],"x-result":{"type":"object","properties":{"path":{"type":"string","title":"폴더"},"loaded":{"type":"boolean","title":"읽음"},"screens":{"type":"integer","title":"화면 수"}}})J");
  const std::string s_rget = obj("2D 화면 폴더 읽기", R"J("x-readonly":true,)J", "", R"J("x-result":{"type":"object","properties":{"path":{"type":"string","title":"폴더"}}})J");
  const std::string s_pcap = obj("2D 화면 미리보기 그림 뜨기", R"J("x-history":false,"x-panel":"2D 화면 미리보기",)J",
                                 std::string(kName) +
                                     R"J(,"width":{"type":"integer","title":"너비","minimum":64,"maximum":3840,"default":1280},"height":{"type":"integer","title":"높이","minimum":64,"maximum":2160,"default":720})J",
                                 R"J("required":["name"],"x-result":{"type":"object","properties":{"id":{"type":"integer","title":"요청"},"name":{"type":"string","title":"화면"},"note":{"type":"string","title":"안내"}}})J");
  const std::string s_ppend = obj("미리보기 그림 요청", R"J("x-readonly":true,"x-human-only":true,"x-ui":"none","x-ui-why":"에디터가 그릴 그림 요청을 가져가는 길",)J", "",
                                  R"J("x-result":{"type":"object","properties":{"requests":{"type":"array","title":"요청","items":{"type":"object","properties":{"id":{"type":"integer","title":"요청"},"name":{"type":"string","title":"화면"},"width":{"type":"integer","title":"너비"},"height":{"type":"integer","title":"높이"}}}}}})J");
  const std::string s_pput = obj("미리보기 그림 넣기", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"에디터가 그린 그림을 돌려주는 길",)J",
                                 R"J("id":{"type":"integer","minimum":1,"title":"요청"},"data":{"type":"string","title":"PNG (base64)","maxLength":8388608})J",
                                 R"J("required":["id","data"])J");
  const std::string s_pget = obj("2D 화면 미리보기 그림 받기", R"J("x-readonly":true,)J", kName,
                                 R"J("required":["name"],"x-result":{"type":"object","properties":{"id":{"type":"integer","title":"요청"},"name":{"type":"string","title":"화면"},"ready":{"type":"boolean","title":"그림 있음"},"width":{"type":"integer","title":"너비"},"height":{"type":"integer","title":"높이"},"mimeType":{"type":"string","title":"그림 형식"},"data":{"type":"string","title":"PNG (base64)"},"note":{"type":"string","title":"안내"}}})J");
  const std::string s_sset = obj("게임 상태 값 넣기", R"J("x-history":false,"x-panel":"게임 상태 값",)J",
                                 R"J("key":{"type":"string","title":"키","minLength":1,"maxLength":64},"value":{"title":"값","description":"아무 JSON 값 (점수, 체력, 문구 등)"})J",
                                 R"J("required":["key"],"x-result":{"type":"object","additionalProperties":false,"required":["key"],"properties":{"key":{"type":"string","title":"키"},"value":{"title":"값"}}})J");
  const std::string s_sget = obj("게임 상태 값 읽기", R"J("x-readonly":true,)J", R"J("key":{"type":"string","title":"키 (비우면 전부)","maxLength":64})J",
                                 R"J("x-result":{"type":"object","properties":{"key":{"type":"string","title":"키"},"value":{"title":"값"},"values":{"type":"object","title":"값 전부"}}})J");
  const PrismCommandDesc cmds[] = {
      {"ui.screen.list", "게임의 2D 화면(HTML·CSS·TS 페이지) 목록: 이름, 진입 파일, 보이는지", s_list.c_str(), screen_list, u},
      {"ui.screen.add", "2D 화면을 만든다. template(기본 참)이면 진입 HTML·style.css·app.ts(와 바꾼 app.js)를 만든다. kind가 touch면 터치 스틱·단추 화면이다. 진입 파일은 화면 폴더 안 상대 경로(기본 index.html). 앱은 보이는 화면을 웹뷰에 띄운다",
       s_add.c_str(), screen_add, u},
      {"ui.screen.remove", "2D 화면을 목록에서 뺀다 (폴더의 파일은 지우지 않는다)", s_remove.c_str(), screen_remove, u},
      {"ui.screen.show", "2D 화면을 보이거나 숨긴다", s_show.c_str(), screen_show, u},
      {"ui.get", "2D 화면 표 전체와 파일 글 (되돌리기용 날것)", s_get.c_str(), ui_get, u},
      {"ui.put", "2D 화면 표를 파일 글까지 통째로 쓴다 (되돌리기용 날것, 기록 안 함)", s_put.c_str(), ui_put, u},
      {"ui.file.list", "2D 화면의 파일 목록 (경로, 크기)", s_flist.c_str(), file_list_cmd, u},
      {"ui.file.get", "2D 화면 파일의 글을 읽는다", s_fget.c_str(), file_get, u},
      {"ui.file.set", "2D 화면 파일을 쓴다 (없으면 만든다). html·css·ts·js·json·svg·txt·md, 512KB까지. 에디터는 .ts를 고치면 같은 이름 .js로 바꿔 넣는다. 앱은 보이는 화면을 다시 읽는다",
       s_fset.c_str(), file_set, u},
      {"ui.file.compiled", "TS를 바꾼 JS를 넣는다 (짝 .ts가 있는 .js만, 기록 안 함)", s_fcomp.c_str(), file_compiled, u},
      {"ui.root.set", "2D 화면 폴더를 정한다. load(기본)면 폴더의 screens.json과 파일을 읽고(없으면 빈 표), 아니면 지금 화면을 폴더에 쓴다. 빈 글이면 메모리에만 둔다",
       s_rset.c_str(), root_set, u},
      {"ui.root.get", "2D 화면 폴더", s_rget.c_str(), root_get, u},
      {"ui.preview.capture", "2D 화면 미리보기 그림을 요청한다. 에디터가 그리면 ui.preview.get으로 PNG를 받는다 (AI가 화면을 본다)", s_pcap.c_str(),
       preview_capture, u},
      {"ui.preview.pending", "에디터가 그릴 미리보기 요청", s_ppend.c_str(), preview_pending, u},
      {"ui.preview.put", "에디터가 그린 미리보기 그림을 넣는다", s_pput.c_str(), preview_put, u},
      {"ui.preview.get", "2D 화면 미리보기 그림 (PNG). ready가 거짓이면 조금 뒤 다시 부른다", s_pget.c_str(), preview_get, u},
      {"ui.state.set", "게임 상태 값을 넣는다. 2D 화면은 prism.on('state')로 바뀐 값을 프레임마다 한 번 묶어 받는다 (되돌리기 기록 없음)",
       s_sset.c_str(), state_set, u},
      {"ui.state.get", "게임 상태 값을 읽는다 (key가 없으면 전부)", s_sget.c_str(), state_get, u},
  };
  for (const auto& c : cmds)
    if (host->register_command(host->host, &c) != 0) {
      delete u;
      return 1;
    }
  // 다시 불러오기를 넘어 화면 표와 폴더를 지킨다
  if (host->struct_size >= offsetof(PrismHostApiV1, state_get) + sizeof(host->state_get)) {
    if (const char* v = host->state_get(host->host, "screens"); v && Json::valid(v)) {
      const Json j = Json::parse(v);
      if (j.is_obj() && j["screens"].is_arr()) {
        u->root = j.str("root");
        for (const auto& o : j["screens"].arr())
          if (o.is_obj() && valid_name(o.str("name")) && valid_entry(o.str("entry"))) {
            Screen s{o.str("name"), o.str("entry"), o["visible"].is_bool() && o["visible"].as_bool(), {}};
            if (o["files"].is_obj())
              for (const auto& [p, t] : o["files"].obj())
                if (valid_file(p) && t.is_str()) s.files[p] = t.as_str();
            u->screens.push_back(std::move(s));
          }
      }
    }
  }
  *out = u;
  return 0;
}

void shutdown(void* state) {
  auto* u = static_cast<Ui*>(state);
  if (u->host->struct_size >= offsetof(PrismHostApiV1, state_get) + sizeof(u->host->state_get)) {
    Json j = u->full();
    j.set("root", u->root);
    u->host->state_put(u->host->host, "screens", j.stringify().c_str());
  }
  delete u;
}

const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.ui", "0.2.0", 2, nullptr, 0, reg, shutdown};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_plugin_ui) { return &kDesc; }

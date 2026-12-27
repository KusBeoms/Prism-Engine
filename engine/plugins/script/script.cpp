// script 플러그인: 게임 스크립트(TS)와 입력 표를 들고, 플레이 방식 "game"에서 QuickJS로 돌린다 (runner.cpp).
//
// - 스크립트 파일: 상대 경로 → 글. 노드의 script 컴포넌트가 파일 이름으로 가리킨다. TS는 에디터가 JS로 바꿔
//   script.file.compiled로 넣는다(엔진에는 변환기가 없다). JS가 없으면 TS 글을 그대로 돌려 본다.
// - 폴더(script.root.set)가 정해져 있으면 바뀔 때마다 <폴더>/scripts.json(파일 목록과 입력 표)과 파일을 쓴다.
//   에디터는 씬 옆 <씬>.assets/scripts를, .prism은 풀어 둔 scripts/를 쓴다. 폴더의 파일을 지우지는 않는다.
// - 막기: 폴더에서 읽어 온 스크립트는 사람이 켜기 전(script.allow)에는 돌지 않는다. script.allow는 MCP에 나오지 않는다.
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/editor/input_defaults.hpp"
#include "prism/game_abi.h"
#include "prism/net_abi.h"
#include "prism/plugin_abi.h"
#include "runner.hpp"
#include "templates.hpp"
#include "values.hpp"

namespace {

using prism::city::Json;
namespace fs = std::filesystem;

constexpr size_t kMaxFile = 512 * 1024, kMaxFiles = 500;
constexpr const char* kIndex = "scripts.json";

struct Files {
  std::map<std::string, std::string> files;
  // 돌릴 JS: 짝 .js가 있으면 그것, 없으면 글 그대로
  const std::string* source(const std::string& path) const {
    if (path.ends_with(".ts") && files.count(path))
      if (auto it = files.find(path.substr(0, path.size() - 2) + "js"); it != files.end()) return &it->second;
    auto it = files.find(path);
    return it == files.end() ? nullptr : &it->second;
  }
};

struct Scripts : Files {
  const PrismHostApiV1* host = nullptr;
  Json input = Json::object();  // 기본 표에서 바꾼 동작만
  std::string root;
  bool blocked = false;
  PrismGameRunnerV1 service{};
  prism::script::Breakpoints points;  // 저장하지 않는다
  const PrismGameHostV1* game = nullptr;
  std::unique_ptr<prism::script::Runner> runner;
  // 끝난 뒤에도 script.status로 볼 수 있게 남긴다
  std::vector<prism::script::Failure> last_failures;

  // 게임 서버 주소는 연결 플러그인이 들고, 프로젝트에는 여기서 같이 저장한다
  const PrismNetV1* net() const { return static_cast<const PrismNetV1*>(host->service_get(host->host, PRISM_NET_SERVICE)); }
  void set_server(const std::string& url) const {
    const PrismNetV1* n = net();
    if (n && !n->set_server(n->user, url.c_str())) warn("scripts.json의 서버 주소가 맞지 않아 쓰지 않음: " + url);
  }
  Json table() const {
    Json t = Json::parse(prism::editor::kDefaultActions);
    for (const auto& [name, keys] : input.obj()) t.set(name, keys);
    return t;
  }
  Json full() const {
    Json f = Json::object();
    for (const auto& [p, t] : files) f.set(p, t);
    Json r = Json::object();
    r.set("files", std::move(f));
    r.set("input", input);
    return r;
  }
  bool write_text(const fs::path& p, const std::string& text, std::string* why) const {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    if (o) o.write(text.data(), std::streamsize(text.size()));
    if (o) return true;
    *why = "쓸 수 없음: " + p.generic_string();
    return false;
  }
  bool save_index(std::string* why) const {
    if (root.empty()) return true;
    Json list = Json::array();
    for (const auto& [p, t] : files) list.push(p);
    Json j = Json::object();
    j.set("files", std::move(list));
    j.set("input", input);
    if (const PrismNetV1* n = net(); n && *n->server(n->user)) {
      Json server = Json::object();
      server.set("server", std::string(n->server(n->user)));
      j.set("net", std::move(server));
    }
    return write_text(fs::path(root) / kIndex, j.stringify(), why);
  }
  bool save_file(const std::string& p, std::string* why) const { return root.empty() || write_text(fs::path(root) / p, files.at(p), why); }
  bool save_all(std::string* why) const {
    if (!save_index(why)) return false;
    return std::all_of(files.begin(), files.end(), [&](const auto& f) { return save_file(f.first, why); });
  }
  void warn(const std::string& why) const { host->log(host->host, PRISM_LOG_WARN, "prism.script", why.c_str()); }
};

bool parse(const char* args, Json* out, PrismCommandCtx* ctx, const PrismHostApiV1* host) {
  const std::string text = args && *args ? args : "{}";
  if (Json::valid(text)) {
    *out = Json::parse(text);
    if (out->is_obj()) return true;
  }
  host->command_error(ctx, "인자는 JSON 객체여야 함");
  return false;
}

// 스크립트 폴더 안 상대 경로: 글자·숫자·_·-·. 와 /
bool valid_path(const std::string& p) {
  if (p.empty() || p.size() > 200 || p == kIndex) return false;
  size_t start = 0;
  while (start <= p.size()) {
    const size_t end = std::min(p.find('/', start), p.size());
    const std::string part = p.substr(start, end - start);
    if (part.empty() || part[0] == '.') return false;
    for (const char c : part)
      if (static_cast<unsigned char>(c) < 0x80 && !std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '.' && c != ' ') return false;
    start = end + 1;
  }
  return p.ends_with(".ts") || p.ends_with(".js") || p.ends_with(".json");
}

void ok(const Scripts* s, PrismCommandCtx* ctx, const Json& r) { s->host->command_result(ctx, r.stringify().c_str()); }
int32_t fail(const Scripts* s, PrismCommandCtx* ctx, const std::string& why) {
  s->host->command_error(ctx, why.c_str());
  return 1;
}

#define COMMAND(name)                                                    \
  int32_t name(void* user, const char* args, PrismCommandCtx* ctx) {    \
    auto* s = static_cast<Scripts*>(user);                               \
    Json a;                                                              \
    if (!parse(args, &a, ctx, s->host)) return 1;

COMMAND(list_cmd)
  Json list = Json::array();
  for (const auto& [p, t] : s->files) {
    if (p.ends_with(".js") && s->files.count(p.substr(0, p.size() - 2) + "ts")) continue;  // 바꾼 JS
    Json f = Json::object();
    f.set("path", p);
    f.set("size", double(t.size()));
    f.set("script", t.find("extends Script") != std::string::npos);
    f.set("compiled", !p.ends_with(".ts") || s->files.count(p.substr(0, p.size() - 2) + "js") > 0);
    f.set("values", prism::script::public_values(t));
    list.push(std::move(f));
  }
  Json r = Json::object();
  r.set("files", std::move(list));
  r.set("blocked", s->blocked);
  ok(s, ctx, r);
  return 0;
}

COMMAND(get_file)
  const auto it = s->files.find(a.str("path"));
  if (it == s->files.end()) return fail(s, ctx, "없는 스크립트: " + a.str("path") + " (script.list로 찾는다)");
  Json r = Json::object();
  r.set("path", it->first);
  r.set("text", it->second);
  ok(s, ctx, r);
  return 0;
}

int32_t write_file(Scripts* s, PrismCommandCtx* ctx, const std::string& path, const std::string& text) {
  const bool fresh = !s->files.count(path), same = !fresh && s->files[path] == text;
  if (fresh && s->files.size() >= kMaxFiles) return fail(s, ctx, "스크립트 파일은 500개까지");
  std::string why;
  if (!same) {
    s->files[path] = text;
    // 옛 JS가 남아 돌지 않게: 에디터가 다시 바꿔 넣는다
    if (path.ends_with(".ts")) s->files.erase(path.substr(0, path.size() - 2) + "js");
    if (!s->save_file(path, &why) || !s->save_index(&why)) s->warn(why);
  }
  Json r = Json::object();
  r.set("path", path);
  r.set("size", double(text.size()));
  r.set("changed", !same);
  ok(s, ctx, r);
  return 0;
}

COMMAND(set_file)
  const std::string path = a.str("path"), text = a.str("text");
  if (!valid_path(path)) return fail(s, ctx, "파일은 스크립트 폴더 안 상대 경로이고 .ts·.js·.json이어야 함: " + path);
  if (text.size() > kMaxFile) return fail(s, ctx, "파일이 너무 큼 (512KB까지)");
  return write_file(s, ctx, path, text);
}

COMMAND(compiled_file)
  const std::string path = a.str("path"), text = a.str("text");
  if (!valid_path(path) || !path.ends_with(".js") || !s->files.count(path.substr(0, path.size() - 2) + "ts")) return fail(s, ctx, "짝 .ts 스크립트가 없음: " + path);
  if (text.size() > kMaxFile) return fail(s, ctx, "파일이 너무 큼 (512KB까지)");
  return write_file(s, ctx, path, text);
}

COMMAND(add_file)
  std::string path = a.str("path");
  if (path.find('.') == std::string::npos) path += ".ts";
  if (!valid_path(path) || !path.ends_with(".ts")) return fail(s, ctx, "새 스크립트는 .ts 파일이어야 함: " + path);
  if (s->files.count(path)) return fail(s, ctx, "이미 있는 스크립트: " + path);
  const auto* t = prism::script::find_template(a.str("template", "empty"));
  if (!t) return fail(s, ctx, "없는 틀: " + a.str("template"));
  if (s->files.size() + 1 >= kMaxFiles) return fail(s, ctx, "스크립트 파일은 500개까지");
  const std::string js = path.substr(0, path.size() - 2) + "js";
  s->files[path] = t->text;
  s->files[js] = prism::script::stripped(t->text);
  std::string why;
  if (!s->save_file(path, &why) || !s->save_file(js, &why) || !s->save_index(&why)) s->warn(why);
  Json r = Json::object();
  r.set("path", path);
  r.set("text", s->files[path]);
  ok(s, ctx, r);
  return 0;
}

COMMAND(remove_file)
  const std::string path = a.str("path");
  if (!s->files.erase(path)) return fail(s, ctx, "없는 스크립트: " + path);
  if (path.ends_with(".ts")) s->files.erase(path.substr(0, path.size() - 2) + "js");
  std::string why;
  if (!s->save_index(&why)) s->warn(why);
  Json r = Json::object();
  r.set("path", path);
  ok(s, ctx, r);
  return 0;
}

COMMAND(get_all)
  (void)a;
  ok(s, ctx, s->full());
  return 0;
}

COMMAND(put_all)
  if (!a["files"].is_obj()) return fail(s, ctx, "files가 객체가 아님");
  std::map<std::string, std::string> next;
  for (const auto& [p, t] : a["files"].obj()) {
    if (!valid_path(p) || !t.is_str() || t.as_str().size() > kMaxFile) return fail(s, ctx, "맞지 않는 파일: " + p);
    next[p] = t.as_str();
  }
  s->files = std::move(next);
  s->input = a["input"].is_obj() ? a["input"] : Json::object();
  std::string why;
  if (!s->save_all(&why)) s->warn(why);
  Json r = Json::object();
  r.set("files", double(s->files.size()));
  ok(s, ctx, r);
  return 0;
}

std::string read_text(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

COMMAND(root_set)
  s->root = a.str("path");
  const fs::path root(s->root);
  if (s->root.empty()) {
    if (a.flag("load", true)) {  // 새 프로젝트
      s->files.clear();
      s->input = Json::object();
      s->blocked = false;
      s->set_server("");
    }
  } else if (a.flag("load", true)) {
    s->files.clear();
    s->input = Json::object();
    s->set_server("");
    std::error_code ec;
    std::vector<std::string> names;
    if (const fs::path index = root / kIndex; fs::exists(index, ec)) {
      const std::string text = read_text(index);
      const Json j = Json::valid(text) ? Json::parse(text) : Json();
      if (!j.is_obj()) return fail(s, ctx, "scripts.json이 맞지 않음: " + index.generic_string());
      if (j["input"].is_obj()) s->input = j["input"];
      if (j["net"].is_obj()) s->set_server(j["net"].str("server"));
      if (j["files"].is_arr())
        for (const Json& f : j["files"].arr())
          if (f.is_str()) names.push_back(f.as_str());
    } else if (fs::is_directory(root, ec)) {  // 목록 없이 파일만 둔 폴더
      for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) names.push_back(fs::relative(it->path(), root, ec).generic_string());
    }
    for (const std::string& n : names) {
      const fs::path f = root / n;
      if (!valid_path(n) || s->files.size() >= kMaxFiles || !fs::is_regular_file(f, ec) || fs::is_symlink(f, ec) || fs::file_size(f, ec) > kMaxFile) continue;
      s->files[n] = read_text(f);
    }
    s->blocked = !s->files.empty();
  } else {
    std::string why;
    if (!s->save_all(&why)) return fail(s, ctx, why);
  }
  Json r = Json::object();
  r.set("path", s->root);
  r.set("files", double(s->files.size()));
  r.set("blocked", s->blocked);
  ok(s, ctx, r);
  return 0;
}

COMMAND(root_get)
  (void)a;
  Json r = Json::object();
  r.set("path", s->root);
  ok(s, ctx, r);
  return 0;
}

COMMAND(allow)
  s->blocked = !a.flag("on", true);
  Json r = Json::object();
  r.set("blocked", s->blocked);
  ok(s, ctx, r);
  return 0;
}

COMMAND(input_get)
  (void)a;
  Json r = Json::object();
  r.set("actions", s->table());
  r.set("changed", s->input);
  ok(s, ctx, r);
  return 0;
}

COMMAND(input_set)
  if (!a["actions"].is_obj()) return fail(s, ctx, "actions가 객체가 아님");
  Json next = a.flag("reset", false) ? Json::object() : s->input;
  for (const auto& [name, keys] : a["actions"].obj()) {
    bool good = !name.empty() && name.size() <= 40 && std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
    if (keys.is_arr() && keys.size() <= 16)
      for (const Json& k : keys.arr()) good = good && k.is_str() && !k.as_str().empty() && k.as_str().size() <= 32;
    else good = good && keys.is_null();
    if (!good) return fail(s, ctx, "동작 이름은 소문자·숫자·-, 값은 키 이름 목록(16개까지)이나 null이어야 함: " + name);
    if (keys.is_null()) next.erase(name);
    else next.set(name, keys);
  }
  if (next.size() > 100) return fail(s, ctx, "동작은 100개까지");
  s->input = std::move(next);
  std::string why;
  if (!s->save_index(&why)) s->warn(why);
  Json r = Json::object();
  r.set("actions", s->table());
  r.set("changed", s->input);
  ok(s, ctx, r);
  return 0;
}

COMMAND(event)
  if (!s->runner) return fail(s, ctx, "게임이 돌고 있지 않음");
  s->runner->event(a.str("name"), a.has("data") ? a["data"].stringify() : "null");
  ok(s, ctx, Json::object());
  return 0;
}

COMMAND(status)
  (void)a;
  Json r = Json::object();
  r.set("running", s->runner != nullptr);
  r.set("blocked", s->blocked);
  r.set("scripts", s->runner ? s->runner->scripts() : 0);
  r.set("frame_ms", s->runner ? s->runner->frame_ms() : 0.0);
  r.set("memory", s->runner ? double(s->runner->memory()) : 0.0);
  Json errors = Json::array();
  for (const auto& f : s->runner ? s->runner->failures() : s->last_failures) {
    Json e = Json::object();
    e.set("node", double(f.node));
    e.set("message", f.message);
    errors.push(std::move(e));
  }
  r.set("errors", std::move(errors));
  ok(s, ctx, r);
  return 0;
}

Json debug_json(Scripts* s) {
  prism::script::Debugger* d = s->runner ? s->runner->debugger() : nullptr;
  Json r = Json::object(), list = Json::array();
  for (const auto& [file, lines] : s->points.lines)
    for (const int line : lines) {
      Json p = Json::object();
      p.set("path", file);
      p.set("line", line);
      p.set("at", d ? d->line_of(file, line) : 0);
      list.push(std::move(p));
    }
  r.set("breakpoints", std::move(list));
  r.set("running", s->runner != nullptr);
  r.set("armed", d != nullptr);
  r.set("stopped", d ? d->state() : Json());
  return r;
}
COMMAND(debug_state)
  (void)a;
  ok(s, ctx, debug_json(s));
  return 0;
}
COMMAND(debug_break)
  const std::string path = a.str("path");
  const int line = int(a.num("line", 0));
  if (a.flag("on", true)) {
    if (!s->files.count(path)) return fail(s, ctx, "없는 스크립트: " + path);
    s->points.lines[path].insert(line);
  } else if (const auto it = s->points.lines.find(path); it != s->points.lines.end()) {
    it->second.erase(line);
    if (it->second.empty()) s->points.lines.erase(it);
  }
  if (s->runner && s->runner->debugger()) s->runner->debugger()->changed();
  ok(s, ctx, debug_json(s));
  return 0;
}
COMMAND(debug_clear)
  (void)a;
  s->points.lines.clear();
  if (s->runner && s->runner->debugger()) s->runner->debugger()->changed();
  ok(s, ctx, debug_json(s));
  return 0;
}
COMMAND(debug_step)
  using prism::script::Step;
  const std::string kind = a.has("kind") ? a.str("kind") : "over";
  const Step step = kind == "into" ? Step::Into : kind == "out" ? Step::Out : kind == "back" ? Step::Back : kind == "continue" ? Step::Continue : Step::Over;
  const auto debugger = [&] { return s->runner ? s->runner->debugger() : nullptr; };
  if (!debugger()) return fail(s, ctx, s->runner ? "중단점 없이 시작한 게임이다. 중단점을 걸고 다시 시작한다" : "게임이 돌고 있지 않음");
  if (!debugger()->stopped() && step != Step::Continue) return fail(s, ctx, "중단점에 멈춰 있지 않음");
  if (!debugger()->move(step)) {
    int32_t good = 0;
    if (step == Step::Continue) {
      s->game->command(s->game->host, "play.pause", R"({"on":false})", &good);
    } else {
      for (int i = 0; i < 120 && debugger() && !debugger()->stopped(); ++i) {
        s->game->command(s->game->host, "play.step", R"({"frames":1})", &good);
        if (!good) break;
      }
    }
  }
  ok(s, ctx, debug_json(s));
  return 0;
}
#undef COMMAND

// ---- 실행기 (prism/game_abi.h)
int32_t run_start(void* user, const PrismGameHostV1* host) {
  auto* s = static_cast<Scripts*>(user);
  s->runner.reset();
  s->last_failures.clear();
  int nodes = 0;
  host->scripts(host->host, 0, [](void* n, uint64_t, const char*, const char*) { ++*static_cast<int*>(n); }, &nodes);
  if (nodes && s->blocked) {
    host->notify(host->host, PRISM_LOG_WARN, 0, "받은 파일의 스크립트는 켜기 전까지 돌지 않는다 (에디터의 스크립트 창에서 켠다)");
    return 1;
  }
  if (!nodes) return 1;
  // 돌 때의 글을 붙잡아 둔다: 게임 중에 고친 파일은 다음 시작부터
  auto files = std::make_shared<const Files>(Files{s->files});
  s->runner = std::make_unique<prism::script::Runner>(
      host, [files](const std::string& p) { return files->source(p); }, s->table().stringify(), &s->points, s->net());
  s->game = host;
  s->runner->start();
  return 0;
}
void run_fixed(void* user, double dt) { static_cast<Scripts*>(user)->runner->fixed_update(dt); }
void run_anim(void* user, const PrismGameAnimEvent* list, uint32_t n) { static_cast<Scripts*>(user)->runner->anim_events(list, n); }
void run_contacts(void* user, const PrismGameContact* list, uint32_t n) { static_cast<Scripts*>(user)->runner->contacts(list, n); }
void run_update(void* user, double dt) {
  auto* s = static_cast<Scripts*>(user);
  s->runner->update(dt);
  if (prism::script::Debugger* d = s->runner->debugger(); d && d->frame_end()) {
    int32_t good = 0;
    s->game->command(s->game->host, "play.pause", R"({"on":true})", &good);
  }
}
void run_stop(void* user) {
  auto* s = static_cast<Scripts*>(user);
  if (!s->runner) return;
  s->runner->stop();
  s->last_failures = s->runner->failures();
  s->runner.reset();
}

// ---- 등록
std::string obj(const char* title, const std::string& flags, const std::string& props, const std::string& tail) {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"script",)J" + flags + R"J("additionalProperties":false,"properties":{)J" + props +
         "}" + (tail.empty() ? "" : "," + tail) + "}";
}
std::string result(const std::string& props) { return R"J("x-result":{"type":"object","properties":{)J" + props + "}}"; }

int32_t reg(const PrismHostApiV1* host, void** out) {
  auto* s = new Scripts;
  s->host = host;
  const std::string undo = R"J("x-undo":{"read":"script.get","write":"script.put"},)J", read = R"J("x-readonly":true,)J";
  const std::string path = R"J("path":{"type":"string","minLength":1,"maxLength":200,"title":"파일","description":"스크립트 폴더 안 상대 경로 (예: player.ts)"})J";
  const std::string text = R"J(,"text":{"type":"string","maxLength":524288,"title":"글","x-multiline":true})J";
  const std::string written = result(R"J("path":{"type":"string","title":"파일"},"size":{"type":"integer","title":"크기(바이트)"},"changed":{"type":"boolean","title":"바뀜"})J");
  const std::string table = R"J("actions":{"type":"object","title":"동작 → 키 이름들"})J";
  const std::string table_result = result(table + R"J(,"changed":{"type":"object","title":"기본 표에서 바꾼 것"})J");
  const std::string raw = R"J("files":{"type":"object","additionalProperties":{"type":"string"},"title":"파일 (경로 → 글)"},"input":{"title":"입력 표"})J";
  const std::string blocked = R"J("blocked":{"type":"boolean","title":"막힘"})J";
  const std::string debug_result = result(
      R"J("breakpoints":{"type":"array","title":"중단점","items":{"type":"object","properties":{"path":{"type":"string","title":"파일"},"line":{"type":"integer","title":"줄"},"at":{"type":"integer","title":"실제로 걸리는 줄 (아직 모르면 0)"}}}},)J"
      R"J("running":{"type":"boolean","title":"도는 중"},"armed":{"type":"boolean","title":"중단점이 듣는 게임"},)J"
      R"J("stopped":{"type":["object","null"],"title":"멈춘 자리","properties":{"file":{"type":"string","title":"파일"},"line":{"type":"integer","title":"줄"},"hit":{"type":"boolean","title":"중단점"},"step":{"type":"integer","title":"몇 번째 줄"},"steps":{"type":"integer","title":"적어 둔 줄 수"},"cut":{"type":"boolean","title":"너무 많아 끝까지 적지 못함"},)J"
      R"J("stack":{"type":"array","title":"부른 차례","items":{"type":"object","properties":{"name":{"type":"string","title":"함수"},"file":{"type":"string","title":"파일"},"line":{"type":"integer","title":"줄"}}}},)J"
      R"J("vars":{"type":"array","title":"변수","items":{"type":"object","properties":{"name":{"type":"string","title":"이름"},"kind":{"type":"string","enum":["this","arg","local","outer"],"title":"종류"},"value":{"type":"string","title":"값"}}}}}})J");
  std::string templates;
  for (const auto& t : prism::script::kTemplates) templates += (templates.empty() ? "\"" : ",\"") + std::string(t.name) + "\"";

  struct Def {
    const char *name, *description;
    std::string schema;
    PrismCommandFn fn;
  };
  const Def defs[] = {
      {"script.list", "게임 스크립트 파일 목록. values는 파일의 공개 값(export const values), blocked면 사람이 켜기 전에는 돌지 않는다",
       obj("스크립트 목록", read, "",
           result(R"J("files":{"type":"array","title":"파일","items":{"type":"object","properties":{"path":{"type":"string","title":"파일"},"size":{"type":"integer","title":"크기(바이트)"},"script":{"type":"boolean","title":"노드에 붙일 수 있음"},"compiled":{"type":"boolean","title":"JS 있음"},"values":{"type":"object","title":"공개 값"}}}},)J" + blocked)),
       list_cmd},
      {"script.add", "새 스크립트를 만든다. template: empty 빈 틀, third-person 3인칭 캐릭터, first-person 1인칭 캐릭터, collect 모으는 물건, platform 오가는 발판. 노드에는 scene.create나 component.add로 script 컴포넌트를 붙이고 file에 이름을 넣는다",
       obj("스크립트 만들기", undo + R"J("x-panel":"스크립트 만들기",)J",
           path + R"J(,"template":{"type":"string","enum":[)J" + templates + R"J(],"default":"empty","title":"틀"})J",
           R"J("required":["path"],)J" + result(R"J("path":{"type":"string","title":"파일"},"text":{"type":"string","title":"글"})J")),
       add_file},
      {"script.remove", "스크립트를 프로젝트에서 뺀다 (폴더에 이미 쓴 파일은 지우지 않는다)",
       obj("스크립트 빼기", undo + R"J("x-panel":"스크립트 빼기",)J", path, R"J("required":["path"],)J" + result(R"J("path":{"type":"string","title":"파일"})J")), remove_file},
      {"script.file.get", "스크립트 글을 읽는다", obj("스크립트 읽기", read, path, R"J("required":["path"],)J" + result(R"J("path":{"type":"string","title":"파일"},"text":{"type":"string","title":"글"})J")),
       get_file},
      {"script.file.set", "스크립트를 쓴다 (없으면 만든다). TS나 JS, 512KB까지. export default class extends Script 하나에 start·update(dt)·fixedUpdate(dt)·onContact(other, contact)·onContactEnd·stop을 두고, export const values로 인스펙터에서 바꿀 값을 낸다. 쓸 수 있는 것은 docs/guide/game.md와 engine/bindings/ts/prism-game.d.ts. 도는 게임에는 다시 시작할 때 들어간다",
       obj("스크립트 쓰기", undo + R"J("x-panel":"스크립트 쓰기",)J", path + text, R"J("required":["path","text"],)J" + written), set_file},
      {"script.file.compiled", "TS를 바꾼 JS를 넣는다 (짝 .ts가 있는 .js만, 기록 안 함)",
       obj("스크립트의 JS 넣기", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"에디터가 .ts를 고칠 때 저절로 바꿔 넣는다",)J", path + text,
           R"J("required":["path","text"],)J" + written),
       compiled_file},
      {"script.get", "스크립트와 입력 표 전체 (되돌리기용 날것)", obj("스크립트 모두 읽기", read, "", result(raw)), get_all},
      {"script.put", "스크립트와 입력 표를 통째로 쓴다 (되돌리기용 날것, 기록 안 함)",
       obj("스크립트 모두 쓰기", R"J("x-history":false,"x-ui":"none","x-ui-why":"되돌리기 기록이 부르는 날것 쓰기",)J", raw,
           R"J("required":["files"],)J" + result(R"J("files":{"type":"integer","title":"파일 수"})J")),
       put_all},
      {"script.root.set", "스크립트 폴더를 정한다. load(기본)면 폴더에서 읽고(읽은 스크립트는 사람이 켤 때까지 막힌다), 아니면 지금 것을 폴더에 쓴다. 빈 글이면 메모리에만 둔다",
       obj("스크립트 폴더", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"에디터와 .prism 열기·저장이 정한다",)J",
           R"J("path":{"type":"string","maxLength":1000,"title":"폴더"},"load":{"type":"boolean","default":true,"title":"폴더에서 읽기"})J",
           R"J("required":["path"],)J" + result(R"J("path":{"type":"string","title":"폴더"},"files":{"type":"integer","title":"파일 수"},)J" + blocked)),
       root_set},
      {"script.root.get", "스크립트 폴더", obj("스크립트 폴더 읽기", read, "", result(R"J("path":{"type":"string","title":"폴더"})J")), root_get},
      {"script.allow", "받은 파일의 스크립트를 켜거나 막는다. 사람만 할 수 있다",
       obj("받은 스크립트 켜기", R"J("x-history":false,"x-human-only":true,"x-panel":"받은 스크립트 켜기",)J", R"J("on":{"type":"boolean","default":true,"title":"켜기"})J", result(blocked)), allow},
      {"script.status", "게임 스크립트가 도는 모습: 스크립트 수, 지난 프레임에 쓴 시간, 오류 (끝난 뒤에는 마지막 게임의 오류)",
       obj("스크립트 상태", read, "",
           result(R"J("running":{"type":"boolean","title":"도는 중"},)J" + blocked +
                  R"J(,"scripts":{"type":"integer","title":"스크립트 수"},"frame_ms":{"type":"number","title":"프레임 시간 (ms)"},"memory":{"type":"integer","title":"JS 메모리 (바이트)"},"errors":{"type":"array","title":"오류","items":{"type":"object","properties":{"node":{"type":"integer","title":"노드"},"message":{"type":"string","title":"내용"}}}})J")),
       status},
      {"script.event", "도는 게임의 스크립트에 일을 알린다. 스크립트는 ui.on(name, fn)으로 받는다. 2D 화면의 단추가 prism.call('script.event', {name, data})로 부른다",
       obj("스크립트에 알리기", R"J("x-history":false,"x-ui":"none","x-ui-why":"2D 화면(HTML)이 부른다",)J",
           R"J("name":{"type":"string","minLength":1,"maxLength":64,"title":"이름"},"data":{"title":"값"})J", R"J("required":["name"])J"),
       event},
      {"script.debug.break", "중단점을 건다(on이 false면 뺀다). 게임이 그 줄에 오면 그 프레임이 끝날 때 멈추고, 그 줄부터 지나간 줄과 변수를 script.debug.state로 본다. 문장이 없는 줄이면 그 아래 첫 문장에 걸린다. 중단점 없이 시작한 게임에는 다시 시작해야 걸린다(armed가 false). 프로젝트에는 저장하지 않는다",
       obj("중단점", R"J("x-history":false,"x-panel":"스크립트 디버거",)J", path + R"J(,"line":{"type":"integer","minimum":1,"maximum":1000000,"title":"줄"},"on":{"type":"boolean","default":true,"title":"걸기"})J",
           R"J("required":["path","line"],)J" + debug_result), debug_break},
      {"script.debug.clear", "중단점을 모두 뺀다", obj("중단점 모두 빼기", R"J("x-history":false,"x-panel":"스크립트 디버거",)J", "", debug_result), debug_clear},
      {"script.debug.state", "디버거의 모습: 중단점과 멈춘 자리(파일, 줄, 부른 차례, 변수). step/steps는 적어 둔 줄 가운데 몇 번째인지. 값은 그 줄을 돌리기 바로 전의 것이다",
       obj("디버거 상태", read, "", debug_result), debug_state},
      {"script.debug.step", "멈춘 자리에서 옮긴다. over 다음 줄, into 부르는 함수 안으로, out 함수 밖으로, back 앞 줄로, continue 다음 중단점까지. 적어 둔 프레임이 끝나면 게임을 다음 문장이 나올 때까지(2초까지) 넘기고, continue는 게임을 다시 돌린다. 이미 지나간 프레임을 되짚는 것이라 변수는 바꿀 수 없다",
       obj("한 줄씩", R"J("x-history":false,"x-panel":"스크립트 디버거",)J", R"J("kind":{"type":"string","enum":["over","into","out","back","continue"],"default":"over","title":"옮기기"})J", debug_result), debug_step},
      {"input.get", "입력 표: 동작 이름마다 키 이름들. changed는 기본 표에서 바꾼 것만",
       obj("입력 표 보기", read, "", table_result), input_get},
      {"input.set", "입력 표를 바꾼다. 넣은 동작만 바뀌고, null이면 기본값으로 돌아가고(새 동작이면 없어지고), reset이면 먼저 모두 기본값으로 돌린다. 키 이름은 KeyW·Space·ShiftLeft(KeyboardEvent.code), Mouse0~2, Pad0~16, PadAxis0-·PadAxis0+",
       obj("입력 표", undo + R"J("x-panel":"입력 표",)J", table + R"J(,"reset":{"type":"boolean","default":false,"title":"기본값으로"})J", R"J("required":["actions"],)J" + table_result), input_set},
  };
  for (const Def& d : defs) {
    const PrismCommandDesc c{d.name, d.description, d.schema.c_str(), d.fn, s};
    if (host->register_command(host->host, &c) != 0) {
      delete s;
      return 1;
    }
  }
  if (const char* v = host->state_get(host->host, "scripts"); v && Json::valid(v)) {
    const Json j = Json::parse(v);
    if (j["files"].is_obj())
      for (const auto& [p, t] : j["files"].obj()) s->files[p] = t.as_str();
    if (j["input"].is_obj()) s->input = j["input"];
    s->root = j.str("root");
    s->blocked = j.flag("blocked", false);
  }
  host->subscribe(host->host, host->topic_id(host->host, "net.server"), [](void* user, const void*, uint32_t) {
    const auto* self = static_cast<Scripts*>(user);
    std::string why;
    if (!self->save_index(&why)) self->warn(why);
  }, s);
  s->service = {sizeof(PrismGameRunnerV1), s, run_start, run_fixed, run_contacts, run_update, run_stop, run_anim};
  host->service_put(host->host, PRISM_GAME_RUNNER_SERVICE, &s->service);
  *out = s;
  return 0;
}

void shutdown(void* state) {
  auto* s = static_cast<Scripts*>(state);
  s->host->service_put(s->host->host, PRISM_GAME_RUNNER_SERVICE, nullptr);
  Json j = s->full();
  j.set("root", s->root);
  j.set("blocked", s->blocked);
  s->host->state_put(s->host->host, "scripts", j.stringify().c_str());
  delete s;
}

const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.script", "0.1.0", 3, nullptr, 0, reg, shutdown};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_plugin_script) { return &kDesc; }

#include "runner.hpp"
#include "prism_quickjs_debug.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <unordered_set>

#include "quickjs.h"

namespace prism::script {
namespace {

using city::Json;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kPrelude[] = {
#include "prelude.inc"
};

#if defined(__EMSCRIPTEN__)
constexpr size_t kMemory = 64u << 20, kStack = 160u << 10;
#else
constexpr size_t kMemory = 128u << 20, kStack = 256u << 10;
#endif
constexpr double kStartLimit = 5.0, kStepLimit = 0.25;  // 한 번 부를 때 쓸 수 있는 시간 (초)
constexpr uint32_t kContacts = 64, kContactSize = 11;
constexpr int kLogsPerFrame = 20;

double seconds(Clock::duration d) { return std::chrono::duration<double>(d).count(); }

}  // namespace

bool command_allowed(const std::string& name, const std::string& args, std::string* why) {
  static const std::unordered_set<std::string> kAllowed = {
      "scene.set",      "scene.create",       "scene.node",       "scene.tree",  "scene.find",   "component.add", "component.remove",
      "audio.play",     "audio.stop",         "audio.info",       "ui.state.get", "ui.state.set", "ui.screen.show", "ui.screen.list",
      "particles.burst", "particles.restart", "fx.explode",       "fx.decal",    "fire.ignite",  "fire.extinguish", "water.splash",
      "water.height",   "physics.info",       "physics.raycast",  "physics.query", "play.state",
  };
  if (!kAllowed.count(name)) {
    *why = "스크립트에서 부를 수 없는 명령: " + name;
    return false;
  }
  if (name != "scene.set" && name != "scene.create" && name != "component.add") return true;
  // 파일을 가리키는 값은 못 넣는다: 엔진이 그 파일을 열게 할 수 있다
  const Json j = Json::valid(args) ? Json::parse(args) : Json();
  const std::string comp = j.str("component");
  if (comp == "script") {
    *why = "스크립트가 스크립트를 붙일 수는 없다 (스크립트가 붙은 노드를 clone 한다)";
    return false;
  }
  if (j["components"].is_obj() && j["components"].has("script")) {
    *why = "스크립트가 스크립트를 붙일 수는 없다 (스크립트가 붙은 노드를 clone 한다)";
    return false;
  }
  std::function<bool(const Json&)> path = [&](const Json& v) {
    if (v.is_str()) return v.as_str().find('/') != std::string::npos || v.as_str().find('\\') != std::string::npos;
    if (v.is_arr()) return std::any_of(v.arr().begin(), v.arr().end(), path);
    if (v.is_obj()) return std::any_of(v.obj().begin(), v.obj().end(), [&](const auto& kv) { return path(kv.second); });
    return false;
  };
  if (path(j)) {
    *why = "스크립트는 파일 경로가 든 값을 넣을 수 없다: " + name;
    return false;
  }
  return true;
}

struct Runner::Impl {
  const PrismGameHostV1* host = nullptr;
  const PrismNetV1* net = nullptr;  // 연결 플러그인이 없으면 nullptr
  Source source;
  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  std::unique_ptr<Debugger> debug;
  JSValue api = JS_UNDEFINED;  // prelude가 돌려준 함수들
  JSValue taken = JS_UNDEFINED;
  double b[16] = {};
  double contact[kContacts * kContactSize] = {};
  Clock::time_point deadline;
  bool dead = false;  // 메모리가 바닥나 더 돌 수 없음
  int depth = 0, logs = 0, count = 0;
  double spent = 0, last_ms = 0;
  std::vector<Failure> failures;
  std::vector<std::pair<std::string, std::string>> events;

  static Impl* of(JSContext* c) { return static_cast<Impl*>(JS_GetContextOpaque(c)); }
  static uint64_t id(JSContext* c, JSValueConst v) {
    double x = 0;
    if (JS_ToFloat64(c, &x, v) < 0) JS_FreeValue(c, JS_GetException(c));
    return x > 0 && x < 9007199254740992.0 ? uint64_t(x) : 0;
  }
  static double number(JSContext* c, JSValueConst v) {
    double x = 0;
    if (JS_ToFloat64(c, &x, v) < 0) JS_FreeValue(c, JS_GetException(c));
    return x;
  }
  static std::string text(JSContext* c, JSValueConst v) {
    size_t n = 0;
    const char* s = JS_ToCStringLen(c, &n, v);
    if (!s) {
      JS_FreeValue(c, JS_GetException(c));
      return {};
    }
    std::string r(s, n);
    JS_FreeCString(c, s);
    return r;
  }

  void fail(uint64_t node, std::string message) {
    if (message.size() > 1000) message.resize(1000);
    if (failures.size() < 100) failures.push_back({node, message});
    host->notify(host->host, 3, node, message.c_str());
  }

  // ---- 엔진 함수
#define FN(name) static JSValue name(JSContext* c, JSValueConst, [[maybe_unused]] int argc, [[maybe_unused]] JSValueConst* v)
#define HOST            \
  Impl* d = of(c);      \
  const PrismGameHostV1* h = d->host
  FN(f_node) {
    HOST;
    PrismGameNode n;
    return h->node(h->host, id(c, v[0]), &n) ? JS_NewString(c, n.name) : JS_NULL;
  }
  FN(f_parent) {
    HOST;
    PrismGameNode n;
    return JS_NewFloat64(c, h->node(h->host, id(c, v[0]), &n) ? double(n.parent) : 0.0);
  }
  static JSValue ids(JSContext* c, const std::vector<uint64_t>& list) {
    JSValue a = JS_NewArray(c);
    for (uint32_t i = 0; i < list.size(); ++i) JS_SetPropertyUint32(c, a, i, JS_NewFloat64(c, double(list[i])));
    return a;
  }
  FN(f_children) {
    HOST;
    std::vector<uint64_t> list(32);
    const uint64_t i = id(c, v[0]);
    uint32_t n = h->children(h->host, i, list.data(), uint32_t(list.size()));
    if (n > list.size()) {
      list.resize(n);
      n = h->children(h->host, i, list.data(), n);
    }
    list.resize(std::min<size_t>(n, list.size()));
    return ids(c, list);
  }
  FN(f_find) {
    HOST;
    const std::string name = text(c, v[0]);
    std::vector<uint64_t> list(32);
    uint32_t n = h->find(h->host, name.c_str(), list.data(), uint32_t(list.size()));
    if (n > list.size()) {
      list.resize(n);
      n = h->find(h->host, name.c_str(), list.data(), n);
    }
    list.resize(std::min<size_t>(n, list.size()));
    return ids(c, list);
  }
  FN(f_scripts) {
    HOST;
    struct Rows {
      JSContext* c;
      JSValue a;
      uint32_t n;
    } rows{c, JS_NewArray(c), 0};
    h->scripts(h->host, id(c, v[0]), [](void* u, uint64_t node, const char* file, const char* values) {
      Rows& r = *static_cast<Rows*>(u);
      JSValue row = JS_NewArray(r.c);
      JS_SetPropertyUint32(r.c, row, 0, JS_NewFloat64(r.c, double(node)));
      JS_SetPropertyUint32(r.c, row, 1, JS_NewString(r.c, file));
      JS_SetPropertyUint32(r.c, row, 2, JS_NewString(r.c, values));
      JS_SetPropertyUint32(r.c, r.a, r.n++, row);
    }, &rows);
    return rows.a;
  }
  FN(f_get) {
    HOST;
    const uint64_t i = id(c, v[0]);
    if (h->get(h->host, i, PrismGameVec(int(number(c, v[1]))), d->b)) return JS_UNDEFINED;
    PrismGameNode n;
    if (!h->node(h->host, i, &n)) return JS_ThrowReferenceError(c, "없어진 노드 (id %llu)", static_cast<unsigned long long>(i));
    d->b[0] = d->b[1] = d->b[2] = 0;  // 움직이는 몸체가 아니면 빠르기 0
    return JS_UNDEFINED;
  }
  FN(f_set) {
    HOST;
    const uint64_t i = id(c, v[0]);
    if (h->set(h->host, i, PrismGameVec(int(number(c, v[1]))), d->b)) return JS_UNDEFINED;
    PrismGameNode n;
    if (!h->node(h->host, i, &n)) return JS_ThrowReferenceError(c, "없어진 노드 (id %llu)", static_cast<unsigned long long>(i));
    for (int k = 0; k < 3; ++k)
      if (!(d->b[k] - d->b[k] == 0)) return JS_ThrowRangeError(c, "숫자가 아닌 값 (NaN이나 무한)");
    return JS_ThrowTypeError(c, "빠르기를 줄 수 없는 노드: %s (움직이는 몸체가 아님)", n.name);
  }
  FN(f_visible) {
    HOST;
    return JS_NewInt32(c, h->visible(h->host, id(c, v[0]), int(number(c, v[1]))));
  }
  FN(f_impulse) {
    HOST;
    return JS_NewInt32(c, h->impulse(h->host, id(c, v[0]), d->b));
  }
  FN(f_spawn) {
    HOST;
    return JS_NewFloat64(c, double(h->spawn(h->host, id(c, v[0]), number(c, v[1]) != 0 ? d->b : nullptr)));
  }
  FN(f_destroy) {
    HOST;
    return JS_NewInt32(c, h->destroy(h->host, id(c, v[0])));
  }
  FN(f_character) {
    HOST;
    const PrismGameCharacter k{number(c, v[1]), number(c, v[2]), number(c, v[3]), number(c, v[4])};
    return JS_NewInt32(c, h->character(h->host, id(c, v[0]), &k));
  }
  FN(f_character_state) {
    HOST;
    PrismGameCharacterState s{};
    if (!h->character_state(h->host, id(c, v[0]), &s)) s = {};
    std::memcpy(d->b, s.feet, sizeof s.feet);
    std::memcpy(d->b + 3, s.velocity, sizeof s.velocity);
    return JS_NewInt32(c, s.on_ground);
  }
  FN(f_character_move) {
    HOST;
    h->character_move(h->host, id(c, v[0]), number(c, v[1]), number(c, v[2]));
    return JS_UNDEFINED;
  }
  FN(f_character_jump) {
    HOST;
    h->character_jump(h->host, id(c, v[0]), number(c, v[1]));
    return JS_UNDEFINED;
  }
  FN(f_character_teleport) {
    HOST;
    h->character_teleport(h->host, id(c, v[0]), d->b);
    return JS_UNDEFINED;
  }
  FN(f_raycast) {
    HOST;
    PrismGameHit hit{};
    if (!h->raycast(h->host, d->b, d->b + 3, number(c, v[0]), id(c, v[1]), &hit)) return JS_FALSE;
    std::memcpy(d->b, hit.point, sizeof hit.point);
    std::memcpy(d->b + 3, hit.normal, sizeof hit.normal);
    d->b[6] = hit.distance;
    d->b[7] = double(hit.node);
    return JS_TRUE;
  }
  FN(f_camera_set) {
    HOST;
    PrismGameCamera k;
    std::memcpy(k.position, d->b, sizeof k.position);
    k.yaw = d->b[3];
    k.pitch = d->b[4];
    k.fov = d->b[5];
    h->camera_set(h->host, &k);
    return JS_UNDEFINED;
  }
  FN(f_camera_get) {
    HOST;
    PrismGameCamera k;
    h->camera_get(h->host, &k);
    std::memcpy(d->b, k.position, sizeof k.position);
    d->b[3] = k.yaw;
    d->b[4] = k.pitch;
    d->b[5] = k.fov;
    return JS_UNDEFINED;
  }
  static bool has_views(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, camera_view) + sizeof(h->camera_view); }
  FN(f_camera_views) {
    HOST;
    return JS_NewInt32(c, has_views(h) ? h->camera_views(h->host, int32_t(number(c, v[0])), JS_ToBool(c, v[1])) : 1);
  }
  // (화면, 자리인가). b: 카메라 여섯 값, 자리면 x, y, 너비, 높이
  FN(f_camera_view) {
    HOST;
    if (!has_views(h)) return JS_FALSE;
    const int32_t view = int32_t(number(c, v[0]));
    if (JS_ToBool(c, v[1])) return JS_NewBool(c, h->camera_view(h->host, view, nullptr, d->b));
    PrismGameCamera k;
    std::memcpy(k.position, d->b, sizeof k.position);
    k.yaw = d->b[3];
    k.pitch = d->b[4];
    k.fov = d->b[5];
    return JS_NewBool(c, h->camera_view(h->host, view, &k, nullptr));
  }
  FN(f_action) {
    HOST;
    return JS_NewInt32(c, h->input_action(h->host, text(c, v[0]).c_str()));
  }
  FN(f_input) {
    HOST;
    int32_t p = 0, r = 0;
    h->input_get(h->host, int32_t(number(c, v[0])), &d->b[0], &p, &r);
    d->b[1] = p;
    d->b[2] = r;
    return JS_UNDEFINED;
  }
  // 3단계에 더한 것 (엔진이 앞 판이면 함수가 없다)
  static bool has_frame(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, save_slot) + sizeof(h->save_slot); }
  // 4단계에 더한 것
  static bool has_joint(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, ragdoll_state) + sizeof(h->ragdoll_state); }
  static bool has_nav(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, nav_point) + sizeof(h->nav_point); }
  // b: speed, accel, turn, reach, radius, height (NaN이면 컴포넌트의 값)
  FN(f_agent) {
    HOST;
    if (!has_nav(h)) return JS_FALSE;
    const PrismGameAgent a{d->b[0], d->b[1], d->b[2], d->b[3], d->b[4], d->b[5], int32_t(number(c, v[1]))};
    return JS_NewBool(c, h->agent(h->host, id(c, v[0]), &a));
  }
  // (id, 따라갈 노드 또는 0, reach, keep). 노드가 0이면 b의 점으로
  FN(f_agent_go) {
    HOST;
    if (!has_nav(h)) return JS_NewInt32(c, 0);
    const uint64_t target = id(c, v[1]);
    return JS_NewInt32(c, h->agent_go(h->host, id(c, v[0]), target ? nullptr : d->b, target, number(c, v[2]), int32_t(number(c, v[3]))));
  }
  FN(f_agent_stop) {
    HOST;
    return JS_NewBool(c, has_nav(h) && h->agent_stop(h->host, id(c, v[0])));
  }
  // 상태. b: 번호, 목표, 남은 길
  FN(f_agent_state) {
    HOST;
    PrismGameAgentState s{};
    if (!has_nav(h) || !h->agent_state(h->host, id(c, v[0]), &s)) return JS_NewInt32(c, -1);
    d->b[0] = s.ticket;
    std::copy_n(s.goal, 3, d->b + 1);
    d->b[4] = s.left;
    return JS_NewInt32(c, s.state);
  }
  static JSValue points(JSContext* c, const std::vector<double>& p, uint32_t count) {
    JSValue a = JS_NewArray(c);
    for (uint32_t i = 0; i < count * 3; ++i) JS_SetPropertyUint32(c, a, i, JS_NewFloat64(c, p[i]));
    return a;
  }
  FN(f_agent_path) {
    HOST;
    if (!has_nav(h)) return JS_NewArray(c);
    std::vector<double> p(64 * 3);
    uint32_t n = h->agent_path(h->host, id(c, v[0]), p.data(), 64);
    if (n > 64) {
      p.resize(size_t(n) * 3);
      n = h->agent_path(h->host, id(c, v[0]), p.data(), n);
    }
    return points(c, p, n);
  }
  // b: 출발 셋, 도착 셋
  FN(f_nav_ask) {
    HOST;
    return JS_NewInt32(c, has_nav(h) ? h->nav_ask(h->host, d->b, d->b + 3, int32_t(number(c, v[0])), int32_t(number(c, v[1]))) : 0);
  }
  // 아직이면 undefined, 없으면 null, 있으면 [x, y, z, x, …]
  FN(f_nav_answer) {
    HOST;
    if (!has_nav(h)) return JS_NULL;
    std::vector<double> p(64 * 3);
    uint32_t n = 0;
    int32_t s = h->nav_answer(h->host, int32_t(number(c, v[0])), p.data(), 64, &n);
    if (s > 0 && n > 64) {
      p.resize(size_t(n) * 3);
      s = h->nav_answer(h->host, int32_t(number(c, v[0])), p.data(), n, &n);
    }
    return s == 0 ? JS_UNDEFINED : s < 0 ? JS_NULL : points(c, p, n);
  }
  // (무엇, 반지름). b: 자리 셋, 도착 셋 → b에 답
  FN(f_nav_point) {
    HOST;
    const int32_t what = int32_t(number(c, v[0]));
    double out[3] = {};
    if (!has_nav(h) || what < 0 || what > 2 || !h->nav_point(h->host, PrismGameNavPoint(what), d->b, d->b + 3, number(c, v[1]), out)) return JS_FALSE;
    if (what != PRISM_GAME_NAV_CLEAR) std::copy_n(out, 3, d->b);
    return JS_TRUE;
  }
  FN(f_input_of) {
    HOST;
    int32_t p = 0, r = 0;
    d->b[0] = 0;
    if (has_frame(h)) h->input_player(h->host, int32_t(number(c, v[0])), int32_t(number(c, v[1])), &d->b[0], &p, &r);
    d->b[1] = p;
    d->b[2] = r;
    return JS_UNDEFINED;
  }
  FN(f_pads) {
    HOST;
    return JS_NewInt32(c, has_frame(h) ? int32_t(h->input_pads(h->host)) : 0);
  }
  FN(f_keyboard) {
    HOST;
    if (has_frame(h)) h->input_keyboard(h->host, int32_t(number(c, v[0])));
    return JS_UNDEFINED;
  }
  FN(f_bind) {
    HOST;
    return JS_NewBool(c, has_frame(h) && h->input_bind(h->host, int32_t(number(c, v[0])), text(c, v[1]).c_str()));
  }
  FN(f_keys) {
    HOST;
    const char* t = has_frame(h) ? h->input_keys(h->host, int32_t(number(c, v[0]))) : nullptr;
    return t ? JS_NewString(c, t) : JS_NULL;
  }
  FN(f_rumble) {
    HOST;
    if (h->struct_size >= offsetof(PrismGameHostV1, input_rumble) + sizeof(h->input_rumble)) h->input_rumble(h->host, int32_t(number(c, v[0])), number(c, v[1]), number(c, v[2]), number(c, v[3]));
    return JS_UNDEFINED;
  }
  FN(f_last_key) {
    HOST;
    return JS_NewString(c, has_frame(h) ? h->input_last(h->host) : "");
  }
  FN(f_tagged) {
    HOST;
    if (!has_frame(h)) return JS_NewArray(c);
    const std::string name = text(c, v[0]);
    std::vector<uint64_t> list(64);
    uint32_t n = h->tagged(h->host, name.c_str(), list.data(), uint32_t(list.size()));
    if (n > list.size()) {
      list.resize(n);
      n = h->tagged(h->host, name.c_str(), list.data(), n);
    }
    list.resize(std::min<size_t>(n, list.size()));
    return ids(c, list);
  }
  FN(f_tag) {
    HOST;
    return JS_NewBool(c, has_frame(h) && h->tag(h->host, id(c, v[0]), text(c, v[1]).c_str(), int32_t(number(c, v[2]))));
  }
  FN(f_enable) {
    HOST;
    return JS_NewBool(c, has_frame(h) && h->enable(h->host, id(c, v[0]), int32_t(number(c, v[1]))));
  }
  FN(f_save_read) {
    HOST;
    const char* t = has_frame(h) ? h->save_read(h->host, text(c, v[0]).c_str()) : nullptr;
    return t ? JS_NewString(c, t) : JS_NULL;
  }
  FN(f_save_write) {
    HOST;
    return JS_NewBool(c, has_frame(h) && h->save_write(h->host, text(c, v[0]).c_str(), text(c, v[1]).c_str()));
  }
  FN(f_save_slots) {
    HOST;
    JSValue a = JS_NewArray(c);
    const char* name = "";
    for (uint32_t i = 0; has_frame(h) && i < h->save_slot(h->host, i, &name); ++i) JS_SetPropertyUint32(c, a, i, JS_NewString(c, name));
    return a;
  }
  FN(f_mouse) {
    HOST;
    h->input_mouse(h->host, d->b);
    return JS_UNDEFINED;
  }
  FN(f_mouse_lock) {
    HOST;
    return JS_NewInt32(c, h->mouse_lock(h->host, int32_t(number(c, v[0]))));
  }
  // 애니메이션 (엔진이 앞 판이면 함수가 없다)
  static bool has_anim(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, anim_state) + sizeof(h->anim_state); }
  FN(f_anim_clip) {
    HOST;
    return JS_NewInt32(c, has_anim(h) ? h->anim_clip(h->host, id(c, v[0]), text(c, v[1]).c_str()) : -2);
  }
  FN(f_anim_clips) {
    HOST;
    JSValue a = JS_NewArray(c);
    const uint64_t i = id(c, v[0]);
    if (has_anim(h))
      for (int32_t k = 0;; ++k) {
        const char* name = h->anim_clip_name(h->host, i, k);
        if (!name) break;
        JS_SetPropertyUint32(c, a, uint32_t(k), JS_NewString(c, name));
      }
    return a;
  }
  FN(f_anim_joint) {
    HOST;
    return JS_NewInt32(c, has_anim(h) ? h->anim_joint(h->host, id(c, v[0]), text(c, v[1]).c_str()) : -1);
  }
  // b: speed, fade, start, 그다음 (클립, 자리)마다 둘. 인자: 노드, 개수, 층, loop, then, mask, restart
  FN(f_anim_play) {
    HOST;
    if (!has_anim(h)) return JS_NewInt32(c, 0);
    PrismGameAnimPlay p{};
    p.count = std::clamp(int32_t(number(c, v[1])), 1, 6);
    for (int32_t i = 0; i < p.count; ++i) {
      p.clips[i] = int32_t(d->b[3 + i * 2]);
      p.at[i] = d->b[4 + i * 2];
    }
    p.speed = d->b[0];
    p.fade = d->b[1];
    p.start = d->b[2];
    p.layer = int32_t(number(c, v[2]));
    p.loop = int32_t(number(c, v[3]));
    p.then = int32_t(number(c, v[4]));
    p.mask = int32_t(number(c, v[5]));
    p.restart = int32_t(number(c, v[6]));
    return JS_NewInt32(c, h->anim_play(h->host, id(c, v[0]), &p));
  }
  FN(f_anim_stop) {
    HOST;
    return JS_NewInt32(c, has_anim(h) ? h->anim_stop(h->host, id(c, v[0]), int32_t(number(c, v[1])), number(c, v[2])) : 0);
  }
  FN(f_anim_set) {
    HOST;
    return JS_NewInt32(c, has_anim(h) ? h->anim_set(h->host, id(c, v[0]), int32_t(number(c, v[1])), PrismGameAnimWhat(int(number(c, v[2]))), number(c, v[3])) : 0);
  }
  FN(f_anim_state) {
    HOST;
    PrismGameAnimState s{-1, 0, 0, 0, 0};
    if (has_anim(h)) h->anim_state(h->host, id(c, v[0]), int32_t(number(c, v[1])), &s);
    d->b[0] = s.time;
    d->b[1] = s.length;
    d->b[2] = s.weight;
    d->b[3] = s.playing;
    return JS_NewInt32(c, s.clip);
  }
  static bool has_graph(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, anim_ik) + sizeof(h->anim_ik); }
  FN(f_anim_param) {
    HOST;
    return JS_NewInt32(c, has_graph(h) ? h->anim_param(h->host, id(c, v[0]), text(c, v[1]).c_str()) : -2);
  }
  FN(f_anim_param_set) {
    HOST;
    return JS_NewInt32(c, has_graph(h) ? h->anim_param_set(h->host, id(c, v[0]), int32_t(number(c, v[1])), number(c, v[2])) : 0);
  }
  FN(f_anim_param_get) {
    HOST;
    double x = 0;
    if (has_graph(h)) h->anim_param_get(h->host, id(c, v[0]), int32_t(number(c, v[1])), &x);
    return JS_NewFloat64(c, x);
  }
  FN(f_anim_current) {
    HOST;
    const char* s = has_graph(h) ? h->anim_graph_state(h->host, id(c, v[0]), int32_t(number(c, v[1]))) : nullptr;
    return s ? JS_NewString(c, s) : JS_NULL;
  }
  FN(f_anim_go) {
    HOST;
    return JS_NewInt32(c, has_graph(h) ? h->anim_graph_go(h->host, id(c, v[0]), int32_t(number(c, v[1])), text(c, v[2]).c_str(), number(c, v[3])) : 0);
  }
  FN(f_anim_part) {
    HOST;
    return JS_NewFloat64(c, has_graph(h) ? double(h->anim_part(h->host, id(c, v[0]), text(c, v[1]).c_str())) : 0.0);
  }
  // b: 자리 셋, 앞 셋, 세기, 스며드는 시간, 각, 높이. 인자: 노드, 종류, 켜기, 끝, 목표 노드, 발바닥 맞추기
  FN(f_anim_ik) {
    HOST;
    if (!has_graph(h)) return JS_NewInt32(c, 0);
    PrismGameIk k{};
    k.kind = int32_t(number(c, v[1]));
    k.on = int32_t(number(c, v[2]));
    k.end = id(c, v[3]);
    k.node = id(c, v[4]);
    k.align = int32_t(number(c, v[5]));
    for (size_t i = 0; i < 3; ++i) {
      k.at[i] = d->b[i];
      k.forward[i] = d->b[3 + i];
    }
    k.weight = d->b[6];
    k.fade = d->b[7];
    k.limit = d->b[8];
    k.lift = d->b[9];
    return JS_NewInt32(c, h->anim_ik(h->host, id(c, v[0]), &k));
  }
  static bool has_morph(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, morph) + sizeof(h->morph); }
  // 표정이 있는 노드와 표정 이름들: [노드, 이름, 이름, …]. 없으면 null
  FN(f_morphs) {
    HOST;
    const uint64_t node = has_morph(h) ? h->morph_node(h->host, id(c, v[0])) : 0;
    if (!node) return JS_NULL;
    JSValue a = JS_NewArray(c);
    JS_SetPropertyUint32(c, a, 0, JS_NewFloat64(c, double(node)));
    for (int32_t i = 0;; ++i) {
      const char* name = h->morph_name(h->host, node, i);
      if (!name) break;
      JS_SetPropertyUint32(c, a, uint32_t(i + 1), JS_NewString(c, name));
    }
    return a;
  }
  // 인자: 노드, 번호, 값, 쓰기
  FN(f_morph) {
    HOST;
    double x = number(c, v[2]);
    if (!has_morph(h) || !h->morph(h->host, id(c, v[0]), int32_t(number(c, v[1])), &x, int32_t(number(c, v[3])))) return JS_NewFloat64(c, 0);
    return JS_NewFloat64(c, x);
  }
  static bool has_query(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, query) + sizeof(h->query); }
  // b: 힘 셋, 점 셋. 인자: 노드, 종류, 점이 있는가
  // 붙였으면 true, 아니면 까닭
  FN(f_joint) {
    HOST;
    if (!has_joint(h)) return JS_FALSE;
    const char* why = "";
    if (JS_IsNull(v[1])) return JS_NewBool(c, h->joint_make(h->host, id(c, v[0]), nullptr, &why));
    if (h->joint_make(h->host, id(c, v[0]), text(c, v[1]).c_str(), &why)) return JS_TRUE;
    return JS_NewString(c, why);
  }
  FN(f_joint_set) {
    HOST;
    return JS_NewBool(c, has_joint(h) && h->joint_set(h->host, id(c, v[0]), PrismGameJointWhat(int(number(c, v[1]))), number(c, v[2]), number(c, v[3])));
  }
  // b: 값, 빠르기, 힘. 없으면 -1, 이어져 있으면 0, 끊어졌으면 1
  FN(f_joint_state) {
    HOST;
    PrismGameJointState s{};
    if (!has_joint(h) || !h->joint_state(h->host, id(c, v[0]), &s)) return JS_NewInt32(c, -1);
    d->b[0] = s.value, d->b[1] = s.speed, d->b[2] = s.force;
    return JS_NewInt32(c, s.broken != 0);
  }
  // b: throttle, steer, brake, handbrake
  FN(f_vehicle_drive) {
    HOST;
    const PrismGameDrive in{d->b[0], d->b[1], d->b[2], d->b[3]};
    return JS_NewInt32(c, has_joint(h) ? h->vehicle_drive(h->host, id(c, v[0]), &in) : -1);
  }
  // 바퀴 수 (아니면 -1). b[0]은 빠르기. 둘째 인자를 주면 그 바퀴: b[1]부터 노드, 밟은 노드, 닿음, 힘, 미끄러짐, 도는 빠르기
  FN(f_vehicle_state) {
    HOST;
    PrismGameWheel w[32];
    double speed = 0;
    const int32_t n = has_joint(h) ? h->vehicle_state(h->host, id(c, v[0]), &speed, w, 32) : -1;
    d->b[0] = speed;
    const int k = int(number(c, v[1]));
    if (k >= 0 && k < std::min(n, 32)) {
      const double row[] = {double(w[k].node), double(w[k].ground), double(w[k].on_ground), w[k].load, w[k].slip, w[k].rate};
      std::copy(std::begin(row), std::end(row), d->b + 1);
    }
    return JS_NewInt32(c, std::min(n, 32));
  }
  static bool has_soft(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, soft_push) + sizeof(h->soft_push); }
  // 점 수, b[0] 한 줄의 점 수
  FN(f_soft) {
    HOST;
    int32_t row = 0;
    const int32_t n = has_soft(h) ? h->soft_info(h->host, id(c, v[0]), &row) : 0;
    d->b[0] = row;
    return JS_NewInt32(c, n);
  }
  FN(f_soft_point) {
    HOST;
    return JS_NewBool(c, has_soft(h) && h->soft_point(h->host, id(c, v[0]), int32_t(number(c, v[1])), d->b));
  }
  // (노드, 점, 맬 노드, b에 자리가 있나)
  FN(f_soft_pin) {
    HOST;
    return JS_NewBool(c, has_soft(h) && h->soft_pin(h->host, id(c, v[0]), int32_t(number(c, v[1])), id(c, v[2]), JS_ToBool(c, v[3]) ? d->b : nullptr));
  }
  FN(f_soft_free) {
    HOST;
    return JS_NewBool(c, has_soft(h) && h->soft_free(h->host, id(c, v[0]), int32_t(number(c, v[1]))));
  }
  FN(f_soft_push) {
    HOST;
    return JS_NewBool(c, has_soft(h) && h->soft_push(h->host, id(c, v[0]), d->b));
  }
  static bool has_puppet(const PrismGameHostV1* h) { return h->struct_size >= offsetof(PrismGameHostV1, character_restore) + sizeof(h->character_restore); }
  FN(f_puppet) {
    HOST;
    return JS_NewBool(c, has_puppet(h) && h->puppet(h->host, id(c, v[0]), JS_ToBool(c, v[1])));
  }
  FN(f_character_step) {
    HOST;
    return JS_NewBool(c, has_puppet(h) && h->character_step(h->host, id(c, v[0]), number(c, v[1]), JS_ToBool(c, v[2])));
  }
  // b: 발, 빠르기
  FN(f_character_restore) {
    HOST;
    PrismGameCharacterState s{};
    std::memcpy(s.feet, d->b, sizeof s.feet);
    std::memcpy(s.velocity, d->b + 3, sizeof s.velocity);
    s.on_ground = JS_ToBool(c, v[1]);
    return JS_NewBool(c, has_puppet(h) && h->character_restore(h->host, id(c, v[0]), &s));
  }
  // ---- 연결 (prism/net_abi.h). 못 하면 까닭, 되면 null
  FN(f_net_open) {
    const PrismNetV1* net = of(c)->net;
    const bool join = JS_IsString(v[0]);
    const char* why = net ? net->open(net->user, join ? text(c, v[0]).c_str() : nullptr, int32_t(number(c, v[1]))) : "이 엔진에는 연결(net) 플러그인이 없음";
    return why ? JS_NewString(c, why) : JS_NULL;
  }
  FN(f_net_close) {
    if (const PrismNetV1* net = of(c)->net) net->close(net->user);
    return JS_UNDEFINED;
  }
  FN(f_net_send) {
    size_t n = 0;
    const PrismNetV1* net = of(c)->net;
    const char* s = JS_ToCStringLen(c, &n, v[1]);
    if (s && net) net->send(net->user, int32_t(number(c, v[0])), s, uint32_t(n));
    if (s) JS_FreeCString(c, s);
    return JS_UNDEFINED;
  }
  // [사건, 누구, 글] 또는 null
  FN(f_net_receive) {
    const PrismNetV1* net = of(c)->net;
    PrismNetMessage m{};
    if (net) net->receive(net->user, number(c, v[0]), &m);
    if (m.event == PRISM_NET_NONE) return JS_NULL;
    JSValue a = JS_NewArray(c);
    JS_SetPropertyUint32(c, a, 0, JS_NewInt32(c, m.event));
    JS_SetPropertyUint32(c, a, 1, JS_NewInt32(c, m.from));
    JS_SetPropertyUint32(c, a, 2, JS_NewStringLen(c, m.text, m.size));
    return a;
  }
  // 시작: 뼈 수나 까닭
  FN(f_ragdoll) {
    HOST;
    const char* why = "이 엔진에는 래그돌이 없음";
    const int32_t n = has_joint(h) ? h->ragdoll_start(h->host, id(c, v[0]), &why) : -1;
    return n < 0 ? JS_NewString(c, why) : JS_NewInt32(c, n);
  }
  FN(f_ragdoll_stop) {
    HOST;
    return JS_NewBool(c, has_joint(h) && h->ragdoll_stop(h->host, id(c, v[0]), number(c, v[1])));
  }
  // b: 가운데, 속도, 멈춤. 쓰러져 있지 않으면 null, 둘째 인자가 참이면 뼈 노드의 번호들, 아니면 뼈 수
  FN(f_ragdoll_state) {
    HOST;
    PrismGameRagdollState s{};
    uint64_t nodes[256];
    const int32_t n = has_joint(h) ? h->ragdoll_state(h->host, id(c, v[0]), &s, nodes, 256) : -1;
    if (n < 0) return JS_NULL;
    std::copy(s.position, s.position + 3, d->b);
    std::copy(s.velocity, s.velocity + 3, d->b + 3);
    d->b[6] = s.sleeping;
    if (!JS_ToBool(c, v[1])) return JS_NewInt32(c, n);
    JSValue out = JS_NewArray(c);
    for (int32_t i = 0; i < std::min(n, 256); ++i) JS_SetPropertyUint32(c, out, uint32_t(i), JS_NewInt64(c, int64_t(nodes[i])));
    return out;
  }
  FN(f_push) {
    HOST;
    return JS_NewInt32(c, has_query(h) ? h->push(h->host, id(c, v[0]), PrismGamePush(int(number(c, v[1]))), d->b, number(c, v[2]) != 0 ? d->b + 3 : nullptr) : 0);
  }
  FN(f_layer) {
    HOST;
    return JS_NewInt32(c, has_query(h) ? h->layer(h->host, text(c, v[0]).c_str()) : -1);
  }
  // b: at, size, rotation, motion, radius. 인자: 모양, 층 비트, 트리거, 모두, 무시할 노드. 결과는 contact 배열에 여덟 칸씩
  FN(f_query) {
    HOST;
    if (!has_query(h)) return JS_NewInt32(c, 0);
    PrismGameQuery q{};
    q.shape = int32_t(number(c, v[0]));
    q.layers = uint32_t(int64_t(number(c, v[1])));
    q.triggers = int32_t(number(c, v[2]));
    q.all = int32_t(number(c, v[3]));
    q.ignore = id(c, v[4]);
    std::memcpy(q.at, d->b, sizeof q.at);
    std::memcpy(q.size, d->b + 3, sizeof q.size);
    std::memcpy(q.rotation, d->b + 6, sizeof q.rotation);
    std::memcpy(q.motion, d->b + 9, sizeof q.motion);
    q.radius = d->b[12];
    PrismGameHit hits[64];
    static_assert(64 * 8 <= kContacts * kContactSize);
    const uint32_t n = h->query(h->host, &q, hits, 64);
    for (uint32_t i = 0; i < n; ++i) {
      const PrismGameHit& k = hits[i];
      const double row[8] = {double(k.node), k.point[0], k.point[1], k.point[2], k.normal[0], k.normal[1], k.normal[2], k.distance};
      std::memcpy(d->contact + i * 8, row, sizeof row);
    }
    return JS_NewInt32(c, int32_t(n));
  }
  FN(f_command) {
    HOST;
    const std::string name = text(c, v[0]), args = text(c, v[1]);
    std::string why;
    if (!command_allowed(name, args, &why)) return JS_ThrowTypeError(c, "%s", why.c_str());
    int32_t good = 0;
    const char* r = h->command(h->host, name.c_str(), args.c_str(), &good);
    return good ? JS_NewString(c, r) : JS_ThrowTypeError(c, "%s: %s", name.c_str(), r);
  }
  FN(f_restart) {
    HOST;
    h->restart(h->host, text(c, v[0]).c_str());
    return JS_UNDEFINED;
  }
  FN(f_log) {
    HOST;
    if (++d->logs > kLogsPerFrame) return JS_UNDEFINED;
    std::string t = d->logs == kLogsPerFrame ? "(이 프레임의 로그가 너무 많아 나머지는 버림)" : text(c, v[2]);
    if (t.size() > 2000) t.resize(2000);
    h->notify(h->host, int32_t(number(c, v[0])), id(c, v[1]), t.c_str());
    return JS_UNDEFINED;
  }
  FN(f_error) {
    of(c)->fail(id(c, v[0]), text(c, v[1]));
    return JS_UNDEFINED;
  }
  FN(f_jobs) {
    Impl* d = of(c);
    return d->jobs() ? JS_UNDEFINED : JS_EXCEPTION;
  }
  // 모듈은 모두 로더로 읽는다: 노드에 붙은 파일을 다른 스크립트가 import 해도 하나다
  FN(f_load) {
    Impl* d = of(c);
    const std::string file = text(c, v[0]);
    const std::string code = "import * as m from " + Json(file).stringify() + ";\n__take(m);\n";
    JSValue p = JS_Eval(c, code.c_str(), code.size(), "prism:load", JS_EVAL_TYPE_MODULE);
    if (JS_IsException(p)) return p;
    if (!d->jobs()) {
      JS_FreeValue(c, p);
      return JS_EXCEPTION;
    }
    const JSPromiseStateEnum st = JS_PromiseState(c, p);
    if (st == JS_PROMISE_REJECTED) {
      JSValue why = JS_PromiseResult(c, p);
      JS_FreeValue(c, p);
      return JS_Throw(c, why);
    }
    JS_FreeValue(c, p);
    if (st == JS_PROMISE_PENDING) return JS_ThrowTypeError(c, "%s: 파일 맨 위에서는 await 할 수 없다", file.c_str());
    JSValue m = d->taken;
    d->taken = JS_UNDEFINED;
    return m;
  }
  FN(f_take) {
    Impl* d = of(c);
    JS_FreeValue(c, d->taken);
    d->taken = JS_DupValue(c, v[0]);
    return JS_UNDEFINED;
  }
#undef FN
#undef HOST

  // ---- 모듈: './util' → 있는 파일 이름
  static char* normalize(JSContext* c, const char* base, const char* name, void* opaque) {
    Impl* d = static_cast<Impl*>(opaque);
    std::string p = name, from = base;
    if (p.rfind("./", 0) == 0 || p.rfind("../", 0) == 0) {
      const size_t cut = from.rfind('/');
      p = (cut == std::string::npos ? std::string() : from.substr(0, cut + 1)) + p;
    }
    std::vector<std::string> parts;
    for (size_t s = 0; s <= p.size();) {
      const size_t e = std::min(p.find('/', s), p.size());
      const std::string part = p.substr(s, e - s);
      if (part == ".." && !parts.empty()) parts.pop_back();
      else if (part != "." && part != ".." && !part.empty()) parts.push_back(part);
      s = e + 1;
    }
    std::string out;
    for (const auto& s : parts) out += (out.empty() ? "" : "/") + s;
    if (!d->source(out)) {
      if (d->source(out + ".ts")) out += ".ts";
      else if (d->source(out + ".js")) out += ".js";
      else if (out.size() > 3 && out.ends_with(".js") && d->source(out.substr(0, out.size() - 3) + ".ts")) out.replace(out.size() - 2, 2, "ts");
    }
    return js_strdup(c, out.c_str());
  }
  static JSModuleDef* load_module(JSContext* c, const char* name, void* opaque) {
    const std::string* src = static_cast<Impl*>(opaque)->source(name);
    if (!src) {
      JS_ThrowReferenceError(c, "없는 스크립트 파일: %s", name);
      return nullptr;
    }
    auto& debug = static_cast<Impl*>(opaque)->debug;
    if (debug) JS_SetDebugLines(static_cast<Impl*>(opaque)->rt, true);
    JSValue f = JS_Eval(c, src->c_str(), src->size(), name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (debug) {
      JS_SetDebugLines(static_cast<Impl*>(opaque)->rt, false);
      debug->changed();
    }
    if (JS_IsException(f)) return nullptr;
    auto* m = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(f));
    JS_FreeValue(c, f);
    return m;
  }
  static int interrupt(JSContext*, void* opaque) {
    const Impl* d = static_cast<Impl*>(opaque);
    const auto lost = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(d->debug ? d->debug->spent : 0));
    return Clock::now() > d->deadline + lost;  // 디버거가 적는 데 쓴 시간은 스크립트의 몫이 아니다
  }

  // ---- 부르기
  bool jobs() {
    JSContext* c = nullptr;
    for (;;) {
      const int r = JS_ExecutePendingJob(rt, &c);
      if (r == 0) return true;
      if (r < 0) return false;
    }
  }
  // 끊겼거나 메모리가 없을 때. JS 안의 오류는 prelude가 이미 잡았다
  void broken(bool again = false) {
    JSValue e = JS_GetException(ctx);
    const bool cut = JS_IsUncatchableError(e);
    const std::string why = cut ? std::string() : text(ctx, e);
    JS_FreeValue(ctx, e);
    if (cut && !again) {
      deadline = Clock::now() + std::chrono::milliseconds(200);
      JSValue f = JS_GetPropertyStr(ctx, api, "interrupted");
      JSValue r = JS_Call(ctx, f, api, 0, nullptr);
      JS_FreeValue(ctx, f);
      if (JS_IsException(r)) broken(true);
      JS_FreeValue(ctx, r);
      return;
    }
    fail(0, "스크립트를 더 돌릴 수 없어 모두 껐다: " + (why.empty() ? "메모리나 시간이 모자람" : why));
    dead = true;
  }
  JSValue enter(const char* fn, int argc, JSValueConst* argv, double limit) {
    if (dead || JS_IsUndefined(api)) return JS_UNDEFINED;
    const auto t0 = Clock::now();
    // 엔진 명령이 다시 스크립트를 부르는 길은 없지만, 있어도 바깥 한도를 늘리지 않는다
    if (depth == 0) {
      JS_UpdateStackTop(rt);
      if (debug) debug->spent = 0;
      deadline = t0 + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(limit));
    }
    ++depth;
    JSValue f = JS_GetPropertyStr(ctx, api, fn);
    JSValue r = JS_Call(ctx, f, api, argc, argv);
    JS_FreeValue(ctx, f);
    if (JS_IsException(r)) broken();
    if (!dead && !jobs()) broken();
    --depth;
    spent += seconds(Clock::now() - t0);
    return r;
  }
  void enter_number(const char* fn, double x, double limit) {
    JSValue a = JS_NewFloat64(ctx, x);
    JS_FreeValue(ctx, enter(fn, 1, &a, limit));
  }
};

Runner::Runner(const PrismGameHostV1* host, Source source, const std::string& input_table, const Breakpoints* points, const PrismNetV1* net) : d_(std::make_unique<Impl>()) {
  Impl& d = *d_;
  d.host = host;
  d.net = net;
  d.source = std::move(source);
  if (!host->input_actions(host->host, input_table.c_str())) d.fail(0, "입력 표가 맞지 않아 기본 표를 쓴다 (input.set)");
  d.rt = JS_NewRuntime();
  if (!d.rt) return;
  JS_SetMemoryLimit(d.rt, kMemory);
  JS_SetMaxStackSize(d.rt, kStack);
  if (points && !points->empty()) d.debug = std::make_unique<Debugger>(d.rt, *points);
  d.ctx = JS_NewContext(d.rt);
  if (!d.ctx) return;
  JS_SetContextOpaque(d.ctx, &d);
  d.deadline = Clock::now() + std::chrono::seconds(5);
  JS_SetInterruptHandler(d.rt, Impl::interrupt, &d);
  JS_SetModuleLoaderFunc(d.rt, Impl::normalize, Impl::load_module, &d);

  struct Def {
    const char* name;
    JSCFunction* fn;
    int args;
  };
  const Def defs[] = {{"node", Impl::f_node, 1}, {"parent", Impl::f_parent, 1}, {"children", Impl::f_children, 1}, {"find", Impl::f_find, 1},
                      {"scripts", Impl::f_scripts, 1}, {"get", Impl::f_get, 2}, {"set", Impl::f_set, 2}, {"visible", Impl::f_visible, 2},
                      {"impulse", Impl::f_impulse, 1}, {"spawn", Impl::f_spawn, 2}, {"destroy", Impl::f_destroy, 1},
                      {"character", Impl::f_character, 5}, {"characterState", Impl::f_character_state, 1},
                      {"characterMove", Impl::f_character_move, 3}, {"characterJump", Impl::f_character_jump, 2},
                      {"characterTeleport", Impl::f_character_teleport, 1}, {"raycast", Impl::f_raycast, 2},
                      {"cameraSet", Impl::f_camera_set, 0}, {"cameraGet", Impl::f_camera_get, 0}, {"cameraViews", Impl::f_camera_views, 2}, {"cameraView", Impl::f_camera_view, 2}, {"action", Impl::f_action, 1},
                      {"input", Impl::f_input, 1}, {"mouse", Impl::f_mouse, 0}, {"mouseLock", Impl::f_mouse_lock, 1},
                      {"command", Impl::f_command, 2}, {"restart", Impl::f_restart, 1}, {"log", Impl::f_log, 3}, {"error", Impl::f_error, 2},
                      {"animClip", Impl::f_anim_clip, 2}, {"animClips", Impl::f_anim_clips, 1}, {"animJoint", Impl::f_anim_joint, 2},
                      {"animPlay", Impl::f_anim_play, 7}, {"animStop", Impl::f_anim_stop, 3}, {"animSet", Impl::f_anim_set, 4},
                      {"animState", Impl::f_anim_state, 2}, {"animParam", Impl::f_anim_param, 2}, {"animParamSet", Impl::f_anim_param_set, 3},
                      {"animParamGet", Impl::f_anim_param_get, 2}, {"animCurrent", Impl::f_anim_current, 2}, {"animGo", Impl::f_anim_go, 4},
                      {"animPart", Impl::f_anim_part, 2}, {"animIk", Impl::f_anim_ik, 6}, {"morphs", Impl::f_morphs, 1}, {"morph", Impl::f_morph, 4}, {"push", Impl::f_push, 3}, {"layer", Impl::f_layer, 1}, {"query", Impl::f_query, 5},
                      {"joint", Impl::f_joint, 2}, {"jointSet", Impl::f_joint_set, 4}, {"jointState", Impl::f_joint_state, 1},
                      {"vehicleDrive", Impl::f_vehicle_drive, 1}, {"vehicleState", Impl::f_vehicle_state, 2},
                      {"soft", Impl::f_soft, 1}, {"softPoint", Impl::f_soft_point, 2}, {"softPin", Impl::f_soft_pin, 4}, {"softFree", Impl::f_soft_free, 2}, {"softPush", Impl::f_soft_push, 1},
                      {"puppet", Impl::f_puppet, 2}, {"characterStep", Impl::f_character_step, 3}, {"characterRestore", Impl::f_character_restore, 2},
                      {"netOpen", Impl::f_net_open, 2}, {"netClose", Impl::f_net_close, 0}, {"netSend", Impl::f_net_send, 2}, {"netReceive", Impl::f_net_receive, 1},
                      {"ragdoll", Impl::f_ragdoll, 1}, {"ragdollStop", Impl::f_ragdoll_stop, 2}, {"ragdollState", Impl::f_ragdoll_state, 2},
                      {"agent", Impl::f_agent, 2}, {"agentGo", Impl::f_agent_go, 4}, {"agentStop", Impl::f_agent_stop, 1}, {"agentState", Impl::f_agent_state, 1},
                      {"agentPath", Impl::f_agent_path, 1}, {"navAsk", Impl::f_nav_ask, 2}, {"navAnswer", Impl::f_nav_answer, 1}, {"navPoint", Impl::f_nav_point, 2},
                      {"inputOf", Impl::f_input_of, 2}, {"pads", Impl::f_pads, 0}, {"keyboard", Impl::f_keyboard, 1}, {"bind", Impl::f_bind, 2},
                      {"keys", Impl::f_keys, 1}, {"lastKey", Impl::f_last_key, 0}, {"rumble", Impl::f_rumble, 4}, {"tagged", Impl::f_tagged, 1}, {"tag", Impl::f_tag, 3},
                      {"enable", Impl::f_enable, 2}, {"saveRead", Impl::f_save_read, 1}, {"saveWrite", Impl::f_save_write, 2}, {"saveSlots", Impl::f_save_slots, 0},
                      {"jobs", Impl::f_jobs, 0}, {"load", Impl::f_load, 1}};
  JSContext* c = d.ctx;
  JSValue n = JS_NewObject(c);
  for (const Def& k : defs) JS_SetPropertyStr(c, n, k.name, JS_NewCFunction(c, k.fn, k.name, k.args));
  // C++ 배열을 그대로 보는 Float64Array: 숫자를 복사 없이 주고받는다
  auto view = [&](double* p, size_t count) {
    JSValue buf = JS_NewArrayBuffer(c, reinterpret_cast<uint8_t*>(p), count * sizeof(double), 0, nullptr, nullptr, false);
    JSValue a = JS_NewTypedArray(c, 1, &buf, JS_TYPED_ARRAY_FLOAT64);
    JS_FreeValue(c, buf);
    return a;
  };
  JSValue args[3] = {n, view(d.b, std::size(d.b)), view(d.contact, std::size(d.contact))};
  JSValue global = JS_GetGlobalObject(c);
  JS_DefinePropertyValueStr(c, global, "__take", JS_NewCFunction(c, Impl::f_take, "__take", 1), 0);
  std::string prelude;
  for (const std::string_view piece : kPrelude) prelude += piece;
  JSValue make = JS_Eval(c, prelude.c_str(), prelude.size(), "prism:core", JS_EVAL_TYPE_GLOBAL);
  d.api = JS_IsException(make) ? JS_DupValue(c, make) : JS_Call(c, make, JS_UNDEFINED, 3, args);
  if (JS_IsException(d.api)) {
    d.api = JS_UNDEFINED;
    d.broken(true);
  }
  JS_FreeValue(c, make);
  JS_FreeValue(c, global);
  for (JSValue& a : args) JS_FreeValue(c, a);
}

Runner::~Runner() {
  Impl& d = *d_;
  if (d.ctx) {
    JS_FreeValue(d.ctx, d.api);
    JS_FreeValue(d.ctx, d.taken);
    JS_FreeContext(d.ctx);
  }
  if (d.rt) JS_FreeRuntime(d.rt);
}

int Runner::start() {
  Impl& d = *d_;
  // 지난 게임이 남긴 2D 화면 값(점수 등)을 비운다
  int32_t good = 0;
  const std::string last = d.host->command(d.host->host, "ui.state.get", "{}", &good);
  if (good && Json::valid(last)) {
    const Json values = Json::parse(last)["values"];
    if (values.is_obj())
      for (const auto& [key, value] : values.obj())
        if (!value.is_null()) d.host->command(d.host->host, "ui.state.set", ("{\"key\":" + Json(key).stringify() + ",\"value\":null}").c_str(), &good);
  }
  JSValue r = d.enter("start", 0, nullptr, kStartLimit);
  if (JS_IsNumber(r)) d.count = int(Impl::number(d.ctx, r));
  if (d.ctx) JS_FreeValue(d.ctx, r);
  return d.count;
}
void Runner::fixed_update(double dt) { d_->enter_number("fixed", dt, kStepLimit); }
void Runner::contacts(const PrismGameContact* list, uint32_t count) {
  Impl& d = *d_;
  for (uint32_t at = 0; at < count; at += kContacts) {
    const uint32_t n = std::min(kContacts, count - at);
    for (uint32_t i = 0; i < n; ++i) {
      const PrismGameContact& k = list[at + i];
      const double row[kContactSize] = {double(k.a),  double(k.b),  k.point[0], k.point[1], k.point[2],       k.normal[0],
                                        k.normal[1], k.normal[2], k.speed,    double(k.trigger), double(k.begin)};
      std::memcpy(d.contact + i * kContactSize, row, sizeof row);
    }
    d.enter_number("contacts", n, kStepLimit);
  }
}
void Runner::anim_events(const PrismGameAnimEvent* list, uint32_t count) {
  Impl& d = *d_;
  for (uint32_t i = 0; i < count && !d.dead && d.ctx; ++i) {
    JSValue a[4] = {JS_NewFloat64(d.ctx, double(list[i].node)), JS_NewString(d.ctx, list[i].name), JS_NewString(d.ctx, list[i].clip),
                    JS_NewInt32(d.ctx, list[i].layer)};
    JS_FreeValue(d.ctx, d.enter("animation", 4, a, kStepLimit));
    for (JSValue& v : a) JS_FreeValue(d.ctx, v);
  }
}
void Runner::update(double dt) {
  Impl& d = *d_;
  for (const auto& [name, data] : std::exchange(d.events, {})) {
    if (d.dead || !d.ctx) break;
    JSValue a[2] = {JS_NewStringLen(d.ctx, name.data(), name.size()), JS_NewStringLen(d.ctx, data.data(), data.size())};
    JS_FreeValue(d.ctx, d.enter("event", 2, a, kStepLimit));
    for (JSValue& v : a) JS_FreeValue(d.ctx, v);
  }
  d.enter_number("update", dt, kStepLimit);
  d.last_ms = d.spent * 1000;
  d.spent = 0;
  d.logs = 0;
}
void Runner::event(const std::string& name, const std::string& data) {
  if (d_->events.size() < 100) d_->events.emplace_back(name, data);
}
void Runner::stop() {
  if (d_->ctx) JS_FreeValue(d_->ctx, d_->enter("stop", 0, nullptr, kStepLimit));
}
const std::vector<Failure>& Runner::failures() const { return d_->failures; }
Debugger* Runner::debugger() { return d_->debug.get(); }
int Runner::scripts() const { return d_->count; }
double Runner::frame_ms() const { return d_->last_ms; }
size_t Runner::memory() const {
  if (!d_->rt) return 0;
  JSMemoryUsage m;
  JS_ComputeMemoryUsage(d_->rt, &m);
  return size_t(m.malloc_size);
}

}  // namespace prism::script

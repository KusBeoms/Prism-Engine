#include "debugger.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iterator>

#include "prism_quickjs_debug.h"

namespace prism::script {

namespace {

using city::Json;
constexpr size_t kSteps = 5000, kBytes = 16u << 20;  // 한 번 멈출 때 적는 한도
constexpr int kDeep = 32, kVars = 60, kText = 200, kItems = 12;

std::string atom(JSContext* c, JSAtom a) {
  const char* s = JS_AtomToCString(c, a);
  std::string out = s ? s : "";
  if (s) JS_FreeCString(c, s);
  else JS_FreeValue(c, JS_GetException(c));
  return out;
}

// getter를 부르지 않고 읽는다 (읽기만 해도 게임이 달라지면 안 된다)
bool own(JSContext* c, JSValueConst v, JSAtom key, JSValue* out) {
  JSPropertyDescriptor d;
  const int r = JS_GetOwnProperty(c, &d, v, key);
  if (r < 0) JS_FreeValue(c, JS_GetException(c));
  if (r <= 0) return false;
  JS_FreeValue(c, d.getter);
  JS_FreeValue(c, d.setter);
  if (d.flags & JS_PROP_GETSET) {
    JS_FreeValue(c, d.value);
    return false;
  }
  *out = d.value;
  return true;
}
bool own(JSContext* c, JSValueConst v, const char* key, JSValue* out) {
  const JSAtom a = JS_NewAtom(c, key);
  const bool r = own(c, v, a, out);
  JS_FreeAtom(c, a);
  return r;
}

std::string cut(std::string s, size_t n) {
  if (s.size() <= n) return s;
  while (n && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;  // 글자 가운데서 자르지 않는다
  return s.substr(0, n) + "…";
}

std::string number(double x) {
  if (std::isnan(x)) return "NaN";
  if (std::isinf(x)) return x > 0 ? "Infinity" : "-Infinity";
  char b[40];
  std::snprintf(b, sizeof b, "%.7g", x);
  return b;
}

std::string name_of(JSContext* c, JSValueConst fn) {
  JSValue n = JS_UNDEFINED;
  std::string out;
  if (JS_IsObject(fn) && own(c, fn, "name", &n) && JS_IsString(n))
    if (const char* s = JS_ToCString(c, n)) {
      out = s;
      JS_FreeCString(c, s);
    }
  JS_FreeValue(c, n);
  return out;
}

std::string show(JSContext* c, JSValueConst v, int deep) {
  if (JS_IsUndefined(v)) return "undefined";
  if (JS_IsNull(v)) return "null";
  if (JS_IsBool(v)) return JS_ToBool(c, v) ? "true" : "false";
  if (JS_IsNumber(v)) {
    double x = 0;
    JS_ToFloat64(c, &x, v);
    return number(x);
  }
  if (JS_IsString(v)) {
    const char* s = JS_ToCString(c, v);
    const std::string t = s ? cut(s, kText) : "";
    if (s) JS_FreeCString(c, s);
    return Json(t).stringify();
  }
  if (JS_IsFunction(c, v)) return "함수 " + name_of(c, v);
  if (!JS_IsObject(v)) return "(값)";
  if (JS_IsProxy(v)) return "Proxy";
  std::string cls;
  if (JSValue proto = JS_GetPrototype(c, v); JS_IsObject(proto)) {
    JSValue make = JS_UNDEFINED;
    if (own(c, proto, "constructor", &make)) cls = name_of(c, make);
    JS_FreeValue(c, make);
    JS_FreeValue(c, proto);
  } else {
    if (JS_IsException(proto)) JS_FreeValue(c, JS_GetException(c));
    JS_FreeValue(c, proto);
  }
  const bool list = JS_IsArray(v);
  JSPropertyEnum* keys = nullptr;
  uint32_t n = 0;
  if (JS_GetOwnPropertyNames(c, &keys, &n, v, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
    JS_FreeValue(c, JS_GetException(c));
    return cls.empty() ? "{}" : cls;
  }
  std::string out = list ? "(" + std::to_string(n) + ") [" : (cls.empty() || cls == "Object" ? "" : cls + " ") + "{";
  if (deep <= 0 && n) {
    out += "…";
  } else {
    for (uint32_t i = 0; i < n; ++i) {
      if (i) out += ", ";
      if (i >= uint32_t(kItems)) {
        out += "…";
        break;
      }
      if (!list) out += cut(atom(c, keys[i].atom), 60) + ": ";
      JSValue item = JS_UNDEFINED;
      if (own(c, v, keys[i].atom, &item)) out += show(c, item, deep - 1);
      else out += "(부를 때 정해짐)";
      JS_FreeValue(c, item);
    }
  }
  JS_FreePropertyEnum(c, keys, n);
  return cut(out, 2000) + (list ? "]" : "}");
}

struct Vars {
  std::vector<std::string> names;
  std::vector<Json> rows;
  void add(const std::string& name, const char* kind, std::string value) {
    if (rows.size() >= size_t(kVars)) return;
    Json r = Json::object();
    r.set("name", name);
    r.set("kind", kind);
    r.set("value", std::move(value));
    const auto it = std::find(names.begin(), names.end(), name);
    if (it != names.end()) {
      // 같은 이름이면 안쪽(뒤에 온) 지역 변수가 이긴다. 바깥 값은 안쪽을 가리지 않는다
      if (std::string_view(kind) != "outer") rows[size_t(it - names.begin())] = std::move(r);
      return;
    }
    names.push_back(name);
    rows.push_back(std::move(r));
  }
};

void on_var(JSContext* c, void* opaque, JSAtom name, int kind, JSValueConst v) {
  if (JS_IsUninitialized(v)) return;
  const std::string n = atom(c, name);
  if (n.empty() || n[0] == '<' || n == "arguments" || n == "new.target" || n == "home_object" || n == "this.active_func") return;
  if (kind == JS_DEBUG_OUTER && JS_IsFunction(c, v)) return;  // 모듈의 함수와 클래스
  static const char* const kinds[] = {"arg", "local", "outer"};
  static_cast<Vars*>(opaque)->add(n, kinds[kind], show(c, v, 2));
}

}  // namespace

struct Debugger::Hooks {
  static void line(JSContext* c, void* self, uint32_t line, JSValueConst this_val);
  static void found(void* self, const char* file, uint32_t line) { static_cast<Debugger*>(self)->found_[file].insert(int(line)); }
  static void record(Debugger& d, JSContext* c, uint32_t line, JSValueConst this_val, bool hit);
};

Debugger::Debugger(JSRuntime* rt, const Breakpoints& points) : points_(points) {
  const JSDebugHooks hooks{Hooks::line, Hooks::found, this};
  JS_SetDebugHooks(rt, &hooks);
}

int Debugger::line_of(const std::string& file, int line) const {
  const auto it = found_.find(file);
  if (it == found_.end()) return 0;
  const auto k = it->second.lower_bound(line);
  return k == it->second.end() ? 0 : *k;
}

void Debugger::changed() {
  real_.clear();
  any_.clear();
  for (const auto& [file, lines] : points_.lines)
    for (const int want : lines)
      if (const int line = line_of(file, want)) {
        real_[file].insert(line);
        if (any_.size() <= size_t(line)) any_.resize(size_t(line) + 1);
        any_[size_t(line)] = true;
      }
}

void Debugger::Hooks::line(JSContext* c, void* self, uint32_t line, JSValueConst this_val) {
  Debugger& d = *static_cast<Debugger*>(self);
  if (d.held_) d.move(Step::Continue);  // 게임을 그냥 다시 돌렸다: 적어 둔 것은 버린다
  bool hit = false;
  if (line < d.any_.size() && d.any_[line]) {
    JSDebugFrame f;
    if (JS_DebugFrame(c, 0, &f)) {
      const auto it = d.real_.find(atom(c, f.file));
      hit = it != d.real_.end() && it->second.count(int(line));
    }
  }
  if (!d.on_ && !hit && !d.next_) return;
  d.on_ = true;
  d.next_ = false;
  const auto t0 = std::chrono::steady_clock::now();
  record(d, c, line, this_val, hit);
  d.spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

void Debugger::Hooks::record(Debugger& d, JSContext* c, uint32_t line, JSValueConst this_val, bool hit) {
  if (d.steps_.size() >= kSteps || d.bytes_ >= kBytes) {
    d.cut_ = true;
    return;
  }
  At at;
  at.hit = hit;
  JSDebugFrame f;
  for (int i = 0; i < kDeep && JS_DebugFrame(c, i, &f); ++i) {
    Call k{name_of(c, f.func), atom(c, f.file), i ? f.line : int(line)};
    if (k.file.rfind("prism:", 0) == 0) continue;  // 엔진이 넣은 기본 코드
    if (k.name.empty()) k.name = "(이름 없음)";
    at.stack.push_back(std::move(k));
  }
  if (at.stack.empty()) return;
  Vars vars;
  if (!JS_IsUndefined(this_val)) vars.add("this", "this", show(c, this_val, 2));
  JS_DebugVars(c, 0, on_var, &vars);
  Json list = Json::array();
  for (Json& r : vars.rows) list.push(std::move(r));
  at.vars = list.stringify();
  d.bytes_ += at.vars.size() + at.stack.size() * 64;
  d.steps_.push_back(std::move(at));
}

bool Debugger::frame_end() {
  if (!on_) return false;
  on_ = false;
  if (steps_.empty()) return false;
  held_ = true;
  at_ = 0;
  return true;
}

bool Debugger::move(Step kind) {
  if (held_) {
    const size_t deep = steps_[at_].stack.size();
    if (kind == Step::Back) {
      for (size_t i = at_; i-- > 0;)
        if (steps_[i].stack.size() <= deep) {
          at_ = i;
          break;
        }
      return true;
    }
    for (size_t i = at_ + 1; i < steps_.size(); ++i) {
      const size_t d = steps_[i].stack.size();
      const bool here = kind == Step::Into || (kind == Step::Over && d <= deep) || (kind == Step::Out && d < deep) || steps_[i].hit;
      if (!here) continue;
      at_ = i;
      return true;
    }
  }
  steps_.clear();
  bytes_ = 0;
  cut_ = held_ = on_ = false;
  next_ = kind != Step::Continue && kind != Step::Back;
  return false;
}

Json Debugger::state() const {
  if (!held_) return Json();
  const At& at = steps_[at_];
  Json r = Json::object();
  r.set("file", at.stack[0].file);
  r.set("line", at.stack[0].line);
  r.set("hit", at.hit);
  r.set("step", double(at_ + 1));
  r.set("steps", double(steps_.size()));
  r.set("cut", cut_);
  Json stack = Json::array();
  for (const Call& k : at.stack) {
    Json f = Json::object();
    f.set("name", k.name);
    f.set("file", k.file);
    f.set("line", k.line);
    stack.push(std::move(f));
  }
  r.set("stack", std::move(stack));
  r.set("vars", Json::parse(at.vars));
  return r;
}

}  // namespace prism::script

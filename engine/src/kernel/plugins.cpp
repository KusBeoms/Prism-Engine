#include "prism/kernel/plugins.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>

#include "prism/kernel/kernel.hpp"

#if defined(PRISM_HAS_DLOPEN)
#include <dlfcn.h>
#endif

namespace prism::detail {
void command_result(PrismCommandCtx* ctx, const char* json);
void command_error(PrismCommandCtx* ctx, const char* message);
}  // namespace prism::detail

namespace prism {

struct Plugins::Loaded {
  const PrismPluginV1* desc = nullptr;
  std::string source;
  void* library = nullptr;
  void* state = nullptr;
  bool active = false;
  bool enabled = true;
  // 플러그인마다 자기 호스트 표를 갖는다. host 포인터가 이 구조체를 가리켜서,
  // 등록된 명령이 어느 플러그인 것인지 알 수 있다.
  Kernel* kernel = nullptr;
  PrismHostApiV1 api{};
};

namespace {

using Loaded = Plugins::Loaded;

Loaded& self(void* host) { return *static_cast<Loaded*>(host); }

void host_log(void* host, PrismLogLevel level, const char* plugin, const char* message) {
  Loaded& l = self(host);
  l.kernel->log().write(level, plugin ? plugin : l.desc->name, message ? message : "");
}

int32_t host_register_command(void* host, const PrismCommandDesc* desc) {
  Loaded& l = self(host);
  if (!desc) return -1;
  int rc = l.kernel->commands().add(*desc, l.desc->name);
  if (rc != 0)
    l.kernel->log().write(PRISM_LOG_ERROR, l.desc->name,
                          std::string("command not registered (") + std::to_string(rc) + "): " +
                              (desc->name ? desc->name : "(null)"));
  return rc;
}

uint32_t host_topic_id(void* host, const char* name) { return self(host).kernel->bus().topic(name ? name : ""); }

int32_t host_subscribe(void* host, uint32_t topic, PrismTopicFn fn, void* user) {
  return self(host).kernel->bus().subscribe(topic, fn, user, host);
}

void host_publish(void* host, uint32_t topic, const void* msg, uint32_t size) {
  self(host).kernel->bus().publish(topic, msg, size);
}

std::string state_key(Loaded& l, const char* key) { return std::string(l.desc->name) + "/" + (key ? key : ""); }

void host_state_put(void* host, const char* key, const char* value) {
  Loaded& l = self(host);
  auto& store = l.kernel->plugin_state();
  if (value) store[state_key(l, key)] = value;
  else store.erase(state_key(l, key));
}

const char* host_state_get(void* host, const char* key) {
  Loaded& l = self(host);
  auto& store = l.kernel->plugin_state();
  auto it = store.find(state_key(l, key));
  return it == store.end() ? nullptr : it->second.c_str();
}

void host_service_put(void* host, const char* name, const void* table) {
  if (!name) return;
  auto& s = self(host).kernel->services();
  if (table) s[name] = table;
  else s.erase(name);
}
const void* host_service_get(void* host, const char* name) { return name ? self(host).kernel->service(name) : nullptr; }

void fill_api(Loaded& l) {
  l.api.struct_size = sizeof(PrismHostApiV1);
  l.api.engine_api = PRISM_ENGINE_API_VERSION;
  l.api.host = &l;
  l.api.log = host_log;
  l.api.register_command = host_register_command;
  l.api.command_result = detail::command_result;
  l.api.command_error = detail::command_error;
  l.api.topic_id = host_topic_id;
  l.api.subscribe = host_subscribe;
  l.api.publish = host_publish;
  l.api.state_put = host_state_put;
  l.api.state_get = host_state_get;
  l.api.service_put = host_service_put;
  l.api.service_get = host_service_get;
}

void set_error(std::string* error, std::string msg) {
  if (error) *error = std::move(msg);
}

}  // namespace

Plugins::Plugins(Kernel& kernel) : kernel_(kernel) {}

Plugins::~Plugins() {
  stop();
#if defined(PRISM_HAS_DLOPEN)
  for (auto& l : loaded_)
    if (l->library) dlclose(l->library);
#endif
}

bool Plugins::add(const PrismPluginV1* desc, std::string source, void* library, std::string* error) {
  if (!desc) {
    set_error(error, source + ": entry returned null");
    return false;
  }
  if (desc->abi != PRISM_PLUGIN_ABI_V1) {
    set_error(error, source + ": plugin ABI " + std::to_string(desc->abi) + " is not " +
                         std::to_string(PRISM_PLUGIN_ABI_V1));
    return false;
  }
  if (!desc->name || !*desc->name || !desc->register_plugin) {
    set_error(error, source + ": plugin has no name or register_plugin");
    return false;
  }
  if (desc->engine_api > PRISM_ENGINE_API_VERSION) {
    set_error(error, std::string(desc->name) + " needs engine API " + std::to_string(desc->engine_api) +
                         ", this engine has " + std::to_string(PRISM_ENGINE_API_VERSION));
    return false;
  }
  for (auto& l : loaded_) {
    if (std::string_view(l->desc->name) == desc->name) {
      set_error(error, std::string("duplicate plugin: ") + desc->name);
      return false;
    }
  }
  auto l = std::make_unique<Loaded>();
  l->desc = desc;
  l->source = std::move(source);
  l->library = library;
  l->kernel = &kernel_;
  fill_api(*l);
  loaded_.push_back(std::move(l));
  return true;
}

bool Plugins::add_static(PrismPluginEntryFn entry, std::string* error) {
  if (!entry) {
    set_error(error, "null entry");
    return false;
  }
  return add(entry(), "static", nullptr, error);
}

bool Plugins::add_library(const std::string& path, std::string* error) {
#if defined(PRISM_HAS_DLOPEN)
  void* lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    const char* why = dlerror();
    set_error(error, path + ": " + (why ? why : "dlopen failed"));
    return false;
  }
  auto entry = reinterpret_cast<PrismPluginEntryFn>(dlsym(lib, "prism_plugin_v1_entry"));
  if (!entry) {
    dlclose(lib);
    set_error(error, path + ": no prism_plugin_v1_entry");
    return false;
  }
  if (!add(entry(), path, lib, error)) {
    dlclose(lib);
    return false;
  }
  return true;
#else
  set_error(error, path + ": shared plugins are not supported on this platform");
  return false;
#endif
}

bool Plugins::add_builtin(std::string* error) {
  BuiltinPlugins b = builtin_plugins();
  for (size_t i = 0; i < b.count; ++i)
    if (!add_static(b.entries[i], error)) return false;
  return true;
}

bool Plugins::start(std::string* error) {
  // 이름 -> 인덱스
  std::map<std::string, size_t, std::less<>> by_name;
  for (size_t i = 0; i < loaded_.size(); ++i) by_name.emplace(loaded_[i]->desc->name, i);

  // 깊이 우선 위상 정렬. 이미 올라간 플러그인은 건너뛴다. 이름 순으로 돌아 결과가 늘 같다.
  std::vector<int> mark(loaded_.size(), 0);  // 0 미방문, 1 방문 중, 2 끝
  std::vector<size_t> order;
  std::string err;
  std::function<bool(size_t)> visit = [&](size_t i) -> bool {
    if (mark[i] == 2) return true;
    if (mark[i] == 1) {
      err = std::string("dependency cycle at ") + loaded_[i]->desc->name;
      return false;
    }
    mark[i] = 1;
    const PrismPluginV1* d = loaded_[i]->desc;
    for (uint32_t k = 0; k < d->depends_count; ++k) {
      const char* dep = d->depends ? d->depends[k] : nullptr;
      auto it = dep ? by_name.find(dep) : by_name.end();
      if (it == by_name.end()) {
        err = std::string(d->name) + " depends on missing plugin " + (dep ? dep : "(null)");
        return false;
      }
      if (!visit(it->second)) return false;
    }
    mark[i] = 2;
    order.push_back(i);
    return true;
  };
  for (auto& [name, i] : by_name) {
    if (!visit(i)) {
      set_error(error, err);
      return false;
    }
  }

  for (size_t i : order) {
    Loaded& l = *loaded_[i];
    if (l.active || !l.enabled) continue;
    bool deps_up = true;
    for (uint32_t k = 0; k < l.desc->depends_count; ++k) {
      size_t d = find(l.desc->depends[k]);
      if (d == loaded_.size() || !loaded_[d]->active) deps_up = false;
    }
    if (!deps_up) {
      kernel_.log().write(PRISM_LOG_WARN, "prism.kernel",
                          std::string("plugin skipped (dependency off): ") + l.desc->name);
      continue;
    }
    if (!up(i, error)) {
      stop();
      return false;
    }
  }
  return true;
}

size_t Plugins::find(std::string_view name) const {
  for (size_t i = 0; i < loaded_.size(); ++i)
    if (name == loaded_[i]->desc->name) return i;
  return loaded_.size();
}

bool Plugins::has(std::string_view name) const { return find(name) != loaded_.size(); }

bool Plugins::up(size_t i, std::string* error) {
  Loaded& l = *loaded_[i];
  void* state = nullptr;
  int32_t rc = l.desc->register_plugin(&l.api, &state);
  if (rc != 0) {
    kernel_.commands().remove_plugin(l.desc->name);
    kernel_.bus().unsubscribe_owner(&l);
    set_error(error, std::string(l.desc->name) + ": register_plugin failed with code " + std::to_string(rc));
    return false;
  }
  l.state = state;
  l.active = true;
  order_.push_back(i);
  kernel_.log().write(PRISM_LOG_DEBUG, "prism.kernel", std::string("plugin up: ") + l.desc->name);
  return true;
}

void Plugins::down(size_t i) {
  Loaded& l = *loaded_[i];
  if (!l.active) return;
  if (l.desc->shutdown) l.desc->shutdown(l.state);
  kernel_.commands().remove_plugin(l.desc->name);
  kernel_.bus().unsubscribe_owner(&l);
  l.state = nullptr;
  l.active = false;
  std::erase(order_, i);
  kernel_.log().write(PRISM_LOG_DEBUG, "prism.kernel", std::string("plugin down: ") + l.desc->name);
}

bool Plugins::set_enabled(std::string_view name, bool enabled, std::string* error, std::vector<std::string>* off) {
  size_t i = find(name);
  if (i == loaded_.size()) {
    set_error(error, std::string("no such plugin: ") + std::string(name));
    return false;
  }
  Loaded& l = *loaded_[i];
  if (!enabled) {
    // 이 플러그인에 기대는 켜진 플러그인부터 (올린 순서의 거꾸로) 내린다.
    std::vector<bool> doomed(loaded_.size(), false);
    doomed[i] = true;
    for (size_t k : order_) {
      const PrismPluginV1* d = loaded_[k]->desc;
      for (uint32_t j = 0; j < d->depends_count; ++j) {
        size_t dep = find(d->depends[j]);
        if (dep < doomed.size() && doomed[dep]) doomed[k] = true;
      }
    }
    std::vector<size_t> victims;
    for (auto it = order_.rbegin(); it != order_.rend(); ++it)
      if (doomed[*it]) victims.push_back(*it);
    for (size_t k : victims) {
      down(k);
      if (off) off->push_back(loaded_[k]->desc->name);
    }
    l.enabled = false;
    return true;
  }
  l.enabled = true;
  if (l.active) return true;
  for (uint32_t j = 0; j < l.desc->depends_count; ++j) {
    size_t dep = find(l.desc->depends[j]);
    if (dep == loaded_.size() || !loaded_[dep]->active) {
      set_error(error, std::string(l.desc->name) + " needs " + l.desc->depends[j] + " on first");
      l.enabled = false;
      return false;
    }
  }
  return up(i, error);
}

bool Plugins::reload(std::string_view name, std::string* error) {
  size_t i = find(name);
  if (i == loaded_.size()) {
    set_error(error, std::string("no such plugin: ") + std::string(name));
    return false;
  }
  Loaded& l = *loaded_[i];
  // 이 플러그인에 기대는 켜진 플러그인도 내렸다가 다시 올린다.
  std::vector<std::string> dependents;
  std::string ignored;
  const bool was_enabled = l.enabled;
  if (!set_enabled(name, false, &ignored, &dependents)) return false;
#if defined(PRISM_HAS_DLOPEN)
  if (l.library) {
    const std::string path = l.source;
    dlclose(l.library);
    l.library = nullptr;
    void* lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    auto entry = lib ? reinterpret_cast<PrismPluginEntryFn>(dlsym(lib, "prism_plugin_v1_entry")) : nullptr;
    const PrismPluginV1* desc = entry ? entry() : nullptr;
    if (!desc || desc->abi != PRISM_PLUGIN_ABI_V1 || !desc->name || std::string_view(desc->name) != name ||
        !desc->register_plugin || desc->engine_api > PRISM_ENGINE_API_VERSION) {
      const char* why = lib ? nullptr : dlerror();
      if (lib) dlclose(lib);
      // 이름을 계속 쓸 수 있게 옛 설명을 남겨 둘 수 없으니(라이브러리를 닫았다) 목록에서 뺀다.
      loaded_.erase(loaded_.begin() + static_cast<std::ptrdiff_t>(i));
      for (auto& k : order_)
        if (k > i) --k;
      set_error(error, std::string(name) + ": reload failed" + (why ? std::string(": ") + why : ""));
      return false;
    }
    l.library = lib;
    l.desc = desc;
  }
#endif
  if (!was_enabled) return true;
  if (!set_enabled(name, true, error)) return false;
  // 내렸던 의존 플러그인을 올린 순서대로(내린 순서의 거꾸로) 다시 올린다.
  for (auto it = dependents.rbegin(); it != dependents.rend(); ++it)
    if (*it != name) set_enabled(*it, true, nullptr);
  return true;
}

void Plugins::stop() {
  while (!order_.empty()) down(order_.back());
}

std::vector<PluginStatus> Plugins::status() const {
  std::vector<PluginStatus> out;
  const auto cmds = kernel_.commands().list();
  for (auto& l : loaded_) {
    PluginStatus p{l->desc->name, l->desc->version ? l->desc->version : "", l->source, l->active, l->enabled,
                   l->desc->engine_api, {}, {}};
    for (uint32_t k = 0; k < l->desc->depends_count; ++k) p.depends.push_back(l->desc->depends[k]);
    for (auto& c : cmds)
      if (c.plugin == p.name) p.commands.push_back(c.name);
    out.push_back(std::move(p));
  }
  return out;
}

std::string Plugins::status_json() const {
  std::string s = "[";
  bool first = true;
  for (auto& p : status()) {
    if (!first) s += ',';
    first = false;
    auto list = [](const std::vector<std::string>& v) {
      std::string a = "[";
      for (size_t k = 0; k < v.size(); ++k) a += (k ? "," : "") + json_quote(v[k]);
      return a + "]";
    };
    s += "{\"name\":" + json_quote(p.name) + ",\"version\":" + json_quote(p.version) +
         ",\"source\":" + json_quote(p.source) + ",\"active\":" + (p.active ? "true" : "false") +
         ",\"enabled\":" + (p.enabled ? "true" : "false") + ",\"engine_api\":" + std::to_string(p.engine_api) +
         ",\"depends\":" + list(p.depends) + ",\"commands\":" + list(p.commands) + "}";
  }
  return s + "]";
}

std::string Plugins::owner_name(const void* owner) const {
  if (!owner) return {};
  for (const auto& l : loaded_)
    if (l.get() == owner && l->desc && l->desc->name) return l->desc->name;
  return {};
}

}  // namespace prism

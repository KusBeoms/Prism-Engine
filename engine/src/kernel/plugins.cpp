#include "prism/kernel/plugins.hpp"

#include <algorithm>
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
  return self(host).kernel->bus().subscribe(topic, fn, user);
}

void host_publish(void* host, uint32_t topic, const void* msg, uint32_t size) {
  self(host).kernel->bus().publish(topic, msg, size);
}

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
    if (l.active) continue;
    void* state = nullptr;
    int32_t rc = l.desc->register_plugin(&l.api, &state);
    if (rc != 0) {
      kernel_.commands().remove_plugin(l.desc->name);
      set_error(error, std::string(l.desc->name) + ": register_plugin failed with code " + std::to_string(rc));
      stop();
      return false;
    }
    l.state = state;
    l.active = true;
    order_.push_back(i);
    kernel_.log().write(PRISM_LOG_DEBUG, "prism.kernel", std::string("plugin up: ") + l.desc->name);
  }
  return true;
}

void Plugins::stop() {
  for (auto it = order_.rbegin(); it != order_.rend(); ++it) {
    Loaded& l = *loaded_[*it];
    if (!l.active) continue;
    if (l.desc->shutdown) l.desc->shutdown(l.state);
    kernel_.commands().remove_plugin(l.desc->name);
    l.state = nullptr;
    l.active = false;
  }
  order_.clear();
}

std::vector<PluginStatus> Plugins::status() const {
  std::vector<PluginStatus> out;
  for (auto& l : loaded_)
    out.push_back({l->desc->name, l->desc->version ? l->desc->version : "", l->source, l->active});
  return out;
}

std::string Plugins::status_json() const {
  std::string s = "[";
  bool first = true;
  for (auto& p : status()) {
    if (!first) s += ',';
    first = false;
    s += "{\"name\":" + json_quote(p.name) + ",\"version\":" + json_quote(p.version) +
         ",\"source\":" + json_quote(p.source) + ",\"active\":" + (p.active ? "true" : "false") + "}";
  }
  return s + "]";
}

}  // namespace prism

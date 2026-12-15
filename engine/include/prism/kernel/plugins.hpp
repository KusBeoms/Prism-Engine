// 플러그인 로더: 정적으로 묶인 플러그인과 공유 라이브러리 플러그인을 같은 방식으로 다룬다.
// 의존 순서대로 등록하고, 내릴 때는 거꾸로 내린다.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "prism/plugin_abi.h"

namespace prism {

class Kernel;

struct PluginStatus {
  std::string name;
  std::string version;
  std::string source;  // "static" 또는 라이브러리 경로
  bool active = false;
  bool enabled = true;  // 꺼 두면 start에서 건너뛴다
  uint32_t engine_api = 0;
  std::vector<std::string> depends;
  std::vector<std::string> commands;  // 지금 등록된 명령
};

class Plugins {
public:
  explicit Plugins(Kernel& kernel);
  ~Plugins();
  Plugins(const Plugins&) = delete;
  Plugins& operator=(const Plugins&) = delete;

  // 후보로 더한다. 아직 등록하지 않는다. 실패하면 이유를 error에 적고 false.
  bool add_static(PrismPluginEntryFn entry, std::string* error = nullptr);
  bool add_library(const std::string& path, std::string* error = nullptr);
  // 빌드가 만든 정적 등록 표의 플러그인을 모두 후보로 더한다.
  bool add_builtin(std::string* error = nullptr);

  // 의존 순서로 정렬해 register_plugin을 부른다.
  // 하나라도 실패하면 이미 올린 것을 거꾸로 내리고 false.
  bool start(std::string* error = nullptr);
  void stop();

  // 켜기·끄기. 끄면 그 플러그인과, 그것에 기대는 켜진 플러그인을 내린다(내린 이름을 off에 적는다).
  // 켜면 의존하는 것이 모두 켜져 있어야 한다.
  bool set_enabled(std::string_view name, bool enabled, std::string* error = nullptr,
                   std::vector<std::string>* off = nullptr);
  // 공유 라이브러리 플러그인을 내리고 파일을 다시 열어 다시 올린다. 상태는 호스트 저장 칸으로 넘긴다.
  // 정적 플러그인은 내렸다 다시 올리기만 한다.
  bool reload(std::string_view name, std::string* error = nullptr);
  bool has(std::string_view name) const;

  std::vector<PluginStatus> status() const;
  std::string status_json() const;
  // 버스 구독 owner가 어느 플러그인인가 (플러그인별 시간). 플러그인이 아니면 빈 문자열.
  std::string owner_name(const void* owner) const;

  struct Loaded;  // 내부용

private:
  bool add(const PrismPluginV1* desc, std::string source, void* library, std::string* error);
  bool up(size_t index, std::string* error);
  void down(size_t index);
  size_t find(std::string_view name) const;  // 없으면 loaded_.size()

  Kernel& kernel_;
  std::vector<std::unique_ptr<Loaded>> loaded_;
  std::vector<size_t> order_;  // 등록된 순서 (loaded_ 인덱스)
};

// 빌드가 만드는 정적 등록 표 (prism_builtin_plugins.cpp).
struct BuiltinPlugins {
  const PrismPluginEntryFn* entries;
  size_t count;
};
BuiltinPlugins builtin_plugins();

}  // namespace prism

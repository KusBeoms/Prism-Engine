// 셰이더 고쳐 보기: 빌드에 넣은 셰이더(ShaderBlob)를 작업 폴더의 <dir>/<이름>.wgsl 파일로 덮어쓰고,
// 파일이 바뀌면 다시 컴파일해서 그리개가 새 파이프라인을 만들게 한다(revision이 오른다).
// 네이티브는 naga로 WGSL → SPIR-V를 만들고(빌드와 같은 도구), 웹은 WGSL을 그대로 쓴다.
// 컴파일이 실패하면 오류(메시지·줄)를 남기고 앞의 좋은 판을 계속 쓴다. 에디터가 알림(콘솔·토스트)으로 보인다.
// GPU 장치에 기대지 않는다: 장치 검사(웹의 WGSL 검사)는 checker 콜백으로 받는다.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "prism/gpu/shader_blob.hpp"

namespace prism::editor {

struct ShaderState {
  std::string name;
  std::string status = "builtin";  // builtin(빌드에 넣은 것), ok(파일 판), error, checking(장치 검사 중)
  bool file = false;               // 덮어쓴 파일이 있는가
  std::string path;                // 덮어쓸 파일 자리 (폴더가 없으면 빈 글)
  std::string error;               // 마지막 오류 (없으면 빈 글)
  uint32_t line = 0;               // 오류 줄 (1부터, 모르면 0)
  uint32_t column = 0;
  uint64_t revision = 0;           // 쓰는 판이 바뀔 때마다 오른다
};

class ShaderLive {
public:
  // 장치 검사: 끝나면 done(ok, 메시지, 줄). 바로 불러도 되고 나중에 불러도 된다.
  using Done = std::function<void(bool ok, std::string message, uint32_t line)>;
  using Checker = std::function<void(const gpu::ShaderBlob& shader, Done done)>;

  ShaderLive() = default;
  ShaderLive(const ShaderLive&) = delete;
  ShaderLive& operator=(const ShaderLive&) = delete;

  // 빌드에 넣은 셰이더를 등록한다 (이름이 같으면 바꾼다). 덮어쓴 파일이 있으면 곧 읽는다.
  void add(const gpu::ShaderBlob& builtin);
  bool has(std::string_view name) const;
  std::vector<std::string> names() const;

  void set_dir(std::string dir);  // 덮어쓴 파일 폴더 (보통 <작업 폴더>/shaders)
  const std::string& dir() const { return dir_; }
  // naga 실행 파일. 비면 SPIR-V를 만들지 않는다(웹). 기본값은 빌드가 찾은 naga.
  void set_compiler(std::string path) { compiler_ = std::move(path); }
  const std::string& compiler() const { return compiler_; }
  static std::string default_compiler();
  void set_checker(Checker checker) { checker_ = std::move(checker); }

  // 알림 (level: info, warn, error)
  std::function<void(const std::string& level, const std::string& message)> on_event;

  // 지금 쓸 셰이더 (파일 판이 좋으면 그것, 아니면 빌드 판). 없는 이름이면 nullptr.
  const gpu::ShaderBlob* get(std::string_view name) const;
  uint64_t revision(std::string_view name) const;
  ShaderState state(std::string_view name) const;
  std::vector<ShaderState> list() const;
  bool any_error() const;

  // 파일이 바뀌었는지 보고 바뀐 것만 다시 컴파일한다 (지우면 빌드 판으로)
  void poll();
  // 바로 다시 읽는다. 실패하면 거짓과 이유.
  bool reload(std::string_view name, std::string* error = nullptr);
  // 덮어쓴 파일이 없으면 빌드 판을 복사해 만든다. 경로를 돌려준다.
  bool edit(std::string_view name, std::string* path, std::string* error);
  // 지금 쓰는 원문 (파일이 있으면 파일 내용, 아니면 빌드 판)
  std::string source(std::string_view name) const;
  std::string builtin_source(std::string_view name) const;
  // 파일에 쓰고 다시 읽는다
  bool write(std::string_view name, const std::string& text, std::string* error);
  // 덮어쓴 파일을 지우고 빌드 판으로 돌아간다
  bool revert(std::string_view name, std::string* error);
  // 그리개가 파이프라인을 만들지 못했다: 오류로 두고 앞의 좋은 판으로 돌린다 (revision이 오른다)
  void fail(std::string_view name, const std::string& message);

  // naga 오류 출력에서 메시지와 줄·칸을 뽑는다
  static void parse_naga(const std::string& log, std::string* message, uint32_t* line, uint32_t* column);

private:
  struct Version {
    std::string name;
    std::string wgsl;
    std::vector<uint32_t> spirv, spirv_rq;  // spirv_rq: 하드웨어 광선 질의 판 (있는 셰이더만)
    std::string msl, msl_rq;  // Metal이 쓰는 원문 (macOS만)
    gpu::ShaderBlob blob{};
  };
  struct Entry {
    const gpu::ShaderBlob* builtin = nullptr;
    std::vector<std::unique_ptr<Version>> versions;  // 만든 판은 지우지 않는다 (파이프라인이 가리킬 수 있다)
    const gpu::ShaderBlob* current = nullptr;        // nullptr이면 빌드 판
    const gpu::ShaderBlob* good = nullptr;           // 마지막으로 잘 된 판 (nullptr이면 빌드 판)
    std::vector<const gpu::ShaderBlob*> history;     // 그 앞의 좋은 판들 (fail이 되돌린다)
    ShaderState st;
    bool seen = false;       // 파일 상태를 한 번이라도 보았는가
    bool had_file = false;
    int64_t mtime = 0;
    uintmax_t size = 0;
    uint64_t pending = 0;    // 검사 중인 판 번호 (늦게 온 답은 버린다)
  };
  Entry* find(std::string_view name);
  const Entry* find(std::string_view name) const;
  std::string file_of(const std::string& name) const;
  bool load(Entry& e, std::string* error);
  void accept(Entry& e, Version* v);
  void reject(Entry& e, const std::string& message, uint32_t line, uint32_t column);
  void emit(const std::string& level, const std::string& message);

  std::map<std::string, Entry, std::less<>> entries_;
  std::string dir_;
  std::string compiler_ = default_compiler();
  Checker checker_;
  uint64_t seq_ = 0;
};

}  // namespace prism::editor

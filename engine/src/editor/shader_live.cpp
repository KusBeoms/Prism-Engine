#include "prism/editor/shader_live.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace prism::editor {

namespace fs = std::filesystem;

namespace {

bool read_file(const std::string& path, std::string* out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::stringstream ss;
  ss << in.rdbuf();
  *out = ss.str();
  return true;
}

bool write_file(const std::string& path, std::string_view text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(text.data(), std::streamsize(text.size()));
  return bool(out);
}

// 하드웨어 광선 질의 판의 원문 (cmake/RayQueryShader.cmake와 같은 일). 표시가 없으면 빈 글
std::string ray_query_wgsl(const std::string& src, const char* inc) {
  const size_t a = src.find("// ── rt sw begin"), b = src.find("// ── rt sw end");
  if (a == std::string::npos || b == std::string::npos || b < a) return {};
  return "enable wgpu_ray_query;\n@group(0) @binding(18) var rt_accel: acceleration_structure;\n" + src.substr(0, a) + inc +
         "  " + src.substr(b);
}

std::string trim(std::string s) {
  const size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  const size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

std::string quote(const std::string& s) { return "\"" + s + "\""; }

std::string where(const ShaderState& st) {
  if (!st.line) return "";
  return " (" + std::to_string(st.line) + "줄" + (st.column ? " " + std::to_string(st.column) + "칸" : "") + ")";
}

}  // namespace

std::string ShaderLive::default_compiler() {
#if defined(__EMSCRIPTEN__)
  return {};
#else
  if (const char* env = std::getenv("PRISM_NAGA"); env && *env) return env;
#if defined(PRISM_NAGA_PATH)
  if (std::string p = PRISM_NAGA_PATH; !p.empty() && fs::exists(p)) return p;
#endif
  return "naga";
#endif
}

void ShaderLive::add(const gpu::ShaderBlob& builtin) {
  Entry& e = entries_[builtin.name];
  e.builtin = &builtin;
  e.st.name = builtin.name;
  e.st.path = file_of(builtin.name);
  e.seen = false;
}

bool ShaderLive::has(std::string_view name) const { return find(name) != nullptr; }

std::vector<std::string> ShaderLive::names() const {
  std::vector<std::string> out;
  for (auto& [n, e] : entries_) out.push_back(n);
  return out;
}

void ShaderLive::set_dir(std::string dir) {
  dir_ = std::move(dir);
  for (auto& [n, e] : entries_) {
    e.st.path = file_of(n);
    e.seen = false;
  }
}

std::string ShaderLive::file_of(const std::string& name) const {
  if (dir_.empty()) return {};
  return (fs::path(dir_) / (name + ".wgsl")).string();
}

ShaderLive::Entry* ShaderLive::find(std::string_view name) {
  auto it = entries_.find(name);
  return it == entries_.end() ? nullptr : &it->second;
}

const ShaderLive::Entry* ShaderLive::find(std::string_view name) const {
  auto it = entries_.find(name);
  return it == entries_.end() ? nullptr : &it->second;
}

const gpu::ShaderBlob* ShaderLive::get(std::string_view name) const {
  const Entry* e = find(name);
  if (!e) return nullptr;
  return e->current ? e->current : e->builtin;
}

uint64_t ShaderLive::revision(std::string_view name) const {
  const Entry* e = find(name);
  return e ? e->st.revision : 0;
}

ShaderState ShaderLive::state(std::string_view name) const {
  const Entry* e = find(name);
  return e ? e->st : ShaderState{};
}

std::vector<ShaderState> ShaderLive::list() const {
  std::vector<ShaderState> out;
  for (auto& [n, e] : entries_) out.push_back(e.st);
  return out;
}

bool ShaderLive::any_error() const {
  for (auto& [n, e] : entries_)
    if (e.st.status == "error") return true;
  return false;
}

void ShaderLive::emit(const std::string& level, const std::string& message) {
  if (on_event) on_event(level, message);
}

void ShaderLive::parse_naga(const std::string& log, std::string* message, uint32_t* line, uint32_t* column) {
  std::string msg, first;
  uint32_t ln = 0, col = 0;
  std::istringstream in(log);
  std::string s;
  while (std::getline(in, s)) {
    const std::string t = trim(s);
    if (t.empty()) continue;
    if (first.empty()) first = t;
    if (msg.empty() && t.rfind("error:", 0) == 0) msg = trim(t.substr(6));
    // "┌─ 파일:줄:칸" (UTF-8 상자 글자)
    const size_t box = t.find("\xE2\x94\x8C\xE2\x94\x80");
    if (!ln && box != std::string::npos) {
      const std::string loc = trim(t.substr(box + 6));
      const size_t c2 = loc.rfind(':');
      const size_t c1 = c2 == std::string::npos || c2 == 0 ? std::string::npos : loc.rfind(':', c2 - 1);
      if (c1 != std::string::npos) {
        ln = uint32_t(std::strtoul(loc.substr(c1 + 1, c2 - c1 - 1).c_str(), nullptr, 10));
        col = uint32_t(std::strtoul(loc.substr(c2 + 1).c_str(), nullptr, 10));
      }
    }
  }
  if (message) *message = msg.empty() ? (first.empty() ? "알 수 없는 오류" : first) : msg;
  if (line) *line = ln;
  if (column) *column = col;
}

void ShaderLive::accept(Entry& e, Version* v) {
  e.history.push_back(e.good);
  if (e.history.size() > 32) e.history.erase(e.history.begin());
  e.current = v ? &v->blob : nullptr;
  e.good = e.current;
  e.st.status = v ? "ok" : "builtin";
  e.st.error.clear();
  e.st.line = e.st.column = 0;
  ++e.st.revision;
}

void ShaderLive::reject(Entry& e, const std::string& message, uint32_t line, uint32_t column) {
  e.st.status = "error";
  e.st.error = message;
  e.st.line = line;
  e.st.column = column;
  // 앞의 좋은 판을 계속 쓴다
  if (e.current != e.good) {
    e.current = e.good;
    ++e.st.revision;
  }
  emit("error", "셰이더 " + e.st.name + " 오류" + where(e.st) + ": " + message);
}

bool ShaderLive::load(Entry& e, std::string* error) {
  const std::string path = file_of(e.st.name);
  std::error_code ec;
  const bool exists = !path.empty() && fs::is_regular_file(path, ec);
  e.st.file = exists;
  if (!exists) {
    // 파일을 지웠다: 빌드 판으로
    const bool was = e.current != nullptr || e.st.status == "error";
    e.pending = ++seq_;
    accept(e, nullptr);
    if (was) emit("info", "셰이더 " + e.st.name + "을(를) 빌드에 넣은 판으로 되돌림");
    return true;
  }
  auto v = std::make_unique<Version>();
  v->name = e.st.name;
  if (!read_file(path, &v->wgsl)) {
    const std::string why = "파일을 읽지 못함: " + path;
    if (error) *error = why;
    reject(e, why, 0, 0);
    return false;
  }
  if (!compiler_.empty()) {
    // naga로 SPIR-V를 만든다 (빌드와 같은 도구). 출력은 같은 폴더의 .build에.
    const fs::path build = fs::path(dir_) / ".build";
    fs::create_directories(build, ec);
    const std::string spv = (build / (e.st.name + ".spv")).string();
    const std::string log = (build / (e.st.name + ".log")).string();
    fs::remove(spv, ec);
    std::string cmd = quote(compiler_) + " " + quote(path) + " " + quote(spv) + " > " + quote(log) + " 2>&1";
#if defined(_WIN32)
    cmd = "\"" + cmd + "\"";  // cmd.exe는 따옴표로 시작하는 줄을 한 번 더 감싸야 한다
#endif
    const int rc = std::system(cmd.c_str());
    std::string out;
    read_file(log, &out);
    std::string bytes;
    if (rc != 0 || !read_file(spv, &bytes) || bytes.size() < 20 || bytes.size() % 4 != 0) {
      std::string msg;
      uint32_t ln = 0, col = 0;
      if (out.empty()) msg = "셰이더 컴파일러(naga)를 실행하지 못함: " + compiler_;
      else parse_naga(out, &msg, &ln, &col);
      if (error) *error = msg;
      e.pending = ++seq_;
      reject(e, msg, ln, col);
      return false;
    }
    v->spirv.resize(bytes.size() / 4);
    std::memcpy(v->spirv.data(), bytes.data(), bytes.size());
    if (v->spirv[0] != 0x07230203u) {
      const std::string msg = "SPIR-V가 아님";
      if (error) *error = msg;
      e.pending = ++seq_;
      reject(e, msg, 0, 0);
      return false;
    }
  }
  // Metal이 쓰는 MSL도 같은 naga로 만든다. 빌드에 MSL을 넣은 판(macOS)에서만
  const auto to_msl = [&](const std::string& in, const char* suffix, std::string* out) {
    const std::string file = (fs::path(dir_) / ".build" / (e.st.name + suffix)).string();
    fs::remove(file, ec);
    const std::string cmd = quote(compiler_) + " --metal-version 2.4 " + quote(in) + " " + quote(file) + " > " + quote(file + ".log") + " 2>&1";
    if (std::system(cmd.c_str()) == 0 && read_file(file, out) && !out->empty()) return true;
    out->clear();
    return false;
  };
  if (!compiler_.empty() && e.builtin && e.builtin->msl && !to_msl(path, ".metal", &v->msl))
    emit("warn", "셰이더 " + e.st.name + "의 Metal 판을 만들지 못했다 (Vulkan에서만 돈다)");
  if (!compiler_.empty() && e.builtin && e.builtin->rq_inc) {
    // 하드웨어 광선 질의 판도 같이. 못 만들면 이 셰이더는 소프트웨어로 돈다 (그림은 같다)
    const fs::path build = fs::path(dir_) / ".build";
    const std::string in = (build / (e.st.name + ".rq.wgsl")).string(), spv = (build / (e.st.name + ".rq.spv")).string();
    const std::string log = (build / (e.st.name + ".rq.log")).string();
    fs::remove(spv, ec);
    const std::string text = ray_query_wgsl(v->wgsl, e.builtin->rq_inc);
    std::string cmd = quote(compiler_) + " " + quote(in) + " " + quote(spv) + " > " + quote(log) + " 2>&1";
#if defined(_WIN32)
    cmd = "\"" + cmd + "\"";
#endif
    std::string bytes;
    if (!text.empty() && write_file(in, text) && std::system(cmd.c_str()) == 0 && read_file(spv, &bytes) &&
        bytes.size() >= 20 && bytes.size() % 4 == 0) {
      v->spirv_rq.resize(bytes.size() / 4);
      std::memcpy(v->spirv_rq.data(), bytes.data(), bytes.size());
      if (e.builtin->msl_rq) to_msl(in, ".rq.metal", &v->msl_rq);
    } else {
      emit("warn", "셰이더 " + e.st.name + "의 하드웨어 광선 판을 만들지 못해 소프트웨어로 추적한다");
    }
  }
  v->blob.name = v->name.c_str();
  v->blob.wgsl = v->wgsl.c_str();
  v->blob.wgsl_size = v->wgsl.size();
  v->blob.spirv = v->spirv.empty() ? nullptr : v->spirv.data();
  v->blob.spirv_words = v->spirv.size();
  v->blob.spirv_rq = v->spirv_rq.empty() ? nullptr : v->spirv_rq.data();
  v->blob.spirv_rq_words = v->spirv_rq.size();
  v->blob.msl = v->msl.empty() ? nullptr : v->msl.c_str();
  v->blob.msl_rq = v->msl_rq.empty() ? nullptr : v->msl_rq.c_str();
  Version* ver = v.get();
  e.versions.push_back(std::move(v));
  const uint64_t id = e.pending = ++seq_;
  if (!checker_) {
    accept(e, ver);
    emit("info", "셰이더 " + e.st.name + " 다시 불러옴");
    return true;
  }
  e.st.status = "checking";
  const std::string name = e.st.name;
  // 검사가 바로 끝나면 그 답을 돌려준다 (나중에 끝나면 상태만 바뀐다)
  auto sync = std::make_shared<std::pair<bool, std::string>>(true, std::string());
  checker_(ver->blob, [this, name, id, ver, sync](bool ok, std::string message, uint32_t line) {
    Entry* en = find(name);
    if (!en || en->pending != id) return;  // 그 뒤에 다시 읽었다
    if (ok) {
      accept(*en, ver);
      emit("info", "셰이더 " + name + " 다시 불러옴");
    } else {
      sync->first = false;
      sync->second = message;
      reject(*en, message, line, 0);
    }
  });
  if (!sync->first && error) *error = sync->second;
  return sync->first;
}

void ShaderLive::poll() {
  for (auto& [n, e] : entries_) {
    const std::string path = file_of(n);
    std::error_code ec;
    const bool exists = !path.empty() && fs::is_regular_file(path, ec);
    int64_t mt = 0;
    uintmax_t sz = 0;
    if (exists) {
      mt = int64_t(fs::last_write_time(path, ec).time_since_epoch().count());
      sz = fs::file_size(path, ec);
    }
    if (e.seen && exists == e.had_file && mt == e.mtime && sz == e.size) continue;
    const bool first = !e.seen;
    e.seen = true;
    e.had_file = exists;
    e.mtime = mt;
    e.size = sz;
    if (first && !exists) continue;  // 처음 보았는데 파일이 없으면 빌드 판 그대로
    load(e, nullptr);
  }
}

bool ShaderLive::reload(std::string_view name, std::string* error) {
  Entry* e = find(name);
  if (!e) {
    if (error) *error = "없는 셰이더: " + std::string(name);
    return false;
  }
  const std::string path = file_of(e->st.name);
  std::error_code ec;
  e->seen = true;
  e->had_file = !path.empty() && fs::is_regular_file(path, ec);
  if (e->had_file) {
    e->mtime = int64_t(fs::last_write_time(path, ec).time_since_epoch().count());
    e->size = fs::file_size(path, ec);
  }
  return load(*e, error);
}

bool ShaderLive::edit(std::string_view name, std::string* path, std::string* error) {
  Entry* e = find(name);
  if (!e) {
    if (error) *error = "없는 셰이더: " + std::string(name);
    return false;
  }
  if (dir_.empty()) {
    if (error) *error = "작업 폴더가 없어 셰이더 파일을 둘 곳이 없음";
    return false;
  }
  const std::string p = file_of(e->st.name);
  std::error_code ec;
  if (!fs::is_regular_file(p, ec)) {
    fs::create_directories(dir_, ec);
    if (!write_file(p, e->builtin->wgsl_text())) {
      if (error) *error = "파일을 쓰지 못함: " + p;
      return false;
    }
  }
  e->st.file = true;
  if (path) *path = p;
  return true;
}

std::string ShaderLive::builtin_source(std::string_view name) const {
  const Entry* e = find(name);
  return e && e->builtin ? std::string(e->builtin->wgsl_text()) : std::string();
}

std::string ShaderLive::source(std::string_view name) const {
  const Entry* e = find(name);
  if (!e) return {};
  std::string text;
  const std::string p = file_of(e->st.name);
  if (!p.empty() && read_file(p, &text)) return text;
  return builtin_source(name);
}

bool ShaderLive::write(std::string_view name, const std::string& text, std::string* error) {
  std::string path;
  if (!edit(name, &path, error)) return false;
  if (!write_file(path, text)) {
    if (error) *error = "파일을 쓰지 못함: " + path;
    return false;
  }
  return reload(name, error);
}

bool ShaderLive::revert(std::string_view name, std::string* error) {
  Entry* e = find(name);
  if (!e) {
    if (error) *error = "없는 셰이더: " + std::string(name);
    return false;
  }
  const std::string p = file_of(e->st.name);
  std::error_code ec;
  if (!p.empty()) fs::remove(p, ec);
  return reload(name, error);
}

void ShaderLive::fail(std::string_view name, const std::string& message) {
  Entry* e = find(name);
  if (!e) return;
  e->pending = ++seq_;
  // 지금 판이 장치에서 안 된다: 그 앞의 좋은 판으로
  if (e->current && !e->history.empty()) {
    e->good = e->history.back();
    e->history.pop_back();
  } else {
    e->good = nullptr;
  }
  reject(*e, message, 0, 0);
}

}  // namespace prism::editor

// 온라인 재질 라이브러리: 목록 읽기와 파일 내려받기 (texlib.hpp 설명 참고).
#include "prism/editor/texlib.hpp"

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>

#include "prism/editor/scene.hpp"

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#include <emscripten/fetch.h>
#else
#include <condition_variable>
#include <deque>
#include <thread>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif
#endif

namespace prism::editor {
namespace fs = std::filesystem;

namespace {

fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

bool safe_char(char c, bool slash) {
  const auto u = static_cast<unsigned char>(c);
  return std::isalnum(u) || c == '_' || c == '-' || c == '.' || (slash && c == '/');
}

std::string first(const Json& textures, std::string_view key) {
  const Json& a = textures[key];
  if (a.is_arr() && a.size() && a[0].is_str()) return a[0].as_str();
  return {};
}

}  // namespace

bool texlib_safe_path(std::string_view p) {
  if (p.empty() || p.size() > 300 || p.front() == '/') return false;
  size_t start = 0;
  while (start <= p.size()) {
    const size_t end = std::min(p.find('/', start), p.size());
    const std::string_view part = p.substr(start, end - start);
    if (part.empty() || part == "." || part == "..") return false;
    for (char c : part)
      if (!safe_char(c, false)) return false;
    start = end + 1;
  }
  return true;
}

bool texlib_safe_id(std::string_view id) {
  return texlib_safe_path(id) && id.find('/') == std::string_view::npos && id.size() <= 120;
}

bool texlib_base_ok(std::string_view b) {
  if (b.empty() || b.back() != '/' || b.size() > 500) return false;
  if (!(b.starts_with("https://") || b.starts_with("file://"))) return false;
  for (char c : b)
    if (static_cast<unsigned char>(c) < 0x21 || c == '"' || c == '\'' || c == '\\' || c == '`') return false;
  return true;
}

std::vector<TexlibEntry> texlib_parse_index(std::string_view text, int* skipped) {
  std::vector<TexlibEntry> out;
  int bad = 0;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(start, end - start);
    start = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
    if (line.empty()) continue;
    if (!Json::valid(line)) {
      ++bad;
      continue;
    }
    const Json j = Json::parse(line);
    TexlibEntry e;
    e.id = j.str("id");
    if (!j.is_obj() || !texlib_safe_id(e.id)) {
      ++bad;
      continue;
    }
    e.name = j.str("name", e.id);
    e.category = j.str("category");
    e.source = j.str("source");
    if (const Json& tags = j["tags"]; tags.is_arr())
      for (const Json& t : tags.arr())
        if (t.is_str()) e.tags.push_back(t.as_str());
    const Json& tx = j["textures"];
    e.base = first(tx, "baseColor");
    e.normal = first(tx, "normalOpenGL");
    e.arm = first(tx, "packedARM");
    e.roughness = first(tx, "roughness");
    e.ao = first(tx, "ambientOcclusion");
    e.height = first(tx, "height");
    bool ok = !e.base.empty();
    for (std::string* p : {&e.base, &e.normal, &e.arm, &e.roughness, &e.ao, &e.height})
      if (!p->empty() && !texlib_safe_path(*p)) ok = false;
    if (!ok) {
      ++bad;
      continue;
    }
    out.push_back(std::move(e));
  }
  if (skipped) *skipped = bad;
  return out;
}

std::map<std::string, uint64_t, std::less<>> texlib_parse_sizes(std::string_view manifest) {
  std::map<std::string, uint64_t, std::less<>> out;
  if (!Json::valid(manifest)) return out;
  const Json j = Json::parse(manifest);
  if (!j["materials"].is_arr()) return out;
  for (const Json& m : j["materials"].arr()) {
    const std::string id = m.str("id");
    if (!texlib_safe_id(id) || !m["files"].is_arr()) continue;
    for (const Json& f : m["files"].arr()) {
      const std::string name = f.str("filename");
      const double size = f.num("size", -1);
      if (texlib_safe_path(name) && size >= 0 && size < 1e12) out[id + "/" + name] = uint64_t(size);
    }
  }
  return out;
}

// ---------------- 내려받기 ----------------

struct Downloader::State {
  mutable std::mutex mu;
  std::vector<Done> done;
  size_t pending = 0;
  uint64_t next = 1;
#if !defined(__EMSCRIPTEN__)
  struct Job {
    uint64_t ticket;
    std::string url, dest;
  };
  std::deque<Job> jobs;
  std::condition_variable cv;
  int workers = 0, idle = 0;
#endif
  void finish(Done d) {
    std::lock_guard lock(mu);
    done.push_back(std::move(d));
    if (pending) --pending;
  }
};

#if defined(__EMSCRIPTEN__)

namespace {
struct FetchCtx {
  std::shared_ptr<Downloader::State> state;
  uint64_t ticket;
  std::string dest;
};

void fetch_done(emscripten_fetch_t* f) {
  auto* ctx = static_cast<FetchCtx*>(f->userData);
  Downloader::Done d;
  d.ticket = ctx->ticket;
  d.dest = ctx->dest;
  if (f->status >= 200 && f->status < 300) {
    std::error_code ec;
    fs::create_directories(u8(ctx->dest).parent_path(), ec);
    std::ofstream out(u8(ctx->dest), std::ios::binary);
    out.write(f->data, std::streamsize(f->numBytes));
    d.ok = bool(out);
    if (!d.ok) d.error = "캐시에 쓰지 못함";
  } else {
    d.error = f->status ? "HTTP " + std::to_string(f->status) : "서버에 닿지 못함 (인터넷 연결 확인)";
  }
  ctx->state->finish(std::move(d));
  delete ctx;
  emscripten_fetch_close(f);
}
}  // namespace

Downloader::Downloader() : state_(std::make_shared<State>()) {}
Downloader::~Downloader() = default;
// 브라우저에서만 받는다 (node로 도는 테스트에는 XMLHttpRequest가 없다).
// 글을 JS로 실행(eval)하지 않는다: Electron 에디터의 보안 정책(CSP)이 막아 엔진이 멈춘다.
EM_JS(int, prism_has_xhr, (), { return typeof XMLHttpRequest !== 'undefined' ? 1 : 0; });
bool Downloader::available() {
  static const bool ok = prism_has_xhr() != 0;
  return ok;
}

uint64_t Downloader::start(const std::string& url, const std::string& dest) {
  uint64_t ticket;
  {
    std::lock_guard lock(state_->mu);
    ticket = state_->next++;
    ++state_->pending;
  }
  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  std::snprintf(attr.requestMethod, sizeof(attr.requestMethod), "GET");
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
  attr.userData = new FetchCtx{state_, ticket, dest};
  attr.onsuccess = fetch_done;
  attr.onerror = fetch_done;
  emscripten_fetch(&attr, url.c_str());
  return ticket;
}

#else

namespace {

// 프로그램을 셸 없이 부르고 끝날 때까지 기다린다. 표준 출력·오류는 버린다. 종료 코드 (못 부르면 -1).
int run_quiet(const std::vector<std::string>& argv) {
#if defined(_WIN32)
  std::wstring cmd;
  for (const std::string& a : argv) {
    if (!cmd.empty()) cmd += L' ';
    cmd += L'"' + u8(a).wstring() + L'"';  // 인자는 따옴표·역슬래시 끝이 없다 (texlib_safe_*, 경로)
  }
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return -1;
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return int(code);
#else
  std::vector<char*> args;
  for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
  pid_t pid = 0;
  const int rc = posix_spawnp(&pid, args[0], &fa, nullptr, args.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  if (rc != 0) return -1;
  int status = 0;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR) return -1;
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

std::string curl_error(int rc) {
  switch (rc) {
    case -1: return "curl 프로그램을 부르지 못함";
    case 6: return "주소를 찾지 못함 (인터넷 연결 확인)";
    case 7: return "서버에 닿지 못함";
    case 22: return "서버에 그 파일이 없음 (HTTP 오류)";
    case 28: return "시간 초과";
    case 37: return "파일을 읽지 못함";
    default: return "내려받기 실패 (curl " + std::to_string(rc) + ")";
  }
}

void worker_loop(std::shared_ptr<Downloader::State> s) {
  for (;;) {
    Downloader::State::Job job;
    {
      std::unique_lock lock(s->mu);
      // 일이 없으면 잠깐 기다렸다가 끝낸다 (다음 start가 새 일꾼을 띄운다)
      ++s->idle;
      const bool more = s->cv.wait_for(lock, std::chrono::seconds(5), [&] { return !s->jobs.empty(); });
      --s->idle;
      if (!more) {
        --s->workers;
        return;
      }
      job = std::move(s->jobs.front());
      s->jobs.pop_front();
    }
    Downloader::Done d;
    d.ticket = job.ticket;
    d.dest = job.dest;
    std::error_code ec;
    const fs::path dest = u8(job.dest);
    fs::create_directories(dest.parent_path(), ec);
    fs::path tmp = dest;
    tmp += "." + std::to_string(job.ticket) + ".part";  // 같은 파일을 두 일꾼이 받아도 섞이지 않게
    const std::string tmp_s = std::string(reinterpret_cast<const char*>(tmp.u8string().c_str()));
    const int rc = run_quiet({"curl", "-fsSL", "--retry", "2", "--connect-timeout", "20", "--max-time", "600", "-o",
                              tmp_s, job.url});
    if (rc == 0) {
      fs::rename(tmp, dest, ec);
      d.ok = !ec;
      if (ec) d.error = "캐시에 옮기지 못함: " + ec.message();
    } else {
      fs::remove(tmp, ec);
      d.error = curl_error(rc);
    }
    s->finish(std::move(d));
  }
}

}  // namespace

Downloader::Downloader() : state_(std::make_shared<State>()) {}
// 일꾼은 State를 함께 쥐고 떨어져 돈다: 내려받는 중에 닫아도 기다리지 않는다.
Downloader::~Downloader() = default;

bool Downloader::available() {
  static const bool ok = run_quiet({"curl", "--version"}) == 0;
  return ok;
}

uint64_t Downloader::start(const std::string& url, const std::string& dest) {
  std::lock_guard lock(state_->mu);
  const uint64_t ticket = state_->next++;
  ++state_->pending;
  state_->jobs.push_back({ticket, url, dest});
  // 작은 미리보기 수십 장을 하나씩 받으면 오래 걸린다: 넷까지 함께
  if (state_->workers < 4 && size_t(state_->idle) < state_->jobs.size()) {
    ++state_->workers;
    std::thread(worker_loop, state_).detach();
  }
  state_->cv.notify_one();
  return ticket;
}

#endif

std::vector<Downloader::Done> Downloader::poll() {
  std::lock_guard lock(state_->mu);
  std::vector<Done> out;
  out.swap(state_->done);
  return out;
}

size_t Downloader::pending() const {
  std::lock_guard lock(state_->mu);
  return state_->pending;
}

}  // namespace prism::editor

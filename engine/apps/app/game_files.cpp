#include "game_files.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "prism/city/json.hpp"

namespace prism::app {

namespace fs = std::filesystem;
using city::Json;

namespace {

fs::path utf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

fs::path env(const char* name) {
#if defined(_WIN32)
  const std::wstring key(name, name + std::char_traits<char>::length(name));
  const wchar_t* v = _wgetenv(key.c_str());  // 사용자 이름이 한글이어도 읽는다
#else
  const char* v = std::getenv(name);
#endif
  return v && *v ? fs::path(v) : fs::path();
}

// 폴더 이름으로 쓰므로 영문자·숫자·점·-만 (game.settings가 받는 앱 id와 같다)
bool safe_id(const std::string& s) {
  return !s.empty() && s.size() <= 100 && s[0] != '.' && s.back() != '.' && std::all_of(s.begin(), s.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
  });
}

}  // namespace

fs::path find_game(const fs::path& base) {
  std::error_code ec;
  // 맥 앱 묶음에서 SDL_GetBasePath는 Contents/Resources/를 준다
  for (const fs::path& p : {base / "game", base / ".." / "Resources" / "game"})
    if (fs::is_regular_file(p / "game.json", ec)) return p.lexically_normal();
  return {};
}

bool load_game(const fs::path& where, Game* out, std::string* why) {
  std::error_code ec;
  if (where.extension() == ".prism") {
    if (!fs::is_regular_file(where, ec)) return *why = "프로젝트 파일이 없음", false;
    out->project = where;
    const std::u8string stem = where.stem().u8string();
    out->name.assign(stem.begin(), stem.end());
    return true;
  }
  std::ifstream in(where / "game.json", std::ios::binary);
  std::ostringstream text;
  text << in.rdbuf();
  if (!in || !Json::valid(text.str())) return *why = "game.json을 읽을 수 없음", false;
  const Json j = Json::parse(text.str());
  if (!j.is_obj() || j.num("format", 0) != 1) return *why = "game.json의 형식을 모름", false;
  Game g;
  g.name = j.str("name", g.name);
  g.id = j.str("id", g.id);
  g.version = j.str("version", g.version);
  g.scene = j.str("scene");
  g.mode = j.str("mode");
  g.width = std::clamp(int(j.num("width", g.width)), 320, 7680);
  g.height = std::clamp(int(j.num("height", g.height)), 320, 7680);
  g.fullscreen = j.flag("fullscreen", false);
  if (!safe_id(g.id)) return *why = "game.json의 앱 id가 틀림", false;
  g.project = where / "game.prism";
  if (!fs::is_regular_file(g.project, ec)) return *why = "game.prism이 없음", false;
  *out = std::move(g);
  return true;
}

fs::path save_dir(const std::string& id) {
  if (!safe_id(id)) return {};
  if (const fs::path home = env("PRISM_GAME_HOME"); !home.empty()) return home / utf8(id);
#if defined(_WIN32)
  const fs::path base = env("LOCALAPPDATA");
#elif defined(__APPLE__)
  const fs::path home = env("HOME");
  const fs::path base = home.empty() ? home : home / "Library" / "Application Support";
#else
  fs::path base = env("XDG_DATA_HOME");
  if (const fs::path home = env("HOME"); base.empty() && !home.empty()) base = home / ".local" / "share";
#endif
  return base.empty() ? base : base / utf8(id);
}

}  // namespace prism::app

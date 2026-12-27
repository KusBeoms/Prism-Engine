// 게임 저장. 규칙은 prism/editor/game_save.hpp 머리말에 있다.
#include "prism/editor/game_save.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "prism/city/json.hpp"

namespace prism::editor {
namespace {
namespace fs = std::filesystem;

fs::path path_of(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

bool load(const fs::path& p, std::string* out) {
  std::error_code ec;
  const auto size = fs::file_size(p, ec);
  if (ec || size > GameSaves::kMaxBytes) return false;
  std::ifstream in(p, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  *out = ss.str();
  return in.good() && city::Json::valid(*out) && city::Json::parse(*out).is_obj();  // 반만 쓴 파일은 없는 것으로 친다
}
}  // namespace

bool GameSaves::good_slot(std::string_view s) {
  return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

void GameSaves::set_dir(std::string dir) {
  if (dir == dir_) return;
  dir_ = std::move(dir);
  memory_.clear();
}

std::vector<std::string> GameSaves::slots() const {
  std::set<std::string> names;
  for (const auto& [n, t] : memory_) names.insert(n);
  if (!dir_.empty()) {
    std::error_code ec;
    for (auto it = fs::directory_iterator(path_of(dir_), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
      const std::u8string u = it->path().filename().u8string();
      std::string n(u.begin(), u.end());
      // 바꿔 넣는 사이에 꺼지면 .bak만 남는다. 비운 칸은 .gone으로 가려낸다
      if (n.ends_with(".json.bak")) n.resize(n.size() - 9);
      else if (n.ends_with(".json")) n.resize(n.size() - 5);
      else continue;
      std::string text;
      if (n.starts_with("save-") && good_slot(n.substr(5)) && read(n.substr(5), &text)) names.insert(n.substr(5));
    }
  }
  return {names.begin(), names.end()};
}

bool GameSaves::read(std::string_view slot, std::string* out) const {
  if (!good_slot(slot)) return false;
  if (dir_.empty()) {
    const auto it = memory_.find(slot);
    if (it == memory_.end()) return false;
    *out = it->second;
    return true;
  }
  // "save-"를 앞에 두면 윈도우의 예약된 이름(con, nul)과 겹치지 않는다
  const fs::path p = path_of(dir_) / ("save-" + std::string(slot) + ".json");
  if (load(p, out)) return true;
  fs::path bak = p;
  bak += ".bak";
  return load(bak, out);
}

bool GameSaves::write(std::string_view slot, const std::string& text, std::string* why) {
  if (!good_slot(slot)) return *why = "칸 이름은 소문자·숫자·- 1~40자: " + std::string(slot), false;
  if (text.size() > kMaxBytes) return *why = "저장이 너무 큼 (4 MB까지)", false;
  std::string old;
  const bool had = read(slot, &old);
  if (!text.empty() && !had && slots().size() >= kMaxSlots) return *why = "저장 칸은 100개까지", false;
  if (dir_.empty()) {
    if (text.empty()) memory_.erase(std::string(slot));
    else memory_[std::string(slot)] = text;
    return true;
  }
  if (text.empty() && !had) return true;
  const fs::path p = path_of(dir_) / ("save-" + std::string(slot) + ".json");
  fs::path tmp = p, bak = p, gone = p;
  tmp += ".tmp";
  bak += ".bak";
  gone += ".gone";
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  if (text.empty()) {  // 비우기: 마지막 저장은 .gone으로 남는다
    std::string now;
    const bool good = load(p, &now);
    fs::rename(good ? p : bak, gone, ec);
    if (ec) return *why = "칸을 비우지 못함", false;
    fs::remove(good ? bak : p, ec);
    return true;
  }
  {
    std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
    if (o) o.write(text.data(), std::streamsize(text.size()));
    o.close();
    if (!o) return *why = "저장 파일을 쓰지 못함 (디스크가 찼거나 쓸 수 없는 폴더)", false;
  }
  std::string now;
  if (load(p, &now)) fs::rename(p, bak, ec);  // 깨진 파일로 성한 .bak을 덮지 않는다
  ec.clear();
  fs::rename(tmp, p, ec);
  if (ec) return *why = "저장 파일을 바꿔 넣지 못함: " + ec.message(), false;
  return true;
}

}  // namespace prism::editor

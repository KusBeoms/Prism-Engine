// 게임 저장: 칸(slot)마다 JSON 파일 하나. 스크립트의 save.*와 game.save.* 명령이 같이 쓴다.
//
// 자리는 엔진이 정한다: <작업 폴더>/saves/<게임>/<칸>.json. 스크립트는 칸 이름만 안다.
// 쓸 때는 옆에 다 쓴 뒤 바꿔 넣고 앞의 것을 .bak으로 남긴다. 쓰다 꺼지거나 파일이 깨지면 앞의 것을 읽는다.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace prism::editor {

class GameSaves {
public:
  static constexpr size_t kMaxBytes = 4u << 20;  // 칸 하나
  static constexpr size_t kMaxSlots = 100;
  static bool good_slot(std::string_view slot);  // 영문 소문자·숫자·-, 1~40자

  // 비면 메모리에만 둔다 (작업 폴더가 없는 검사, 저장 안 한 엔진)
  void set_dir(std::string dir);
  const std::string& dir() const { return dir_; }

  std::vector<std::string> slots() const;                   // 이름 차례
  bool read(std::string_view slot, std::string* out) const;  // 없으면 false
  // text가 비면 칸을 비운다. 지우지 않고 .bak으로 옮긴다
  bool write(std::string_view slot, const std::string& text, std::string* why);

private:
  std::string dir_;
  std::map<std::string, std::string, std::less<>> memory_;
};

}  // namespace prism::editor

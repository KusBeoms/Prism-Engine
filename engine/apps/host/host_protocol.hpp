// prism_editor_host의 말 (에디터 재구성 계획서 4단계). Electron 에디터(main 프로세스)가 이 프로그램을 띄우고
// 한 줄에 JSON 하나씩 묻고 답한다. GPU와 상관없는 부분이라 테스트는 가짜 그리개로 돈다.
//
//   {"id":1,"call":"scene.create","args":{...},"origin":"editor"} → {"id":1,"reply":{"ok":true,"result":...}}
//   {"id":2,"list":true}                                          → {"id":2,"reply":[명령 목록]}  (prism_command_list와 같은 꼴)
//   {"id":3,"changes":true}                                       → {"id":3,"reply":{변경 묶음} | null}
//   {"id":4,"frame":{"width":W,"height":H,"ratio":R,"dt":S},"input":[사건…]}
//        → 그 크기로 한 프레임을 그려 그림 파일(--frames)에 쓰고 {"id":4,"reply":{"ok":true,"seq":N,"width":PW,"height":PH}}
//   {"id":5,"quit":true}                                          → {"id":5,"reply":{"ok":true}} 뒤 끝낸다
//
// 그림 파일: 16바이트 머리("PRFM", 차례 번호, 가로, 세로: 작은 끝 u32) 뒤에 RGBA8 픽셀(위 줄부터).
// 방식 B(복사): 호스트가 파일에 쓰고, main이 답을 받은 뒤 읽는다. 묻고 답하기가 한 번에 하나라 겹치지 않는다.
//
// 입력 사건(3D 뷰 캔버스에서 받은 것): {"t":"move","x","y"}, {"t":"button","b":0|1|2,"down"}, {"t":"wheel","dx","dy"},
//   {"t":"key","code":"KeyW","down","ctrl","shift","alt","meta"}, {"t":"text","s":"가"}, {"t":"focus","on"}
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "prism/city/json.hpp"

namespace prism::host {

using Json = city::Json;

// 그리개: 진짜는 Vulkan(main.cpp), 테스트는 가짜
struct Renderer {
  virtual ~Renderer() = default;
  // 입력 사건을 다음 프레임에 넣는다
  virtual void input(const Json& event) = 0;
  // 논리 크기·비율로 한 프레임을 그리고 RGBA8 픽셀을 out에 (가로·세로는 픽셀). 못 하면 거짓과 까닭
  virtual bool frame(float width, float height, float ratio, float dt, std::vector<uint8_t>* out, uint32_t* pw, uint32_t* ph,
                     std::string* why) = 0;
};

class Host {
public:
  // call(name, args json, origin) → {"ok",...} 글, list() → 배열 글, changes() → 묶음 글(없으면 빈 글)
  struct Engine {
    std::function<std::string(const std::string&, const std::string&, const std::string&)> call;
    std::function<std::string()> list;
    std::function<std::string()> changes;
    std::function<void()> tick;  // 프레임마다 (버스 전달 등)
  };
  Host(Engine engine, Renderer* renderer, std::string frame_path)
      : engine_(std::move(engine)), renderer_(renderer), frame_path_(std::move(frame_path)) {}

  // 한 줄을 받아 답 한 줄(끝 줄바꿈 없음). quit이면 done()이 참이 된다
  std::string handle(const std::string& line);
  bool done() const { return done_; }
  uint32_t frames() const { return seq_; }

  // 그림 파일 쓰기 (머리 + 픽셀). 테스트도 쓴다
  static bool write_frame(const std::string& path, uint32_t seq, uint32_t w, uint32_t h, std::span<const uint8_t> rgba,
                          std::string* why);

private:
  Engine engine_;
  Renderer* renderer_;
  std::string frame_path_;
  uint32_t seq_ = 0;
  bool done_ = false;
  std::vector<uint8_t> pixels_;
};

}  // namespace prism::host

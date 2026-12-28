// prism_editor_host의 말 (에디터 재구성 계획서 4단계). Electron 에디터(main 프로세스)가 이 프로그램을 띄우고
// 한 줄에 JSON 하나씩 묻고 답한다. GPU와 상관없는 부분이라 테스트는 가짜 그리개로 돈다.
//
//   {"id":1,"call":"scene.create","args":{...},"origin":"editor"} → {"id":1,"reply":{"ok":true,"result":...}}
//   {"id":2,"list":true}                                          → {"id":2,"reply":[명령 목록]}  (prism_command_list와 같은 꼴)
//   {"id":3,"changes":true}                                       → {"id":3,"reply":{변경 묶음} | null}
//   {"id":4,"frame":{"width":W,"height":H,"ratio":R,"dt":S},"input":[사건…]}
//        → 그 크기로 한 프레임을 그려 그림 파일(--frames)에 쓰고 {"id":4,"reply":{"ok":true,"seq":N,"width":PW,"height":PH}}
//        --frame-out이 있으면 이 답만 그 관으로 간다: main이 명령과 따로 막지 않고 기다린다
//   {"id":5,"quit":true,"carried":B}                                         → {"id":5,"reply":{"ok":true}} 뒤 끝낸다
//
// 그림 파일은 둘을 번갈아 쓴다: <--frames>.<차례 & 1>. main이 앞 그림을 읽는 동안 다음 것을 그려도 섞이지 않는다.
// 그림 파일: 16바이트 머리("PRFM", 차례 번호, 가로, 세로: 작은 끝 u32) 뒤에 RGBA8 픽셀(위 줄부터).
//
// 맥·리눅스 에디터는 파일 대신 소켓(--frames fd:N)으로 받는다: 답 한 줄(그림답 관) 뒤에 같은 머리와 픽셀이 소켓으로 온다.
// 파일은 프레임마다 덮어쓰는 것도 디스크로 나가, 밀리면 쓰기가 100 ms 넘게 막힌다.
//
// 입력 사건(3D 뷰 캔버스에서 받은 것): {"t":"move","x","y"}, {"t":"look","dx","dy"} (둘러보며 마우스를 잡아 둔 동안), {"t":"button","b":0|1|2,"down"},
//   {"t":"wheel","dx","dy","wx","wy","lines","ctrl","shift","meta","time"} (픽셀, wx·wy는 DOM wheelDelta: 장치를 가릴 때 쓴다),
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
  // 논리 크기·비율로 한 프레임을 그려 장치에 낸다 (끝나기를 기다리지 않는다). 못 하면 거짓과 까닭
  using Sink = std::function<bool(uint32_t w, uint32_t h, std::span<const uint8_t> rgba)>;
  virtual bool begin(float width, float height, float ratio, float dt, std::string* why) = 0;
  // 낸 그림이 다 됐는가. 참이면 finish가 막지 않는다
  virtual bool ready() = 0;
  // RGBA8 픽셀(가로·세로는 픽셀)을 sink에 넘긴다. begin이 참이었을 때 한 번 부른다
  virtual bool finish(const Sink& sink, std::string* why) = 0;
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

  // 한 줄을 받아 답 한 줄(끝 줄바꿈 없음). quit이면 done()이 참이 된다.
  // frame을 주면 프레임 요청을 기다리지 않는다: 그리기를 냈으면 빈 글을 돌려주고(pending), 다 되면(frame_ready) finish_frame이 답한다.
  // 그 사이 명령을 받아도 된다. 비우면 그림이 다 될 때까지 기다려 답한다
  struct Frame {
    bool asked = false, pending = false;
  };
  std::string handle(const std::string& line, Frame* frame = nullptr);
  bool drawing() const { return drawing_; }
  bool frame_ready() { return renderer_->ready(); }
  // 그린 프레임의 답. 스스로 그린 것(repeat_frame)이면 빈 글이다
  std::string finish_frame();
  // 지난 요청과 같은 크기로 한 프레임을 스스로 그린다 (최대 FPS 재기: 에디터가 청하는 것은 화면 주기마다뿐이다).
  // 다 그려도 그림은 넘기지 않는다. 그린 적이 없거나 지금 그리는 중이거나 못 그리면 거짓
  bool repeat_frame();
  // 그림을 파일 대신 이리로 넘긴다 (finish_frame 안에서 부른다)
  using FrameSink = std::function<bool(std::span<const uint8_t> head, std::span<const uint8_t> rgba)>;
  void send_frames_to(FrameSink sink) { frame_sink_ = std::move(sink); }
  // 프레임 요청 줄인가 (줄을 다 읽지 않고 본다. 에디터는 id 바로 뒤에 할 일을 적는다)
  static bool is_frame(const std::string& line);
  bool done() const { return done_; }
  bool carried() const { return carried_; }  // 하던 작업을 에디터가 이미 옮겼다 (복구 파일을 남기지 않아도 된다)
  uint32_t frames() const { return seq_; }

  // 그림 파일 쓰기 (머리 + 픽셀). 테스트도 쓴다
  static bool write_frame(const std::string& path, uint32_t seq, uint32_t w, uint32_t h, std::span<const uint8_t> rgba,
                          std::string* why);

private:
  Engine engine_;
  Renderer* renderer_;
  std::string frame_path_;
  FrameSink frame_sink_;
  uint32_t seq_ = 0;
  Json frame_id_;
  float width_ = 0, height_ = 0, ratio_ = 1;  // 지난 요청의 크기
  bool done_ = false, carried_ = false, drawing_ = false, repeating_ = false;
};

}  // namespace prism::host

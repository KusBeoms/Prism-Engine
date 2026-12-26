// 3D 뷰의 스크롤 입력: 휠 사건 하나하나에서 마우스 휠인지 트랙패드인지 가린다.
//
// 브라우저는 어떤 장치인지 알려 주지 않으므로 값의 생김새로 짐작한다(Chrome·Electron 기준).
//   두 손가락 벌리기   ctrlKey가 켜진 작은 휠 사건으로 온다
//   마우스 휠          눈금 단위: wheelDelta가 120의 배수이거나, 줄 단위이거나, 맥에서는 4.000244…픽셀의 배수
//   트랙패드           눈금에 맞지 않는 잔 픽셀 값, 가로·세로가 함께 움직임
// 매직 마우스와 눈금 없는 휠은 트랙패드와 같은 값을 보내 가릴 수 없다. 그때는 설정 view_pointer로 정한다.
#pragma once

#include <algorithm>
#include <cmath>

namespace prism::ui {

struct ScrollEvent {
  double dx = 0, dy = 0;          // 픽셀 (아래·오른쪽으로 굴리면 +)
  double tick_x = 0, tick_y = 0;  // DOM wheelDeltaX·Y (한 눈금 120). 모르면 0
  bool lines = false;             // 처음부터 줄·쪽 단위로 온 사건
  bool ctrl = false;              // Ctrl·Cmd, 또는 두 손가락 벌리기
  bool shift = false;
  double time_ms = 0;
};

enum class PointerKind { Unknown, Mouse, Trackpad };

class ScrollClassifier {
public:
  // 한 동작(이어지는 사건들)은 같은 장치로 본다. 관성 스크롤 중 우연히 120의 배수가 나와도 바뀌지 않는다.
  static constexpr double kGestureGapMs = 200;

  PointerKind feed(const ScrollEvent& e) {
    if (e.dx == 0 && e.dy == 0) return kind_;
    // 벌리기는 wheelDelta를 ±120으로 채워 보내기도 하므로 픽셀 크기로 가린다. 기억한 장치는 그대로 둔다.
    if (e.ctrl && !e.lines && std::max(std::abs(e.dx), std::abs(e.dy)) < 50) return PointerKind::Trackpad;
    const bool same = kind_ != PointerKind::Unknown && e.time_ms >= last_ms_ && e.time_ms - last_ms_ < kGestureGapMs;
    last_ms_ = e.time_ms;
    const PointerKind now = notched(e) ? PointerKind::Mouse : PointerKind::Trackpad;
    if (!same || now == PointerKind::Trackpad) kind_ = now;
    return kind_;
  }
  PointerKind kind() const { return kind_; }

private:
  static bool multiple(double v, double step) {
    const double k = std::abs(v) / step;
    return k > 0.5 && std::abs(k - std::round(k)) < 1e-4;
  }
  static bool notched(const ScrollEvent& e) {
    if (e.lines) return true;
    if (e.dx != 0 && e.dy != 0) return false;
    const double d = e.dx != 0 ? e.dx : e.dy, t = e.dx != 0 ? e.tick_x : e.tick_y;
    if (t != 0 ? multiple(t, 120) : multiple(d, 100)) return true;
    return d != std::round(d) && multiple(d, 4.000244140625);  // 맥의 휠 (0.1줄 단위, 가속이 붙는다)
  }
  PointerKind kind_ = PointerKind::Unknown;
  double last_ms_ = 0;
};

}  // namespace prism::ui

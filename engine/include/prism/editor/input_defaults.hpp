// 게임의 기본 입력 표 (동작 → 키 이름들). 엔진(GameInput)과 스크립트 플러그인(input.get)이 같이 쓴다.
#pragma once

namespace prism::editor {

inline constexpr const char* kDefaultActions = R"J({
"forward":["KeyW","ArrowUp","PadAxis1-","Pad12"],"back":["KeyS","ArrowDown","PadAxis1+","Pad13"],
"left":["KeyA","ArrowLeft","PadAxis0-","Pad14"],"right":["KeyD","ArrowRight","PadAxis0+","Pad15"],
"jump":["Space","Pad0"],"run":["ShiftLeft","ShiftRight","Pad10"],"use":["KeyE","Pad2"],"fire":["Mouse0","Pad7"],
"look-left":["PadAxis2-"],"look-right":["PadAxis2+"],"look-up":["PadAxis3-"],"look-down":["PadAxis3+"]})J";

}  // namespace prism::editor

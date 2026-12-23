// 눈 위 자국: 움직이는 것이 지나간 자리에 발자국·바큇자국을 찍고, 새 눈이 내리면 메운다. GPU를 쓰지 않는다.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string_view>

#include "prism/math.hpp"

namespace prism::gfx {

enum class TrackKind : int { Feet = 0, Wheels, Body };
inline constexpr std::array<std::string_view, 3> kTrackKindNames{"feet", "wheels", "body"};

struct SnowTrack {
  DVec3 at;                   // 자국 가운데
  float dir_x = 0, dir_z = 1; // 나아가는 쪽 (단위)
  float half_length = 0.15f, half_width = 0.05f;  // m
  float press = 1;            // 눌린 정도 0..1 (새 눈이 메우며 준다)
  TrackKind kind = TrackKind::Feet;
};
inline constexpr size_t kMaxSnowTracks = 4096;

struct TrackParams {
  TrackKind kind = TrackKind::Feet;
  double width = 0.24;    // 두 발·두 바퀴 사이 (몸이면 자국 폭), m
  double stride = 0.7;    // 걸음 너비 (발), m
  double size = 0.3;      // 발 길이 또는 바퀴 폭, m
};

// 지나가는 것 하나의 상태
struct TrackWalker {
  bool on = false;
  DVec3 last;
  bool left = false;
  uint64_t seen = 0;
};

class SnowTracks {
public:
  void add(const SnowTrack& t);
  // 바닥에 닿은 자리 at으로 옮겼다. 걸음만큼 갈 때마다 자국을 찍는다. 찍은 수
  int walk(TrackWalker& w, const TrackParams& p, const DVec3& at);
  // 내리는 눈(세기 0..1)이 dt초 동안 메운다. 다 메워진 것은 버린다
  void fill(double snow, double dt);
  void clear() { tracks_.clear(); }
  const std::deque<SnowTrack>& tracks() const { return tracks_; }

private:
  std::deque<SnowTrack> tracks_;
};

}  // namespace prism::gfx

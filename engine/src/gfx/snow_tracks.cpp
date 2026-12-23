#include "prism/gfx/snow_tracks.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {

void SnowTracks::add(const SnowTrack& t) {
  tracks_.push_back(t);
  while (tracks_.size() > kMaxSnowTracks) tracks_.pop_front();
}

int SnowTracks::walk(TrackWalker& w, const TrackParams& p, const DVec3& at) {
  const double step = p.kind == TrackKind::Feet ? std::max(0.1, p.stride) : std::max(0.1, p.size);
  const double dx = at.x - w.last.x, dz = at.z - w.last.z, dist = std::hypot(dx, dz);
  // 처음이거나 순간이동(한 번에 걸음 40번 넘게)이면 자리만 기억한다
  if (!w.on || dist > step * 40) {
    w.on = true;
    w.last = at;
    return 0;
  }
  const int n = int(dist / step);
  if (n == 0) return 0;
  const double ux = dx / dist, uz = dz / dist, dy = (at.y - w.last.y) / dist;
  int made = 0;
  for (int i = 0; i < n; ++i) {
    // 앞 자리에서 걸음 하나씩. 바퀴·몸은 이어지는 토막의 가운데
    const double s = p.kind == TrackKind::Feet ? step : step * 0.5;
    const DVec3 c{w.last.x + ux * s, w.last.y + dy * s, w.last.z + uz * s};
    auto stamp = [&](double side, double hl, double hw) {
      SnowTrack t;
      t.at = {c.x - uz * side, c.y, c.z + ux * side};
      t.dir_x = float(ux);
      t.dir_z = float(uz);
      t.half_length = float(hl);
      t.half_width = float(hw);
      t.kind = p.kind;
      add(t);
      ++made;
    };
    if (p.kind == TrackKind::Feet) {
      stamp(w.left ? -p.width / 2 : p.width / 2, p.size / 2, p.size * 0.18);
      w.left = !w.left;
    } else if (p.kind == TrackKind::Wheels) {
      stamp(-p.width / 2, step / 2, p.size / 2);
      stamp(p.width / 2, step / 2, p.size / 2);
    } else {
      stamp(0, step / 2, p.width / 2);
    }
    w.last = {w.last.x + ux * step, w.last.y + dy * step, w.last.z + uz * step};
  }
  return made;
}

void SnowTracks::fill(double snow, double dt) {
  if (snow <= 0 || dt <= 0) return;
  const float k = float(snow * dt / 180);  // 펑펑 오면 3분에 메워진다
  for (SnowTrack& t : tracks_) t.press -= k;
  std::erase_if(tracks_, [](const SnowTrack& t) { return t.press <= 0; });
}

}  // namespace prism::gfx

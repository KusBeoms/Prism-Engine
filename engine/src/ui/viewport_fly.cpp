// 비행 기록 (C3c-3 430): 정한 길을 따라 카메라를 움직이며 프레임마다 시간과 GPU 메모리를 남긴다.
// 길은 책갈피(번호 순), 지금 목표 둘레 한 바퀴, 또는 점 목록. 목표는 캣멀-롬 곡선, 방향·거리는 곧게 섞는다.
// 끝나면(또는 멈추면) 평균·95%·최대 프레임 시간, 예산을 넘은 프레임, 메모리 처음·최대·끝, 가장 느린 자리를 결과로 남기고 알린다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr double kMB = 1024.0 * 1024.0;
constexpr size_t kMaxSamples = 300;

double round2(double v) { return std::round(v * 100.0) / 100.0; }

DVec3 catmull(DVec3 p0, DVec3 p1, DVec3 p2, DVec3 p3, double t) {
  const double t2 = t * t, t3 = t2 * t;
  return (p1 * 2.0 + (p2 - p0) * t + (p0 * 2.0 - p1 * 5.0 + p2 * 4.0 - p3) * t2 + (p1 * 3.0 - p0 - p2 * 3.0 + p3) * t3) * 0.5;
}

}  // namespace

std::string Viewport::start_flythrough(const Json& a) {
  if (fly_.active) return "비행 기록이 이미 도는 중";
  std::string path = a.str("path");
  if (path.empty()) path = bookmarks_.size() >= 2 ? "bookmarks" : "orbit";
  std::vector<FlyKey> keys;
  auto key_of = [](const ViewCamera& c) { return FlyKey{c.target, c.yaw, c.pitch, c.distance}; };
  if (path == "bookmarks") {
    if (bookmarks_.size() < 2) return "책갈피가 둘 이상 있어야 함 (Ctrl+숫자로 남긴다)";
    for (const auto& [slot, c] : bookmarks_) keys.push_back(key_of(c));
  } else if (path == "orbit") {
    for (int i = 0; i <= 12; ++i) {
      FlyKey k = key_of(camera_);
      k.yaw = camera_.yaw + 30.0 * i;
      keys.push_back(k);
    }
  } else if (path == "points") {
    const Json& pts = a["points"];
    if (!pts.is_arr() || pts.size() < 2) return "points에 점이 둘 이상 있어야 함";
    for (size_t i = 0; i < pts.size(); ++i) {
      const Json& p = pts[i];
      FlyKey k = key_of(camera_);
      const Json& t = p.is_arr() ? p : p["target"];
      if (!t.is_arr() || t.size() != 3) return std::to_string(i + 1) + "번째 점에 [x,y,z]가 없음";
      k.target = {t[0].as_num(), t[1].as_num(), t[2].as_num()};
      if (p.is_obj()) {
        k.yaw = p.num("yaw", k.yaw);
        k.pitch = p.num("pitch", k.pitch);
        k.distance = std::clamp(p.num("distance", k.distance), ViewCamera::kMinDistance, ViewCamera::kMaxDistance);
      }
      keys.push_back(k);
    }
  } else {
    return "모르는 길: " + path;
  }
  // 방향은 가까운 쪽으로 돈다 (책갈피 사이 각도를 ±180 안으로 편다)
  if (path != "orbit")
    for (size_t i = 1; i < keys.size(); ++i) {
      double d = std::fmod(keys[i].yaw - keys[i - 1].yaw, 360.0);
      if (d > 180) d -= 360;
      if (d < -180) d += 360;
      keys[i].yaw = keys[i - 1].yaw + d;
    }
  fly_ = Fly{};
  fly_.active = true;
  fly_.keys = std::move(keys);
  fly_.seconds = std::clamp(a.num("seconds", 20), 1.0, 3600.0);
  fly_.restore = a.flag("restore", true);
  fly_.path = path;
  fly_.saved = camera_;
  fly_.skip = 1;
  if (modal_ != Modal::None) modal_finish(true);
  const FlyKey k0 = fly_key_at(0);
  camera_.target = k0.target;
  camera_.yaw = k0.yaw;
  camera_.pitch = k0.pitch;
  camera_.distance = k0.distance;
  camera_.ortho = false;
  return {};
}

Viewport::FlyKey Viewport::fly_key_at(double u) const {
  const auto& k = fly_.keys;
  const size_t n = k.size();
  if (n == 1) return k[0];
  const double s = std::clamp(u, 0.0, 1.0) * double(n - 1);
  const size_t i = std::min(n - 2, size_t(s));
  const double f = s - double(i);
  const FlyKey& p0 = k[i == 0 ? 0 : i - 1];
  const FlyKey& p1 = k[i];
  const FlyKey& p2 = k[i + 1];
  const FlyKey& p3 = k[std::min(n - 1, i + 2)];
  FlyKey r;
  r.target = catmull(p0.target, p1.target, p2.target, p3.target, f);
  r.yaw = p1.yaw + (p2.yaw - p1.yaw) * f;
  r.pitch = p1.pitch + (p2.pitch - p1.pitch) * f;
  r.distance = p1.distance + (p2.distance - p1.distance) * f;
  return r;
}

void Viewport::fly_step(double dt) {
  const auto& v = ed_.view();
  if (fly_.skip > 0) --fly_.skip;
  else
    fly_.samples.push_back({fly_.elapsed, v.frame_ms, double(v.texture_bytes + v.geometry_bytes()) / kMB, camera_.target.x,
                            camera_.target.z});
  fly_.elapsed += std::max(0.0, dt);
  if (fly_.elapsed >= fly_.seconds) {
    stop_flythrough(true);
    return;
  }
  const FlyKey k = fly_key_at(fly_.elapsed / fly_.seconds);
  camera_.target = k.target;
  camera_.yaw = k.yaw;
  camera_.pitch = std::clamp(k.pitch, -89.0, 89.0);
  camera_.distance = std::clamp(k.distance, ViewCamera::kMinDistance, ViewCamera::kMaxDistance);
}

void Viewport::stop_flythrough(bool finished) {
  if (!fly_.active) return;
  fly_.active = false;
  const auto& s = fly_.samples;
  const double budget = ed_.frame_budget_ms();
  double sum = 0, mx = 0, mn = 1e300, mem_peak = 0;
  size_t over = 0, worst = 0;
  std::vector<double> ms;
  ms.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    const double m = s[i][1];
    ms.push_back(m);
    sum += m;
    if (m > mx) {
      mx = m;
      worst = i;
    }
    mn = std::min(mn, m);
    if (m > budget) ++over;
    mem_peak = std::max(mem_peak, s[i][2]);
  }
  std::sort(ms.begin(), ms.end());
  const double avg = s.empty() ? 0.0 : sum / double(s.size());
  const double p95 = ms.empty() ? 0.0 : ms[std::min(ms.size() - 1, size_t(double(ms.size()) * 0.95))];
  Json r = Json::object();
  r.set("finished", finished);
  r.set("path", fly_.path);
  r.set("seconds", round2(std::min(fly_.elapsed, fly_.seconds)));
  r.set("planned_seconds", fly_.seconds);
  r.set("frames", double(s.size()));
  r.set("avg_ms", round2(avg));
  r.set("p95_ms", round2(p95));
  r.set("max_ms", round2(mx));
  r.set("min_ms", round2(s.empty() ? 0.0 : mn));
  r.set("fps", avg > 0 ? std::round(1000.0 / avg) : 0.0);
  r.set("min_fps", mx > 0 ? std::round(1000.0 / mx) : 0.0);
  r.set("budget_ms", round2(budget));
  r.set("over", double(over));
  r.set("memory_start_mb", round2(s.empty() ? 0.0 : s.front()[2]));
  r.set("memory_peak_mb", round2(mem_peak));
  r.set("memory_end_mb", round2(s.empty() ? 0.0 : s.back()[2]));
  if (!s.empty()) {
    Json w = Json::object();
    w.set("t", round2(s[worst][0]));
    w.set("ms", round2(s[worst][1]));
    Json at = Json::array();
    at.push(round2(s[worst][3]));
    at.push(round2(s[worst][4]));
    w.set("target_xz", std::move(at));
    r.set("worst", std::move(w));
  }
  // 표본 (많으면 고르게 솎는다): [초, ms, MB]
  Json samples = Json::array();
  const size_t step = std::max<size_t>(1, (s.size() + kMaxSamples - 1) / kMaxSamples);
  for (size_t i = 0; i < s.size(); i += step) {
    Json e = Json::array();
    e.push(round2(s[i][0]));
    e.push(round2(s[i][1]));
    e.push(round2(s[i][2]));
    samples.push(std::move(e));
  }
  r.set("samples", std::move(samples));
  fly_result_ = std::move(r);
  if (fly_.restore) {
    const double speed = camera_.fly_speed;
    camera_ = fly_.saved;
    camera_.fly_speed = speed;
  }
  char b[240];
  std::snprintf(b, sizeof b, "%s (%zu 프레임, %.1f초): 평균 %.1f ms (%.0f fps), 95%% %.1f ms, 최대 %.1f ms, 예산 넘음 %zu, 메모리 최대 %.0f MB",
                finished ? "비행 기록 끝" : "비행 기록을 멈춤", s.size(), std::min(fly_.elapsed, fly_.seconds), avg,
                avg > 0 ? 1000.0 / avg : 0.0, p95, mx, over, mem_peak);
  ed_.notify("info", b, "perf");
}

}  // namespace prism::ui

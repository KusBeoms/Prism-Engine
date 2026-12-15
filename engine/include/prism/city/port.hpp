#pragma once
// 물류 항구: 굽기(city/gen/port-bake.ts)와 결정적 시간표(city/gen/port-schedule.ts) 이식.
// 굽기: facilities.port → compiled.port (데크 띠, 진입 도로 높이, 외곽 울타리, 충돌체).
// 시간표: 같은 시각 → 같은 선박·크레인·트럭 모습 (렌더와 시험이 같은 함수를 쓴다).
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/city/terrain.hpp"

namespace prism::city {
using PortEdge = std::array<double, 4>;
/** 상판 사각형 합집합의 외곽 변(내부에 묻힌 변은 뺀다). 입력·출력: [x0,z0,x1,z1] */
std::vector<PortEdge> port_edges(const std::vector<PortEdge>& rects);
/** source.facilities.port 가 있으면 compiled.port Json. terrain 은 패드까지 반영된 최종 지형 */
std::optional<Json> bake_port(const Json& source, const Terrain& terrain);

namespace port {
inline constexpr double kContLen = 12, kContWid = 2.4, kContHgt = 2.6, kFreeboard = 5.5, kTruckV = 9, kBayPitch = 12.4, kRowPitch = 2.55, kLOffset = 13;
inline constexpr double kDayS = 720, kNightS = 240;
double ease(double u);
double mod(double a, double n);
double lerp_angle(double a, double b, double t);

struct Path { std::vector<double> xs, zs, cum; double len = 0; };
struct PathPt { double x, z, hdg; };
Path poly_path(const std::vector<std::array<double, 2>>& pts);
Path smooth_path(const std::vector<std::array<double, 2>>& pts, int per = 12);
PathPt path_at(const Path& p, double s);

struct ShipM {
  int i = 0;
  const Json* src = nullptr;
  const Json* berth = nullptr;
  Path route;
  double hold = 70;
  int slots = 0;
  std::vector<int> h0;
  std::vector<std::vector<int>> id0;
  std::vector<int> cranes;
};
struct CraneCache { int n = 0; std::vector<int> tops; int s = 0; };
struct CraneM {
  int i = 0;
  const Json* src = nullptr;
  int ship = 0;
  std::array<double, 2> boom{}, rail{};
  std::vector<int> order;
  struct { double x, z, rot; int id0; } swap{};
  std::array<double, 2> uStart{}, lStart{};
  std::vector<std::array<double, 2>> approach;
  double sJ = 0;
  std::optional<CraneCache> cache;
};
/** src 는 모델보다 오래 살아야 한다 */
struct PortModel { const Json* src = nullptr; std::vector<ShipM> ships; std::vector<CraneM> cranes; double T = 90, period = 960; };
PortModel build_model(const Json& src);
std::array<double, 2> slot_world(const PortModel& m, int si, int j);
double port_clock(double cycT, double nightLeft);

struct ShipS { std::string phase; double x, z, heading; bool present, docked; double tWork, gang; int cycles; };
ShipS ship_state(const PortModel& m, int i, double t);
std::array<double, 2> docked_span(const PortModel& m, int i);
struct SwapState { std::vector<int> tops; int s; };
SwapState state_after(PortModel& m, int ci, int n);

struct Veh { double x, z, hdg; int carry; bool moving; };
struct CraneFrame {
  bool active;
  double sc, r, y;
  int carry, slot;
  bool slotHidden;
  std::vector<int> tops;
  int swapId;
  Veh u, l;
};
CraneFrame crane_frame(PortModel& m, int ci, int n, double f, bool active);
CraneFrame crane_at_clock(PortModel& m, int ci, double t);
}  // namespace port
}  // namespace prism::city

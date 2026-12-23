// 불·연기·폭발과 자국 (자연현상 9단계). 저장하지 않는 프레임 일이다 (되돌리기 기록에도 남지 않는다).
//   폭발 (fx.explode): 입자(불덩이·연기·불꽃)·번쩍이는 빛·그을음 자국·화면 흔들림·열 아지랑이를 함께 내고, 둘레 불 영역에 불을 붙인다
//   자국 (fx.decal): GPU 데칼 (그을음·검댕·젖은 자국·금·낙엽·물감). 수명이 지나면 사라지고, 많으면 오래된 것부터 버린다
//   불 영역 (fire 컴포넌트): 노드 로컬 XZ 판을 칸으로 나눠 불이 바람·젖음을 따라 번지고 비에 꺼진다 (gfx::FireGrid).
//     다 탄 칸에는 검댕 자국이 남는다
//   겉면 불 (flammable 컴포넌트가 있는 메시, 도시 건물): 가까이서 타는 불이 옮아 붙으면 겉면의 점을 타고 번진다 (gfx::FireSurface)
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"
#include "prism/gfx/fire.hpp"
#include "prism/gfx/ripples.hpp"
#include "prism/gfx/snow_tracks.hpp"
#include "prism/math.hpp"

namespace prism::editor {

enum class FxDecalKind : int { Scorch = 0, Soot, Wet, Crack, Leaves, Paint };
inline constexpr std::array<std::string_view, 6> kFxDecalKindNames{"scorch", "soot", "wet", "crack", "leaves", "paint"};

struct FxExplosion {
  uint64_t serial = 0;
  DVec3 position;          // 에디터 좌표
  double size = 4;         // 불덩이 반지름 어림 (m)
  double start = 0;        // 시작 시각 (환경 초)
  bool burst_sent = false; // 불덩이·불꽃을 한꺼번에 냈는가 (그리기가 첫 프레임에 한 번)
  bool smoke_sent = false; // 연기를 냈는가 (불덩이가 조금 커진 뒤 kExplosionSmokeDelay초에 한 번)
};

struct FxDecal {
  DVec3 position;
  DVec3 normal{0, 1, 0};
  double size = 1;         // 한 변 (m)
  FxDecalKind kind = FxDecalKind::Scorch;
  double start = 0;        // 찍은 시각 (환경 초)
  double lifetime = 120;   // 초 (0이면 fx.clear까지)
  double angle = 0;        // 법선 둘레로 돌림 (도)
};

inline constexpr size_t kMaxFxDecals = 2048;
inline constexpr double kExplosionLife = 8.0;  // 폭발이 빛·입자를 내는 시간 (초)
inline constexpr double kExplosionSmokeDelay = 0.25;  // 연기가 나오는 때 (초, 불덩이 뒤)

struct FxRuntime {
  std::vector<FxExplosion> explosions;
  uint64_t next_serial = 1;
  std::deque<FxDecal> decals;
  struct Fire {
    gfx::FireGrid grid;
    double cell = 0;  // 칸 크기가 바뀌면 다시 만든다
  };
  std::map<NodeId, Fire> fires;
  // 불이 붙은 적 있는 겉면. 열쇠: 메시 노드는 노드 id, 도시 건물은 kFireBuilding | 상자 번호
  struct Surface {
    gfx::FireSurface fire;   // 점은 만든 때의 에디터 좌표
    xf::Affine base;         // 만든 때의 노드 자리 (건물은 단위)
    xf::Affine moved;        // 만든 때 → 지금 (노드가 움직이면 불도 따라간다)
    gfx::FireParams params;
    uint32_t serial = 0;     // 그리기의 방출기 열쇠
    std::string shape;       // 메시가 바뀌었는지 보는 글
  };
  std::map<uint64_t, Surface> surfaces;
  uint32_t next_surface = 1;
  gfx::SnowTracks snow;        // 눈 위 자국 (에디터 좌표)
  std::map<NodeId, gfx::TrackWalker> walkers;
  uint64_t walk_tick = 0;
  gfx::Ripples ripples;        // 물을 민 것들 (에디터 좌표)
  std::map<NodeId, gfx::RippleWalker> wakes;
  double catch_wait = 0;       // 옮아 붙기를 셈한 뒤 지난 시간 (초)
  uint64_t building_rev = 0;   // 건물 겉면을 만든 도시 판
};
inline constexpr uint64_t kFireBuilding = 1ull << 40;
inline constexpr double kFireCatchStep = 0.25;       // 다른 물체로 옮아 붙기를 셈하는 간격 (초)
inline constexpr size_t kFireSurfacePoints = 400;    // 겉면 하나의 점 (많아야)
inline constexpr size_t kMaxFireSurfaces = 64;       // 한꺼번에 타는 물체 (많아야)

struct Flammable {
  NodeId id = 0;
  xf::Affine world;
  gfx::FireParams params;
  double spacing = 0.5;
};
// 지나간 자국 (tracks 컴포넌트): 눈이 쌓였을 때 노드가 움직인 자리에 자국을 남긴다
struct Tracker {
  NodeId id = 0;
  gfx::TrackParams params;
};
// 물결을 일으키는 것 (wake 컴포넌트): 수면에 닿은 채 움직이거나 물에 떨어지면 물결과 거품을 남긴다
struct WakeNode {
  NodeId id = 0;
  double strength = 1, foam = 1;
};
const char* wake_schema();
std::vector<WakeNode> wake_nodes(const Scene& scene);
// 노드 상자를 물결이 쓰는 모습으로 (에디터 좌표)
gfx::RippleBody wake_body(const Scene& scene, const WakeNode& w);

const char* tracks_schema();
std::vector<Tracker> trackers(const Scene& scene);

const char* flammable_schema();
std::vector<Flammable> flammables(const Scene& scene);
// 겉면 점 하나의 지금 자리·법선 (에디터 좌표)
DVec3 fire_point_now(const FxRuntime::Surface& s, size_t i, DVec3* normal = nullptr);

struct FireArea {
  NodeId id = 0;
  xf::Affine world;
  gfx::FireParams params;
  double cell_size = 2;
  bool buildings = true;  // 도시 건물에도 옮는다
};

const char* fire_schema();
std::vector<FireArea> fire_areas(const Scene& scene);
// 칸 수 (노드 크기 x·z / 칸 크기, 1..256)
std::pair<int, int> fire_grid_size(const FireArea& a);
// 칸 (x, z)의 가운데 (에디터 좌표)
DVec3 fire_cell_center(const FireArea& a, int x, int z);
// 점 p가 든 칸 (판 밖이면 없음). 높이는 보지 않는다
std::optional<std::pair<int, int>> fire_cell_at(const FireArea& a, DVec3 p);

}  // namespace prism::editor

// 길 찾기·차로·군중 (C5-1 300–303).
//
//  - 걸을 수 있는 곳 (300): 땅을 칸(기본 0.5 m)으로 나눠 걸을 수 있음·차도·너무 가파름·막힘으로 가른다.
//    막는 것은 도시 건물·소품·나무 충돌 상자와 충돌체 없는 씬의 메시 (에이전트 반지름만큼 넓혀서). 땅 위 계단 높이보다
//    낮은 판은 밟고 지난다.
//    씬의 충돌체(움직이지 않는 것)는 물리 모양 그대로 본다: 몸이 들어가는지 재고, 윗면도 걸을 수 있는 칸이 된다.
//    그래서 한 자리에 여러 겹이 있을 수 있다 (경기장 바닥, 다리 위와 아래). 턱보다 높은 단으로는 이어지지 않는다.
//  - 고친 곳만 다시 (301): 32 m 타일마다 입력(설정, 그 타일에 걸친 막는 것, 그 타일 땅·도로 원본의 지문)의 해시를 남기고,
//    다시 만들 때 해시가 바뀐 타일만 다시 잰다.
//  - 차로 그래프 (302): 도시 생성기가 도로에서 만든 방향 차로·회전 연결을 읽고, 씬에 남긴 손질(끈 연결, 더한 연결)을 덧씌운다.
//  - 군중·교통 (303): 사람은 보도 그래프(없으면 걸을 수 있는 칸의 길 찾기)를, 차는 켜진 차로를 따라 움직인다.
//    차는 앞차와 간격을 두고, 끝난 길에서는 돌아선다. 기록에 남지 않는 에디터 안 미리보기다.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/math.hpp"

namespace prism::editor::nav {

struct Settings {
  bool use_city = true;       // 도시 땅·도로·건물을 쓴다 (끄면 높이 0 평지)
  double center_x = 0, center_z = 0, size = 128;  // 만들 범위 (가운데, 한 변 m)
  double cell = 0.5;          // 칸 한 변 (m)
  double agent_radius = 0.35; // 막는 것을 이만큼 넓힌다
  double agent_height = 1.8;  // 이보다 높이 떠 있는 것 아래는 지나간다
  double max_slope = 0.6;     // 높이/거리 (0.6 ≈ 31°)
  double max_step = 0.35;     // 이보다 낮은 판은 밟고 지난다
  double tile = 32;           // 타일 한 변 (m)
};
Settings settings_of(const Json& nav);
uint64_t settings_hash(const Settings& s);

enum Area : uint8_t { kBlocked = 0, kWalk = 1, kRoad = 2, kSteep = 3 };
const char* area_name(Area a);

// 막는 것 (바닥 평면에서): 0 축 상자, 1 돌린 상자, 2 원. y0..y1 높이
struct Obstacle {
  int kind = 0;
  double cx = 0, cz = 0, hw = 0, hd = 0, rot_deg = 0, r = 0;
  double y0 = 0, y1 = 0;
  uint64_t key = 0;  // 같은 물체·같은 자리면 같다 (해시에 쓴다)
  double x0 = 0, z0 = 0, x1 = 0, z1 = 0;  // 바닥 평면 경계
  void finish();      // x0..z1을 채운다
  bool covers(double x, double z, double grow) const;
};

struct Inputs {
  std::function<std::optional<double>(double, double)> ground;  // 땅 높이 (없으면 땅 밖)
  std::function<bool(double, double)> road;                     // 차도 위인가
  // 범위 안 땅·도로 원본의 지문 (타일 해시에 넣는다: 같으면 땅이 그대로다). 없으면 땅이 늘 같다고 본다
  std::function<uint64_t(double, double, double, double)> fingerprint;
  std::vector<Obstacle> obstacles;
  // 물리 모양 그대로 보는 것 (윗면을 걸을 수 있다). 상자는 어느 칸을 재야 하는지 고르는 데만 쓴다
  struct Solid {
    double x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    uint64_t key = 0;  // 모양과 자리가 같으면 같다
  };
  struct Top {
    double y = 0, up = 1;  // 높이, 법선 y
  };
  std::vector<Solid> solids;
  std::function<void(double x, double z, std::vector<Top>& out)> tops;  // 이 자리의 윗면 모두
  std::function<bool(double x, double y, double z)> stands;             // 발을 여기 두면 몸이 들어가는가
  double x0 = -50, z0 = -50, x1 = 50, z1 = 50;                  // 만들 범위
};

using TileKey = std::pair<int, int>;
struct Tile {
  int n = 0;                 // 한 변 칸 수
  double x0 = 0, z0 = 0;     // 왼쪽 아래 모서리
  std::vector<uint8_t> area; // n*n (z줄 먼저 아님: i = iz*n + ix)
  std::vector<float> y;      // 칸 가운데 땅 높이
  struct Upper {
    uint32_t cell = 0;  // 칸 번호 i
    float y = 0;
  };
  std::vector<Upper> upper;  // 물체 위의 걸을 수 있는 자리 (칸, 높이 차례)
  uint64_t hash = 0;
};

struct BuildStats {
  int tiles = 0, rebuilt = 0, kept = 0, removed = 0;
  int waiting = 0;  // max_tiles 때문에 미룬 타일
  double ms = 0, walk_m2 = 0, road_m2 = 0, steep_m2 = 0, blocked_m2 = 0;
};

class NavMesh {
 public:
  // 해시가 바뀐 타일만 다시 잰다. force면 모두. max_tiles가 0보다 크면 한 번에 그만큼만 (남은 수는 waiting)
  BuildStats build(const Inputs& in, const Settings& s, bool force = false, int max_tiles = 0);
  // 도시가 이 범위에서 바뀌었다 (다음 build에서 걸친 타일을 다시 잰다). all이면 모두
  void mark_dirty(double x0, double z0, double x1, double z1);
  void mark_all_dirty() { ++epoch_; }
  // 아무것도 바뀌지 않았다 (다시 잰 타일 0)
  const BuildStats& unchanged() {
    last_.rebuilt = last_.removed = 0;
    last_.kept = last_.tiles;
    last_.ms = 0;
    return last_;
  }
  void clear();

  bool empty() const { return tiles_.empty(); }
  const Settings& settings() const { return s_; }
  const std::map<TileKey, Tile>& tiles() const { return tiles_; }
  const BuildStats& last() const { return last_; }
  Area area_at(double x, double z) const;
  std::optional<double> height_at(double x, double z) const;  // 땅
  // 가까운 걸을 수 있는 칸 가운데 (반경 안)
  std::optional<DVec3> nearest(double x, double z, double radius, bool allow_road = true) const;
  // 길 찾기 (8방향 A*, 차도는 비싸게, 곧게 펴기). 못 가면 비어 있고 까닭을 남긴다
  std::vector<DVec3> path(DVec3 from, DVec3 to, std::string* error, bool avoid_road = true, size_t max_expand = 400000) const;
  bool clear_line(double ax, double az, double bx, double bz, bool allow_road) const;  // 땅에서

  // --- 여러 겹 ---
  struct Ref {  // 칸 하나. layer 0은 땅, 1부터는 물체 위 (낮은 차례)
    int64_t ix = 0, iz = 0;
    int layer = 0;
    bool operator==(const Ref&) const = default;
  };
  struct Spot {
    Ref ref;
    DVec3 p;
  };
  // p에 가장 가까운 걸을 수 있는 자리. 바로 그 칸이면 그 칸에서 높이가 가까운 겹, 아니면 반경 안에서 찾는다
  std::optional<Spot> spot(DVec3 p, double radius) const;
  // a의 칸에서 b까지 곧게 걸을 수 있는가. end에는 닿은 겹
  bool walk_line(const Ref& from, DVec3 a, DVec3 b, bool allow_road, Ref* end = nullptr) const;
  double climb() const;  // 이웃한 칸 사이에 넘을 수 있는 높이

 private:
  friend class PathSearch;
  bool cell_ok(int64_t ix, int64_t iz, bool allow_road) const;
  Area cell_area(int64_t ix, int64_t iz) const;
  const Tile* tile_at(int64_t ix, int64_t iz, size_t* cell) const;
  double height(const Ref& r) const;
  // y에서 옆 칸으로 넘어갈 겹. 없으면 -1
  int step_to(int64_t ix, int64_t iz, double y, bool from_ground, bool allow_road, double* ny, bool* road) const;
  Settings s_;
  int n_ = 1;                             // 타일 한 변의 칸 수
  mutable TileKey seen_key_{};            // 마지막으로 찾은 타일 (길 찾기는 한 타일 안을 오래 본다)
  mutable const Tile* seen_ = nullptr;
  std::map<TileKey, Tile> tiles_;
  std::map<TileKey, uint64_t> stamp_;  // 도시가 바뀌면 는다
  uint64_t epoch_ = 1;
  BuildStats last_;
};

// 나눠서 도는 길 찾기 (8방향 A*). 메모리는 다시 쓴다. 도는 동안 칸이 바뀌면 처음부터 다시 begin한다
class PathSearch {
 public:
  enum class State { Idle, Running, Found, Partial, Failed };
  struct Options {
    bool avoid_road = true;
    bool partial = false;        // 이어진 길이 없으면 갈 수 있는 가장 가까운 곳까지
    size_t max_expand = 400000;
  };
  State begin(const NavMesh& mesh, DVec3 from, DVec3 to, const Options& o);
  // 칸을 budget만큼까지 본다 (본 만큼 뺀다)
  State run(const NavMesh& mesh, size_t& budget);
  State state() const { return state_; }
  const std::vector<DVec3>& points() const { return points_; }  // 꺾이는 점 (Found, Partial)
  const char* error() const { return error_; }
  size_t expanded() const { return expanded_; }

 private:
  struct Cell {
    uint64_t key = 0;
    uint32_t stamp = 0;
    uint32_t parent = 0;
    float g = 0, y = 0;
    bool closed = false;
  };
  struct Open {
    float f;
    uint32_t cell;
  };
  uint32_t slot(uint64_t key, bool* fresh);
  void grow();
  float guess(int64_t ix, int64_t iz) const;
  State finish(const NavMesh& mesh, uint32_t last, State s);
  State fail(const char* why);
  std::vector<Cell> cells_;     // 칸들 (찾은 차례)
  std::vector<uint32_t> table_; // 열린 주소 해시: cells_ 번호 + 1
  std::vector<Open> open_;
  uint32_t used_ = 0;
  Options o_;
  DVec3 from_, to_;
  NavMesh::Ref goal_;
  uint32_t best_ = 0;
  float best_h_ = 0;
  State state_ = State::Idle;
  const char* error_ = "";
  size_t expanded_ = 0;
  std::vector<DVec3> points_, raw_;
  std::vector<NavMesh::Ref> refs_;
};

// --- 차로 그래프 (302) ---
struct GNode {
  DVec3 p;
};
struct GEdge {
  int a = 0, b = 0;
  bool one_way = true;   // a → b만
  bool on = true;        // 손으로 끄면 거짓
  bool added = false;    // 손으로 더한 것
  double len = 0;
  std::string key;       // "x,z>x,z" (0.1 m로 반올림한 끝점)
};
struct Graph {
  std::vector<GNode> nodes;
  std::vector<GEdge> edges;
  std::vector<std::vector<int>> out;  // 노드마다 나갈 수 있는 켜진 연결 (one_way가 아니면 양쪽)
  int automatic = 0, off = 0, added = 0;
  void index();
  int nearest_node(DVec3 p, double radius) const;
  int find(const std::string& key) const;
};
std::string edge_key(DVec3 a, DVec3 b);
// 도시 생성 결과 compiled.graph에서 mode("car"·"ped") 연결을 읽는다. nav 컴포넌트의 손질(lanes_off, lanes_add)은 car에만
Graph read_graph(const Json& compiled_graph, const std::string& mode, const Json& nav);
// 두 끝이 범위 안인 연결만 남긴다 (군중·표시는 길 찾기 범위 안에서만)
void clip(Graph& g, double x0, double z0, double x1, double z1);

// --- 군중·교통 (303) ---
struct Agent {
  int kind = 0;  // 0 사람, 1 차
  DVec3 pos, dir{1, 0, 0};
  double speed = 0, max_speed = 0;
  int edge = -1;           // 그래프 위면 연결 번호
  bool forward = true;     // 연결을 a→b로 가는가
  double t = 0;            // 연결 위 거리
  double lateral = 0;      // 옆으로 비킨 거리 (사람)
  std::vector<DVec3> path; // 칸 길 찾기로 걷는 사람
  size_t path_i = 0;
  double wait = 0;
};
struct CrowdStats {
  int people = 0, cars = 0, stuck = 0;
  double time = 0, mean_car_speed = 0;
};
class Crowd {
 public:
  // people·cars만큼 놓는다. ped 그래프에 연결이 없으면 칸 길 찾기로 걷는다
  void start(uint32_t seed, int people, int cars, const Graph& lanes, const Graph& ped, const NavMesh& mesh);
  void step(double dt, const Graph& lanes, const Graph& ped, const NavMesh& mesh);
  void stop();
  bool running() const { return running_; }
  const std::vector<Agent>& agents() const { return agents_; }
  CrowdStats stats() const;
  double time() const { return time_; }

 private:
  void place_car(Agent& a, const Graph& g);
  void place_person(Agent& a, const Graph& ped, const NavMesh& mesh);
  void next_edge(Agent& a, const Graph& g, int node);
  void step_car(Agent& a, double dt, const Graph& g);
  void step_person(Agent& a, double dt, const Graph& ped, const NavMesh& mesh);
  std::vector<Agent> agents_;
  std::mt19937 rng_{1};
  bool running_ = false;
  double time_ = 0;
};

// 에디터가 들고 있는 길 찾기 상태 (기록에 남지 않는다. 원본은 navigation 컴포넌트)
struct Runtime {
  NavMesh mesh;
  Graph lanes, ped;
  Crowd crowd;
  std::string scene;               // 만든 씬 이름
  uint64_t scene_rev = ~0ULL, city_rev = ~0ULL, input_key = 0, graph_key = 0;
  bool built = false;
  double x0 = 0, z0 = 0, x1 = 0, z1 = 0;  // 만든 범위
  uint64_t serial = 0;             // 칸이 바뀔 때마다 는다 (그림을 다시 만들지)
};

}  // namespace prism::editor::nav

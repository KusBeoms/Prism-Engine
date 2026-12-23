// 배치 규칙과 맞추기 명령 (C1-8):
// 오토 레이아웃(layout 컴포넌트: 자식을 한 방향으로 간격을 두고 늘어놓음, 넣고 빼면 다시 자리 잡음),
// 배열(array 컴포넌트: 줄·격자·둥글게·곡선 따라·흩뿌리기, 값을 고치면 다시 만들고 굽기로 보통 노드로),
// 축별 맞추기(align.nodes), 간격 똑같이(align.distribute), 거울 복사(transform.mirror), 같은 자리 교체(scene.replace).
// 규칙은 명령이 씬을 바꿀 때마다 같은 되돌리기 칸 안에서 다시 돌고(run_rules), 값이 같으면 아무것도 쓰지 않는다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

Json ids_json(const std::vector<NodeId>& ids) {
  Json a = Json::array();
  for (NodeId id : ids) a.push(double(id));
  return a;
}

int axis_index(const std::string& s) { return s == "y" ? 1 : s == "z" ? 2 : 0; }

xf::Affine local_affine(const Node& n) { return node_trs(n).affine(); }

bool hidden(const Node& n) { return n.components["state"].flag("hidden", false); }

// id 아래 모양 전체를 frame(id 안 좌표 → 바깥 좌표)으로 옮겨 감싼다. 숨긴 노드는 뺀다.
void subtree_box(const Scene& sc, NodeId id, const xf::Affine& frame, xf::Box& box) {
  const Node* n = sc.get(id);
  if (!n || hidden(*n)) return;
  if (!node_shape(*n).empty() || n->children.empty()) {
    const xf::Box b = xf::transform_box(frame, node_local_bounds(*n));
    if (!b.empty()) {
      box.add(b.lo);
      box.add(b.hi);
    }
  }
  for (NodeId c : n->children)
    if (const Node* cn = sc.get(c)) subtree_box(sc, c, frame * local_affine(*cn), box);
}

xf::Box world_box(const Scene& sc, NodeId id) {
  xf::Box b;
  subtree_box(sc, id, node_world(sc, id), b);
  return b;
}

uint64_t fnv(std::string_view s) {
  uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ull;
  }
  return h;
}

std::string hex(uint64_t h) {
  char buf[20];
  std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
  return buf;
}

// 노드의 변형을 local로 바꾼다 (같으면 쓰지 않는다). 바꿨으면 참.
bool put_local(Scene& sc, NodeId id, const xf::Trs& t) {
  const Node* n = sc.get(id);
  if (!n) return false;
  Json tr = n->components["transform"].is_obj() ? n->components["transform"] : Json::object();
  const Json old = tr;
  set_trs(tr, t);
  if (tr == old) return false;
  sc.set_component(id, "transform", std::move(tr));
  return true;
}

// 월드에서 delta만큼 옮긴다
void move_world(Scene& sc, NodeId id, DVec3 delta) {
  const Node* n = sc.get(id);
  if (!n) return;
  const xf::Affine pw = n->parent ? node_world(sc, n->parent) : xf::Affine{};
  xf::Trs t = node_trs(*n);
  t.position = t.position + xf::inverse(pw).vector(delta);
  put_local(sc, id, t);
}

xf::Affine from_m3(const xf::M3& m, DVec3 t = {0, 0, 0}) { return {m, t}; }

// 곡선을 따라 고르게 놓을 자리와 방향 (frame 좌표)
struct PathPose {
  DVec3 p, dir;
};
std::vector<PathPose> path_poses(const std::vector<DVec3>& pts, int count, double step, bool closed) {
  std::vector<PathPose> out;
  if (pts.size() < 2) return out;
  std::vector<double> acc(pts.size(), 0.0);
  for (size_t i = 1; i < pts.size(); ++i) acc[i] = acc[i - 1] + xf::length(pts[i] - pts[i - 1]);
  const double total = acc.back();
  if (total < 1e-9) return out;
  std::vector<double> at;
  if (step > 1e-9) {
    for (double s = 0; s <= total + 1e-9 && at.size() < 10000; s += step) at.push_back(std::min(s, total));
    if (closed && at.size() > 1 && total - at.back() < 1e-6) at.pop_back();
  } else {
    const int n = std::max(count, 1);
    for (int i = 0; i < n; ++i) at.push_back(n == 1 ? 0 : total * double(i) / (closed ? n : n - 1));
  }
  size_t seg = 1;
  for (double s : at) {
    while (seg + 1 < pts.size() && acc[seg] < s) ++seg;
    const double len = acc[seg] - acc[seg - 1];
    const double f = len > 1e-12 ? (s - acc[seg - 1]) / len : 0;
    out.push_back({pts[seg - 1] + (pts[seg] - pts[seg - 1]) * f, xf::normalize(pts[seg] - pts[seg - 1])});
  }
  return out;
}

// +x를 dir로 돌리고 위는 되도록 +y로
xf::M3 facing(DVec3 dir) {
  DVec3 x = xf::normalize(dir);
  DVec3 up{0, 1, 0};
  if (xf::length(xf::cross(x, up)) < 1e-6) up = {0, 0, 1};
  const DVec3 z = xf::normalize(xf::cross(x, up));
  const DVec3 y = xf::cross(z, x);
  xf::M3 m;
  for (int i = 0; i < 3; ++i) {
    m.m[i][0] = xf::get(x, i);
    m.m[i][1] = xf::get(y, i);
    m.m[i][2] = xf::get(z, i);
  }
  return m;
}

// 오른쪽에서 곱할 거울 (노드 안 x를 뒤집는다)
const xf::M3& flip_x() {
  static const xf::M3 f = [] {
    xf::M3 m;
    m.m[0][0] = -1;
    return m;
  }();
  return f;
}

}  // namespace

// ---------------------------------------------------------------- 규칙 돌리기

bool Editor::Impl::run_layout(Scene& sc, NodeId id) {
  const Node* L = sc.get(id);
  if (!L) return false;
  const Json lay = L->components["layout"];
  if (!lay.is_obj() || !lay.flag("enabled", true)) return false;
  const int d = axis_index(lay.str("direction", "x"));
  const double gap = lay.num("gap", 0.5), pad = lay.num("padding", 0);
  const std::string justify = lay.str("justify", "start"), align = lay.str("align", "center"),
                    align_y = lay.str("align_y", "start");
  std::vector<NodeId> kids;
  for (NodeId c : L->children)
    if (const Node* n = sc.get(c); n && !hidden(*n)) kids.push_back(c);
  if (lay.flag("reverse", false)) std::reverse(kids.begin(), kids.end());
  if (kids.empty()) return false;
  std::vector<xf::Box> boxes;
  double total = gap * double(kids.size() - 1);
  for (NodeId c : kids) {
    xf::Box b;
    subtree_box(sc, c, local_affine(*sc.get(c)), b);
    if (b.empty()) b.add(node_trs(*sc.get(c)).position);
    boxes.push_back(b);
    total += xf::get(b.size(), d);
  }
  double at_pos = justify == "center" ? -total / 2 : justify == "end" ? -pad - total : pad;
  bool changed = false;
  for (size_t i = 0; i < kids.size(); ++i) {
    const xf::Box& b = boxes[i];
    DVec3 delta{0, 0, 0};
    xf::set(delta, d, at_pos - xf::get(b.lo, d));
    at_pos += xf::get(b.size(), d) + gap;
    for (int k = 0; k < 3; ++k) {
      if (k == d) continue;
      const std::string& mode = (k == 1) ? align_y : align;
      const double lo = xf::get(b.lo, k), hi = xf::get(b.hi, k);
      double shift = 0;
      if (mode == "start") shift = pad - lo;
      else if (mode == "center") shift = -(lo + hi) / 2;
      else if (mode == "end") shift = -pad - hi;
      else continue;  // keep
      xf::set(delta, k, shift);
    }
    if (xf::length(delta) < 1e-9) continue;
    xf::Trs t = node_trs(*sc.get(kids[i]));
    t.position = t.position + delta;
    changed = put_local(sc, kids[i], t) || changed;
  }
  return changed;
}

bool Editor::Impl::run_array(Scene& sc, NodeId id, bool force) {
  const Node* A = sc.get(id);
  if (!A) return false;
  Json arr = A->components["array"];
  if (!arr.is_obj()) return false;
  NodeId src = 0;
  std::vector<NodeId> items;
  for (NodeId c : A->children) {
    const Node* n = sc.get(c);
    if (!n) continue;
    if (n->components["array_item"].is_obj()) items.push_back(c);
    else if (!src) src = c;
  }
  const std::string mode = arr.str("mode", "linear");
  const Node* S = src ? sc.get(src) : nullptr;

  // 복제본 자리 (A 안 좌표에서 원본 변형에 왼쪽으로 곱함)
  std::vector<xf::Affine> poses;
  Json plain = arr;
  plain.erase("built");
  std::string key = plain.stringify();
  if (S) {
    key += "|" + sc.export_subtree(src).stringify();
    const xf::Affine sl = local_affine(*S);
    xf::Affine bare = sl;
    bare.t = {0, 0, 0};
    const int count = std::clamp(int(arr.num("count", 3)), 1, 10000);
    auto vec3 = [&](const char* k, DVec3 d) {
      const Json& j = arr[k];
      return j.is_arr() && j.size() == 3 ? DVec3{j[0].as_num(), j[1].as_num(), j[2].as_num()} : d;
    };
    if (mode == "linear") {
      const DVec3 off = vec3("offset", {2, 0, 0});
      for (int i = 1; i < count; ++i) poses.push_back(xf::Affine{xf::M3{}, off * double(i)} * sl);
    } else if (mode == "grid") {
      const DVec3 cn = vec3("counts", {3, 1, 3}), sp = vec3("spacing", {2, 2, 2});
      const int nx = std::clamp(int(cn.x), 1, 1000), ny = std::clamp(int(cn.y), 1, 1000), nz = std::clamp(int(cn.z), 1, 1000);
      for (int iy = 0; iy < ny; ++iy)
        for (int iz = 0; iz < nz; ++iz)
          for (int ix = 0; ix < nx; ++ix) {
            if (!ix && !iy && !iz) continue;
            if (poses.size() >= 10000) break;
            poses.push_back(xf::Affine{xf::M3{}, xf::mul(sp, DVec3{double(ix), double(iy), double(iz)})} * sl);
          }
    } else if (mode == "radial") {
      const double ang = arr.num("angle", 360);
      const double step = std::abs(ang) >= 360 - 1e-9 ? ang / count : (count > 1 ? ang / (count - 1) : 0);
      const DVec3 ax = xf::axis(axis_index(arr.str("axis", "y")));
      for (int i = 1; i < count; ++i) poses.push_back(from_m3(xf::rot_axis(ax, step * i * xf::kDeg)) * sl);
    } else if (mode == "path") {
      const NodeId cid = NodeId(arr.num("curve", 0));
      const Node* C = cid ? sc.get(cid) : nullptr;
      if (C && C->components["curve"].is_obj()) {
        const xf::Affine to_a = xf::inverse(node_world(sc, id)) * node_world(sc, cid);
        std::vector<DVec3> pts;
        for (DVec3 p : curve_points(*C)) pts.push_back(to_a.point(p));
        Json pj = Json::array();
        for (DVec3 p : pts) {
          pj.push(p.x);
          pj.push(p.y);
          pj.push(p.z);
        }
        key += "|" + pj.stringify();
        const bool follow = arr.flag("follow", true);
        for (const PathPose& pp : path_poses(pts, count, arr.num("step", 0), C->components["curve"].flag("closed", false)))
          poses.push_back(xf::Affine{follow ? facing(pp.dir) : xf::M3{}, pp.p} * bare);
      }
    } else if (mode == "scatter") {
      const DVec3 area = vec3("area", {10, 0, 10});
      const double density = arr.num("density", 0);
      const int n = density > 0 ? std::clamp(int(std::lround(density * area.x * area.z)), 0, 10000) : count;
      std::mt19937 rng(uint32_t(arr.num("seed", 1)));
      auto u = [&] { return double(rng()) / 4294967296.0; };
      const double rj = arr.num("rotate_jitter", 180), sj = arr.num("scale_jitter", 0.2);
      for (int i = 0; i < n; ++i) {
        const DVec3 p{(u() - 0.5) * area.x, u() * area.y, (u() - 0.5) * area.z};
        const double yaw = (u() * 2 - 1) * rj * xf::kDeg;
        const double s = 1 + (u() * 2 - 1) * sj;
        xf::M3 r = xf::rot_y(yaw);
        for (int a = 0; a < 3; ++a)
          for (int b = 0; b < 3; ++b) r.m[a][b] *= s;
        poses.push_back(xf::Affine{r, p} * bare);
      }
    }
  }
  const std::string built = hex(fnv(key));
  if (!force && arr.str("built") == built && items.size() == poses.size()) return false;

  for (NodeId it : items) sc.remove(it);
  if (S) {
    Json tree = sc.export_subtree(src);
    Json comps = tree["components"];
    if (comps["state"].is_obj()) {
      Json st = comps["state"];
      st.erase("hidden");
      comps.set("state", std::move(st));
    }
    for (size_t i = 0; i < poses.size(); ++i) {
      Json c = comps;
      Json item = Json::object();
      item.set("index", double(i + 1));
      c.set("array_item", std::move(item));
      Json tr = c["transform"].is_obj() ? c["transform"] : Json::object();
      set_trs(tr, xf::decompose(poses[i]));
      c.set("transform", std::move(tr));
      Json t = tree;
      t.set("components", std::move(c));
      t.set("name", sc.get(src)->name + " " + std::to_string(i + 1));
      sc.import_subtree(t, id);
    }
  }
  arr.set("built", built);
  sc.set_component(id, "array", std::move(arr));
  return true;
}

void Editor::Impl::run_rules() {
  if (!ed.txn_ || rules_running) return;
  rules_running = true;
  for (int pass = 0; pass < 4; ++pass) {
    bool changed = false;
    for (size_t si = 0; si < ed.txn_->scenes.size(); ++si) {
      if (ed.txn_->scenes[si].whole) continue;
      Scene* sc = ed.scene(ed.txn_->scenes[si].scene);
      if (!sc) continue;
      std::set<NodeId> touched;
      for (auto& kv : ed.txn_->scenes[si].before) touched.insert(kv.first);
      std::set<NodeId> rules;
      bool curve_touched = false;
      for (NodeId t : touched) {
        const Node* n = sc->get(t);
        if (!n) continue;
        if (n->components["curve"].is_obj()) curve_touched = true;
        for (NodeId up = t; up;) {
          const Node* u = sc->get(up);
          if (!u) break;
          if (u->components["layout"].is_obj() || u->components["array"].is_obj()) rules.insert(up);
          up = u->parent;
        }
      }
      if (curve_touched)
        for (auto& [nid, node] : sc->nodes())
          if (const Json& ar = node.components["array"]; ar.is_obj() && ar.str("mode") == "path" && touched.count(NodeId(ar.num("curve", 0))))
            rules.insert(nid);
      if (rules.empty()) continue;
      auto depth = [&](NodeId x) {
        int dpt = 0;
        for (const Node* n = sc->get(x); n && n->parent; n = sc->get(n->parent)) ++dpt;
        return dpt;
      };
      std::vector<NodeId> order(rules.begin(), rules.end());
      std::stable_sort(order.begin(), order.end(), [&](NodeId a, NodeId b) { return depth(a) > depth(b); });
      for (NodeId r : order)
        if (sc->has(r)) changed = run_array(*sc, r, false) || changed;
      for (NodeId r : order)
        if (sc->has(r)) changed = run_layout(*sc, r) || changed;
    }
    if (!changed) break;
  }
  anim_auto_key();
  rules_running = false;
}

// ---------------------------------------------------------------- 명령

void Editor::Impl::register_layout_commands() {
  Editor& E = ed;

  // 고른 노드를 새 그룹으로 묶고 거기에 컴포넌트를 붙인다
  auto wrap = [&E](const Json& a, const char* name, const char* comp, Json value, std::string* error) -> NodeId {
    Json g = Json::object();
    if (a["ids"].is_arr()) g.set("ids", a["ids"]);
    g.set("name", a.str("name", name));
    Json r = E.run("scene.group", g, "editor", error);
    if (!r.is_obj()) return 0;
    const NodeId id = NodeId(r.num("id", 0));
    E.scene().set_component(id, comp, std::move(value));
    return id;
  };
  auto merged = [&E](const char* comp, const Json& a, std::initializer_list<const char*> keys) {
    Json v = schema_defaults(E.component_types_.at(comp).schema);
    for (const char* k : keys)
      if (a.has(k)) v.set(k, a[k]);
    return v;
  };

  def("layout.make",
      "고른 노드를 오토 레이아웃 그룹으로 묶는다: 한 방향으로 간격을 두고 늘어놓고, 넣거나 빼면 다시 자리 잡는다 (Figma 오토 레이아웃처럼)",
      R"J({"type":"object","title":"오토 레이아웃 만들기","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "name":{"type":"string","minLength":1,"maxLength":200,"default":"오토 레이아웃","title":"이름"},
                        "direction":{"type":"string","enum":["x","y","z"],"default":"x","title":"방향 (축)"},
                        "gap":{"type":"number","minimum":0,"maximum":100000,"default":0.5,"title":"간격(m)","x-unit":"length"},
                        "padding":{"type":"number","minimum":0,"maximum":100000,"default":0,"title":"여백(m)","x-unit":"length"},
                        "justify":{"type":"string","enum":["start","center","end"],"default":"start","title":"줄 맞춤"},
                        "align":{"type":"string","enum":["start","center","end"],"default":"center","title":"옆 맞춤"}}})J",
      [&E, wrap, merged](const Json& a) -> Out {
        std::string error;
        const NodeId g = wrap(a, "오토 레이아웃", "layout", merged("layout", a, {"direction", "gap", "padding", "justify", "align"}), &error);
        if (!g) return err(error.empty() ? "묶을 노드가 없음" : error);
        E.set_label("오토 레이아웃 만들기");
        Json r = Json::object();
        r.set("id", double(g));
        return ok(std::move(r));
      });

  def("curve.info", "곡선 노드의 조절점(월드 좌표)과 길이",
      R"J({"type":"object","title":"곡선 정보","x-readonly":true,"x-group":"curve","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"integer","minimum":1,"title":"곡선 노드 id"}},
          "x-result":{"type":"object","required":["id","points","length"],"properties":{"id":{"type":"integer"},
            "points":{"type":"array","title":"점 (월드 좌표)","items":{"type":"array","items":{"type":"number"}}},
            "length":{"type":"number","title":"길이(m)"},"closed":{"type":"boolean","title":"닫힌 곡선"}}}})J",
      [&E](const Json& a) {
        const NodeId id = NodeId(a.num("id", 0));
        const Node* n = E.scene().get(id);
        if (!n) return err("없는 노드: " + std::to_string(id));
        const Json& curve = n->components["curve"];
        if (!curve.is_obj() || !curve["points"].is_arr()) return err("곡선 노드가 아님: " + n->name);
        const xf::Affine w = node_world(E.scene(), id);
        Json pts = Json::array();
        for (const Json& q : curve["points"].arr()) {
          const DVec3 p = w.point({q[0].as_num(), q[1].as_num(), q[2].as_num()});
          const double v[3] = {p.x, p.y, p.z};
          pts.push(Json::numbers(v, v + 3));
        }
        double length = 0;
        const std::vector<DVec3> line = curve_points(*n);
        for (size_t i = 1; i < line.size(); ++i) length += xf::length(w.point(line[i]) - w.point(line[i - 1]));
        Json r = Json::object();
        r.set("id", double(id));
        r.set("points", std::move(pts));
        r.set("length", length);
        r.set("closed", curve.flag("closed", false));
        return ok(std::move(r));
      });

  def("curve.point",
      "곡선 노드의 점 하나를 옮기거나(move) 그 번호 앞에 끼우거나(insert, 점 수와 같은 번호면 맨 뒤) 뺀다(remove). "
      "at은 월드 좌표 [x, y, z]. 곡선 강의 물길과 곡선을 따라 놓은 배열이 함께 바뀐다",
      R"J({"type":"object","title":"곡선 점","x-group":"curve","additionalProperties":false,"required":["id","index"],
          "properties":{"id":{"type":"integer","minimum":1,"title":"곡선 노드 id"},
            "index":{"type":"integer","minimum":0,"title":"점 번호"},
            "op":{"type":"string","enum":["move","insert","remove"],"default":"move","title":"하는 일 (옮기기, 끼우기, 빼기)"},
            "at":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리 (월드 좌표)","x-unit":"length"}},
          "x-result":{"type":"object","properties":{"id":{"type":"integer"},"count":{"type":"integer","description":"점 수"}}}})J",
      [&E](const Json& a) {
        Scene& sc = E.scene();
        const NodeId id = NodeId(a.num("id", 0));
        const Node* n = sc.get(id);
        if (!n) return err("없는 노드: " + std::to_string(id));
        Json curve = n->components["curve"];
        if (!curve.is_obj() || !curve["points"].is_arr()) return err("곡선 노드가 아님: " + n->name);
        Json pts = curve["points"];
        const size_t i = size_t(a.num("index", 0));
        const std::string op = a.str("op", "move");
        if (i >= pts.size() + (op == "insert" ? 1 : 0)) return err("점 번호가 범위 밖");
        if (op == "remove") {
          if (pts.size() <= 2) return err("곡선에는 점이 둘 이상 있어야 한다");
          pts.arr().erase(pts.arr().begin() + long(i));
        } else {
          const Json& at = a["at"];
          if (!at.is_arr()) return err("at [x, y, z]가 필요하다");
          const DVec3 q = xf::inverse(node_world(sc, id)).point({at[0].as_num(), at[1].as_num(), at[2].as_num()});
          const double v[3] = {q.x, q.y, q.z};
          if (op == "insert") pts.arr().insert(pts.arr().begin() + long(i), Json::numbers(v, v + 3));
          else pts.arr()[i] = Json::numbers(v, v + 3);
        }
        const size_t count = pts.size();
        curve.set("points", std::move(pts));
        E.set_label((op == "remove" ? "곡선 점 빼기: " : op == "insert" ? "곡선 점 끼우기: " : "곡선 점 옮기기: ") + n->name);
        sc.set_component(id, "curve", std::move(curve));
        Json r = Json::object();
        r.set("id", double(id));
        r.set("count", double(count));
        return ok(std::move(r));
      });

  def("array.make",
      "고른 노드(첫 노드가 원본)로 배열을 만든다: 줄(개수·간격), 격자, 둥글게, 곡선 따라, 영역에 흩뿌리기. 규칙으로 남아 값을 고치면 다시 만든다",
      R"J({"type":"object","title":"배열 만들기","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "name":{"type":"string","minLength":1,"maxLength":200,"default":"배열","title":"이름"},
                        "mode":{"type":"string","enum":["linear","grid","radial","path","scatter"],"default":"linear","title":"방식 (줄·격자·둥글게·경로·흩뿌리기)"},
                        "count":{"type":"integer","minimum":1,"maximum":10000,"default":3,"title":"개수"},
                        "offset":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"간격 (줄)","x-unit":"length"},
                        "counts":{"type":"array","items":{"type":"integer","minimum":1,"maximum":1000},"minItems":3,"maxItems":3,"title":"개수 x·y·z (격자)"},
                        "spacing":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"간격 x·y·z (격자)","x-unit":"length"},
                        "axis":{"type":"string","enum":["x","y","z"],"title":"돌리는 축 (둥글게)"},
                        "angle":{"type":"number","minimum":-3600,"maximum":3600,"title":"펼칠 각(도)"},
                        "curve":{"type":"integer","minimum":1,"title":"곡선 노드 id (경로)"},
                        "step":{"type":"number","minimum":0,"maximum":100000,"title":"경로 간격(m)","x-unit":"length"},
                        "follow":{"type":"boolean","title":"곡선 방향으로 돌리기"},
                        "area":{"type":"array","items":{"type":"number","minimum":0},"minItems":3,"maxItems":3,"title":"영역 (흩뿌리기)","x-unit":"length"},
                        "density":{"type":"number","minimum":0,"maximum":100,"title":"밀도(m²당)"},
                        "seed":{"type":"integer","minimum":0,"maximum":2147483647,"title":"씨앗"},
                        "rotate_jitter":{"type":"number","minimum":0,"maximum":180,"title":"회전 흔들기(도)"},
                        "scale_jitter":{"type":"number","minimum":0,"maximum":0.95,"title":"크기 흔들기"}}})J",
      [this, &E, wrap, merged](const Json& a) -> Out {
        auto ids = E.scene().top_level(ids_or_selection(a));
        if (ids.empty()) return err("원본으로 쓸 노드가 없음 (고른 것도 없음)");
        Json g = a;
        g.set("ids", ids_json({ids[0]}));
        std::string error;
        const NodeId id = wrap(g, "배열", "array",
                               merged("array", a, {"mode", "count", "offset", "counts", "spacing", "axis", "angle", "curve", "step",
                                                   "follow", "area", "density", "seed", "rotate_jitter", "scale_jitter"}),
                               &error);
        if (!id) return err(error.empty() ? "배열을 만들지 못함" : error);
        E.set_label("배열 만들기");
        Json r = Json::object();
        r.set("id", double(id));
        return ok(std::move(r));
      });

  def("array.apply", "배열을 지금 값으로 다시 만든다 (복제본에 손댄 것은 사라진다)",
      R"J({"type":"object","title":"배열 다시 만들기","x-context":["node"],"x-when":{"has":["array"],"in":"up"},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        std::vector<NodeId> done;
        for (NodeId id : ids_or_selection(a)) {
          NodeId at = id;  // 복제본이나 원본을 골랐으면 그 배열
          while (at && !sc.get(at)->components["array"].is_obj()) at = sc.get(at)->parent;
          if (!at || std::find(done.begin(), done.end(), at) != done.end()) continue;
          run_array(sc, at, true);
          done.push_back(at);
        }
        if (done.empty()) return err("고른 것 중 배열이 없음");
        Json r = Json::object();
        r.set("ids", ids_json(done));
        return ok(std::move(r));
      });

  def("array.bake", "배열이나 오토 레이아웃을 굽는다: 규칙을 떼고 복제본을 보통 노드로 남긴다",
      R"J({"type":"object","title":"규칙 굽기","x-context":["node"],"x-when":{"has":["array","layout"],"in":"up"},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        std::vector<NodeId> done;
        for (NodeId id : ids_or_selection(a)) {
          NodeId at = id;
          while (at && !sc.get(at)->components["array"].is_obj() && !sc.get(at)->components["layout"].is_obj()) at = sc.get(at)->parent;
          if (!at || std::find(done.begin(), done.end(), at) != done.end()) continue;
          for (NodeId c : sc.get(at)->children)
            if (sc.get(c)->components["array_item"].is_obj()) sc.remove_component(c, "array_item");
          sc.remove_component(at, "array");
          sc.remove_component(at, "layout");
          done.push_back(at);
        }
        if (done.empty()) return err("고른 것 중 배열이나 오토 레이아웃이 없음");
        E.set_label("규칙 굽기");
        Json r = Json::object();
        r.set("ids", ids_json(done));
        return ok(std::move(r));
      });

  def("align.nodes",
      "고른 노드를 한 축으로 맞춘다: 가장 작은 쪽·가운데·큰 쪽. relative가 selection이면 고른 것 전체, first면 첫 노드, origin이면 0에 맞춘다",
      R"J({"type":"object","title":"맞추기","x-context":["node"],"x-when":{"min":2},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "axis":{"type":"string","enum":["x","y","z"],"default":"x","title":"축"},
                        "to":{"type":"string","enum":["min","center","max"],"default":"center","title":"어디에 (작은 쪽·가운데·큰 쪽)"},
                        "relative":{"type":"string","enum":["selection","first","origin"],"default":"selection","title":"무엇에"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        const std::string rel = a.str("relative", "selection");
        if (ids.size() < (rel == "origin" ? 1u : 2u)) return err(rel == "origin" ? "맞출 노드가 없음" : "맞추려면 노드를 둘 이상 고름");
        if (auto l = first_locked(sc, ids); !l.empty()) return err("잠긴 노드: " + l);
        const int k = axis_index(a.str("axis", "x"));
        const std::string to = a.str("to", "center");
        auto pick = [&](const xf::Box& b) {
          return to == "min" ? xf::get(b.lo, k) : to == "max" ? xf::get(b.hi, k) : xf::get(b.center(), k);
        };
        xf::Box ref;
        if (rel == "first") ref = world_box(sc, ids[0]);
        else if (rel == "selection")
          for (NodeId id : ids) {
            const xf::Box b = world_box(sc, id);
            if (b.empty()) continue;
            ref.add(b.lo);
            ref.add(b.hi);
          }
        const double target = rel == "origin" ? 0.0 : pick(ref);
        for (NodeId id : ids) {
          const xf::Box b = world_box(sc, id);
          if (b.empty()) continue;
          DVec3 d{0, 0, 0};
          xf::set(d, k, target - pick(b));
          if (std::abs(xf::get(d, k)) > 1e-12) move_world(sc, id, d);
        }
        E.set_label("맞추기: " + std::to_string(ids.size()) + "개");
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        r.set("value", target);
        return ok(std::move(r));
      });

  def("align.distribute",
      "고른 노드를 한 축으로 간격이 똑같게 벌린다 (양 끝은 그대로). by가 gaps면 사이 틈을, centers면 가운데끼리 거리를 같게",
      R"J({"type":"object","title":"간격 똑같이","x-context":["node"],"x-when":{"min":3},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "axis":{"type":"string","enum":["x","y","z"],"default":"x","title":"축"},
                        "by":{"type":"string","enum":["gaps","centers"],"default":"gaps","title":"무엇을 같게 (틈·가운데)"},
                        "gap":{"type":"number","minimum":0,"maximum":100000,"title":"틈을 이 값으로 (없으면 양 끝 사이를 고르게)","x-unit":"length"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        const bool fixed = a.has("gap");
        if (ids.size() < (fixed ? 2u : 3u)) return err(fixed ? "노드를 둘 이상 고름" : "간격을 맞추려면 노드를 셋 이상 고름");
        if (auto l = first_locked(sc, ids); !l.empty()) return err("잠긴 노드: " + l);
        const int k = axis_index(a.str("axis", "x"));
        struct It {
          NodeId id;
          xf::Box b;
        };
        std::vector<It> its;
        for (NodeId id : ids) {
          xf::Box b = world_box(sc, id);
          if (b.empty()) b.add(node_world(sc, id).t);
          its.push_back({id, b});
        }
        std::stable_sort(its.begin(), its.end(), [&](const It& x, const It& y) { return xf::get(x.b.center(), k) < xf::get(y.b.center(), k); });
        const size_t n = its.size();
        if (a.str("by", "gaps") == "centers" && !fixed) {
          const double c0 = xf::get(its.front().b.center(), k), c1 = xf::get(its.back().b.center(), k);
          for (size_t i = 1; i + 1 < n; ++i) {
            DVec3 d{0, 0, 0};
            xf::set(d, k, c0 + (c1 - c0) * double(i) / double(n - 1) - xf::get(its[i].b.center(), k));
            move_world(sc, its[i].id, d);
          }
        } else {
          double sizes = 0;
          for (auto& it : its) sizes += xf::get(it.b.size(), k);
          const double span = xf::get(its.back().b.hi, k) - xf::get(its.front().b.lo, k);
          const double gap = fixed ? a.num("gap", 0) : (span - sizes) / double(n - 1);
          double at_pos = xf::get(its.front().b.hi, k) + gap;
          for (size_t i = 1; i < (fixed ? n : n - 1); ++i) {
            DVec3 d{0, 0, 0};
            xf::set(d, k, at_pos - xf::get(its[i].b.lo, k));
            move_world(sc, its[i].id, d);
            at_pos += xf::get(its[i].b.size(), k) + gap;
          }
        }
        E.set_label("간격 똑같이: " + std::to_string(n) + "개");
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });

  def("transform.mirror",
      "고른 노드를 축 기준으로 거울처럼 뒤집는다. copy면 뒤집은 복사본을 만든다 (기본). 메시는 뒤집힌 모양으로 새 에셋이 된다",
      R"J({"type":"object","title":"거울 복사","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "axis":{"type":"string","enum":["x","y","z"],"default":"x","title":"뒤집는 축"},
                        "pivot":{"type":"string","enum":["selection","each","origin","value"],"default":"selection","title":"거울 면 자리 (고른 것 가운데·각자·원점·값)"},
                        "value":{"type":"number","default":0,"title":"거울 면 자리 (pivot이 value일 때, 월드)","x-unit":"length"},
                        "copy":{"type":"boolean","default":true,"title":"복사본을 만듦"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("뒤집을 노드가 없음 (고른 것도 없음)");
        const bool copy = a.flag("copy", true);
        if (!copy)
          if (auto l = first_locked(sc, ids); !l.empty()) return err("잠긴 노드: " + l);
        const int k = axis_index(a.str("axis", "x"));
        const std::string pv = a.str("pivot", "selection");
        xf::Box all;
        for (NodeId id : ids) {
          const xf::Box b = world_box(sc, id);
          if (b.empty()) continue;
          all.add(b.lo);
          all.add(b.hi);
        }
        std::vector<NodeId> out;
        for (NodeId id : ids) {
          double p = 0;
          if (pv == "selection") p = all.empty() ? 0 : xf::get(all.center(), k);
          else if (pv == "each") {
            const xf::Box b = world_box(sc, id);
            p = b.empty() ? xf::get(node_world(sc, id).t, k) : xf::get(b.center(), k);
          } else if (pv == "value") p = a.num("value", 0);
          NodeId t = id;
          if (copy) {
            const Node* n = sc.get(id);
            Json tree = sc.export_subtree(id);
            tree.set("name", n->name + " 거울");
            t = sc.import_subtree(tree, n->parent, sc.index_in_parent(id) + 1);
            if (!t) return err("복사하지 못함: " + n->name);
          }
          // 월드 W → M·W·F (M은 거울 면, F는 노드 안 x 뒤집기). 아래 노드의 안 좌표는 F·L·F, 모양은 F로 구워 둔다.
          xf::M3 mk;
          mk.m[k][k] = -1;
          DVec3 off{0, 0, 0};
          xf::set(off, k, 2 * p);
          const xf::Affine M{mk, off}, F{flip_x(), {0, 0, 0}};
          const xf::Affine W = node_world(sc, t);
          const Node* tn = sc.get(t);
          const xf::Affine pw = tn->parent ? node_world(sc, tn->parent) : xf::Affine{};
          for (NodeId s : sc.subtree(t)) {
            const Node* sn = sc.get(s);
            if (s != t) put_local(sc, s, xf::decompose(F * local_affine(*sn) * F));
            sn = sc.get(s);
            if (sn->components["mesh"].is_obj()) {
              MeshAsset ma;
              if (!edit_mesh(*sn, &ma.data)) continue;
              ma.data.transform(F);
              ma.name = sn->name;
              sc.set_component(s, "mesh", mesh_component(sn, add_asset(std::move(ma))));
            }
          }
          put_local(sc, t, xf::decompose(xf::inverse(pw) * M * W * F));
          out.push_back(t);
        }
        E.set_selection(out);
        E.set_label(copy ? "거울 복사" : "거울 뒤집기");
        Json r = Json::object();
        r.set("ids", ids_json(out));
        return ok(std::move(r));
      });

  def("scene.replace",
      "고른 노드를 같은 자리에서 다른 것으로 바꾼다: 다른 노드(with_node, 그 아래까지 복사), 메시 에셋(with_asset), 기본 도형(with_shape)",
      R"J({"type":"object","title":"같은 자리 교체","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "with_node":{"type":"integer","minimum":1,"title":"바꿀 노드 id"},
                        "with_asset":{"type":"string","pattern":"^[0-9a-f]{32}$","title":"바꿀 메시 에셋 id"},
                        "with_shape":{"type":"string","enum":["box","sphere","plane","cylinder","cone","stairs","ramp"],"title":"바꿀 기본 도형"},
                        "keep_scale":{"type":"boolean","default":true,"title":"크기는 원래 것대로"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        const NodeId with = NodeId(a.num("with_node", 0));
        std::erase(ids, with);
        if (ids.empty()) return err("바꿀 노드가 없음 (고른 것도 없음)");
        const int given = int(a.has("with_node")) + int(a.has("with_asset")) + int(a.has("with_shape"));
        if (given != 1) return err("with_node·with_asset·with_shape 가운데 하나만 줌");
        if (auto l = first_locked(sc, ids); !l.empty()) return err("잠긴 노드: " + l);
        std::vector<NodeId> out;
        if (with) {
          const Node* w = sc.get(with);
          if (!w) return err("바꿀 노드가 없음: " + std::to_string(with));
          for (NodeId id : ids)
            if (sc.is_ancestor(id, with)) return err("바꿀 노드가 바뀔 노드 안에 있음");
          const Json tree = sc.export_subtree(with);
          const xf::Trs ws = node_trs(*w);
          for (NodeId id : ids) {
            const Node* n = sc.get(id);
            xf::Trs t = node_trs(*n);
            if (!a.flag("keep_scale", true)) t.scale = ws.scale;
            const NodeId parent = n->parent;
            const int index = sc.index_in_parent(id);
            const NodeId nid = sc.import_subtree(tree, parent, index);
            if (!nid) return err("복사하지 못함");
            put_local(sc, nid, t);
            sc.remove(id);
            out.push_back(nid);
          }
        } else {
          const std::string asset = a.str("with_asset");
          if (!asset.empty() && !mesh_store().get(asset)) return err("메시 에셋을 찾지 못함: " + asset);
          for (NodeId id : ids) {
            const Node* n = sc.get(id);
            if (!n->components["mesh"].is_obj()) continue;
            Json m;
            if (!asset.empty()) m = mesh_component(n, asset);
            else {
              m = n->components["mesh"];
              m.set("shape", a.str("with_shape"));
              m.erase("asset");
            }
            sc.set_component(id, "mesh", std::move(m));
            out.push_back(id);
          }
          if (out.empty()) return err("고른 것 중 메시가 없음");
        }
        E.set_selection(out);
        E.set_label("같은 자리 교체: " + std::to_string(out.size()) + "개");
        Json r = Json::object();
        r.set("ids", ids_json(out));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor

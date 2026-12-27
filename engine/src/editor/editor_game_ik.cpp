// 실행 중 IK (A7): 클립이 낸 포즈 위에 발을 땅에, 고개를 목표에, 손을 물건에 맞춘다.
// 순서는 골반 → 발 → 고개 → 손이다. 골반을 내리면 나머지가 함께 움직이기 때문이다.
#include <algorithm>
#include <cmath>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"

namespace prism::editor {
namespace {

using Kind = IkGoal::Kind;
constexpr DVec3 kUp{0, 1, 0};

double follow(double dt, double rate) { return 1 - std::exp(-rate * dt); }

// 이름이나 경로로 뼈대 안의 노드를 찾는다
NodeId part_of(const Scene& sc, NodeId root, const std::string& name) {
  if (name.empty()) return 0;
  if (auto id = anim::resolve(sc, root, name)) return *id;
  for (NodeId id : sc.subtree(root))
    if (id != root && sc.get(id)->name == name) return id;
  return 0;
}

}  // namespace

NodeId Editor::play_part(GameAnim& g, const std::string& name) { return part_of(*scene(play_info_.scene), g.root, name); }

void Editor::play_ik_setup(GameAnim& g, const Json& j) {
  if (!j.is_obj() || !j.flag("enabled", true)) return;
  const Scene& sc = *scene(play_info_.scene);
  auto add = [&](Kind kind, const std::string& name) -> IkGoal* {
    if (name.empty()) return nullptr;
    IkGoal k;
    k.kind = kind;
    k.end = part_of(sc, g.root, name);
    if (!k.end) {
      notify("warn", "IK: 없는 관절: " + name, "play", g.root);
      return nullptr;
    }
    g.ik.push_back(k);
    return &g.ik.back();
  };
  if (const Json& feet = j["feet"]; feet.is_arr() && feet.size() > 0) {
    add(Kind::Hips, j.str("hips"));
    for (const Json& f : feet.arr())
      if (IkGoal* k = f.is_str() ? add(Kind::Foot, f.as_str()) : nullptr) {
        k->lift = std::clamp(j.num("lift", 0.4), 0.0, 5.0);
        k->align = j.flag("align", true);
      }
  }
  if (IkGoal* k = add(Kind::Look, j.str("head"))) {
    k->on = false;  // 볼 것을 정하면 켜진다
    k->limit = std::clamp(j.num("look_limit", 70), 0.0, 180.0);
    if (j.str("forward", "-z") == "+z") k->forward = {0, 0, 1};
  }
}

bool Editor::play_ik(GameAnim& g, double dt) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  bool any = false, live = false;
  for (const IkGoal& k : g.ik) live |= k.on || k.w > 0 || std::abs(k.height) > 1e-5;
  // 클립이 움직이지 않는 관절은 지난 프레임에 손댄 것을 되돌리고 시작한다
  for (const GameAnim::IkBase& b : g.ik_base)
    if ((b.joint < 0 || !g.touched[size_t(b.joint)]) && sc->has(b.id)) {
      const auto& [p, r, s] = b.trs;
      any |= sc->set_pose(b.id, {p.x, p.y, p.z, r.x, r.y, r.z, s.x, s.y, s.z});
      pd.live.erase(b.id);
    }
  if (!live) {
    g.ik_base.clear();
    return any;
  }
  auto write = [&](NodeId id, const xf::Trs& t) {
    if (std::none_of(g.ik_base.begin(), g.ik_base.end(), [&](const auto& b) { return b.id == id; })) {
      const auto at = std::find(g.nodes.begin(), g.nodes.end(), id);
      g.ik_base.push_back({id, at == g.nodes.end() ? -1 : int(at - g.nodes.begin()), node_trs(*sc->get(id))});
    }
    any |= sc->set_pose(id, {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.scale.x, t.scale.y, t.scale.z});
    pd.live.erase(id);
  };
  // 자리와 크기는 두고 월드에서 q만큼 돌린다
  auto turn = [&](NodeId id, const xf::M3& q, const xf::M3& world) {
    const Node& n = *sc->get(id);
    const xf::Trs old = node_trs(n);
    const xf::M3 up = n.parent ? xf::inverse(node_world(*sc, n.parent).l) : xf::M3{};
    xf::Trs t = xf::decompose({up * (q * world), old.position});
    t.position = old.position;
    t.scale = old.scale;
    write(id, t);
  };
  auto part = [&](double w) { return w >= 1 ? 1.0 : w * w * (3 - 2 * w); };

  // 몸: 품은 캐릭터, 없으면 애니메이터
  NodeId body = g.root;
  bool ground = true;
  double floor = 0;
  const PlayData::Character* ch = nullptr;
  for (NodeId at = g.root; at; at = sc->get(at)->parent)
    if (auto c = pd.characters.find(at); c != pd.characters.end()) {
      ch = &c->second;
      body = at;
      break;
    }
  const xf::Affine bw = node_world(*sc, body);
  if (ch) {
    ground = ch->ground;
    floor = ch->feet.y;
  } else {
    floor = bw.t.y;
  }
  for (IkGoal& k : g.ik) {
    if (!sc->has(k.end)) k.on = false, k.w = 0;
    const double to = k.on && (!k.node || sc->has(k.node)) ? k.weight : 0, step = k.fade > 1e-6 ? dt / k.fade : 1;
    k.w = k.w < to ? std::min(to, k.w + step) : std::max(to, k.w - step);
  }

  // 발: 발목이 놓일 땅이 몸이 선 높이에서 얼마나 솟았는지 재고, 가장 낮은 발만큼 골반을 내린다
  double drop = 0;
  bool feet = false;
  for (IkGoal& k : g.ik) {
    if (k.kind != Kind::Foot || !sc->has(k.end)) continue;
    feet = true;
    const DVec3 a = node_world(*sc, k.end).t;
    DVec3 p, n = kUp;
    double h = 0;
    if (k.w > 0 && ground && play_ground_under({a.x, floor + k.lift, a.z}, k.lift * 2, body, &p, &n)) h = p.y - floor;
    else n = kUp;
    const double f = follow(dt, 18);
    k.height += (h * part(k.w) - k.height) * f;
    k.dir = xf::length(k.dir) < 0.5 ? kUp : xf::normalize(k.dir + (n - k.dir) * f);
    drop = std::min(drop, k.height);
  }
  std::array<DVec3, 8> ankle;
  std::array<xf::M3, 8> sole;
  if (feet) {
    size_t i = 0;
    for (const IkGoal& k : g.ik)
      if (k.kind == Kind::Foot && sc->has(k.end) && i < ankle.size()) {
        const xf::Affine w = node_world(*sc, k.end);
        ankle[i] = w.t + DVec3{0, k.height, 0};
        sole[i++] = w.l;
      }
    for (IkGoal& k : g.ik)
      if (k.kind == Kind::Hips && sc->has(k.end) && std::abs(drop) > 1e-5) {
        const Node& n = *sc->get(k.end);
        xf::Trs t = node_trs(n);
        const DVec3 d{0, drop, 0};
        t.position = t.position + (n.parent ? xf::inverse(node_world(*sc, n.parent).l) * d : d);
        write(k.end, t);
      }
    i = 0;
    for (IkGoal& k : g.ik) {
      if (k.kind != Kind::Foot || !sc->has(k.end) || i >= ankle.size()) continue;
      const size_t me = i++;
      if (std::abs(k.height) < 1e-5 && std::abs(drop) < 1e-5 && k.dir.y > 1 - 1e-9) continue;
      anim::TwoBone b;
      if (anim::two_bone(*sc, k.end, ankle[me], &b)) {
        write(b.root, b.root_trs);
        write(b.mid, b.mid_trs);
      }
      // 발은 클립이 낸 방향을 지키고 땅의 기울기만큼만 더 기운다
      turn(k.end, k.align ? anim::rotation_between(kUp, k.dir) : xf::M3{}, sole[me]);
    }
  }

  for (IkGoal& k : g.ik) {
    if (k.kind != Kind::Look || k.w <= 0) continue;
    const xf::Affine head = node_world(*sc, k.end);
    const DVec3 front = xf::normalize(bw.l * k.forward);
    const DVec3 at = k.node && sc->has(k.node) ? node_world(*sc, k.node).t : k.at;
    DVec3 want = at - head.t;
    want = xf::length(want) > 1e-6 ? xf::normalize(want) : front;
    // 목이 돌아가는 데까지만
    const double angle = std::acos(std::clamp(xf::dot(front, want), -1.0, 1.0)), most = k.limit * xf::kDeg;
    if (angle > most) {
      DVec3 axis = xf::cross(front, want);
      axis = xf::length(axis) > 1e-6 ? axis : kUp;
      want = xf::rot_axis(axis, most) * front;
    }
    k.dir = xf::length(k.dir) < 0.5 ? want : xf::normalize(k.dir + (want - k.dir) * follow(dt, 10));
    // 기본자세에서 몸이 보던 앞이 지금 머리에서는 어느 쪽인가
    xf::M3 rest;
    for (NodeId n = k.end; n && n != body; n = sc->get(n)->parent) {
      const auto base = std::find_if(g.ik_base.begin(), g.ik_base.end(), [&](const auto& b) { return b.id == n; });
      const auto joint = std::find(g.nodes.begin(), g.nodes.end(), n);
      const xf::Trs t = joint != g.nodes.end() ? anim::trs_of(g.player.set().rest[size_t(joint - g.nodes.begin())])
                        : base != g.ik_base.end() ? base->trs : node_trs(*sc->get(n));
      rest = t.affine().l * rest;
    }
    const DVec3 sees = xf::normalize(head.l * (xf::inverse(rest) * k.forward));
    const double w = part(k.w);
    const anim::Quat q = anim::slerp({}, anim::quat_of(anim::rotation_between(sees, k.dir)), w);
    turn(k.end, anim::mat_of(q), head.l);
  }

  for (IkGoal& k : g.ik) {
    if (k.kind != Kind::Reach || k.w <= 0) continue;
    if (k.node && sc->has(k.node)) k.at = node_world(*sc, k.node).t;
    const DVec3 a = node_world(*sc, k.end).t;
    anim::TwoBone b;
    if (!anim::two_bone(*sc, k.end, a + (k.at - a) * part(k.w), &b)) continue;
    write(b.root, b.root_trs);
    write(b.mid, b.mid_trs);
  }
  std::erase_if(g.ik, [](const IkGoal& k) { return k.kind == Kind::Reach && !k.on && k.w <= 0; });
  return any;
}

}  // namespace prism::editor

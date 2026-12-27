#include "prism/editor/anim.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::editor::anim {

// ---------------------------------------------------------------- 쿼터니언

Quat normalize(Quat q) {
  const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (n < 1e-300) return {};
  return {q.x / n, q.y / n, q.z / n, q.w / n};
}

double dot(Quat a, Quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }

Quat quat_of(const xf::M3& m) {
  const double tr = m.m[0][0] + m.m[1][1] + m.m[2][2];
  Quat q;
  if (tr > 0) {
    const double s = std::sqrt(tr + 1.0) * 2;
    q.w = 0.25 * s;
    q.x = (m.m[2][1] - m.m[1][2]) / s;
    q.y = (m.m[0][2] - m.m[2][0]) / s;
    q.z = (m.m[1][0] - m.m[0][1]) / s;
  } else if (m.m[0][0] > m.m[1][1] && m.m[0][0] > m.m[2][2]) {
    const double s = std::sqrt(1.0 + m.m[0][0] - m.m[1][1] - m.m[2][2]) * 2;
    q.w = (m.m[2][1] - m.m[1][2]) / s;
    q.x = 0.25 * s;
    q.y = (m.m[0][1] + m.m[1][0]) / s;
    q.z = (m.m[0][2] + m.m[2][0]) / s;
  } else if (m.m[1][1] > m.m[2][2]) {
    const double s = std::sqrt(1.0 + m.m[1][1] - m.m[0][0] - m.m[2][2]) * 2;
    q.w = (m.m[0][2] - m.m[2][0]) / s;
    q.x = (m.m[0][1] + m.m[1][0]) / s;
    q.y = 0.25 * s;
    q.z = (m.m[1][2] + m.m[2][1]) / s;
  } else {
    const double s = std::sqrt(1.0 + m.m[2][2] - m.m[0][0] - m.m[1][1]) * 2;
    q.w = (m.m[1][0] - m.m[0][1]) / s;
    q.x = (m.m[0][2] + m.m[2][0]) / s;
    q.y = (m.m[1][2] + m.m[2][1]) / s;
    q.z = 0.25 * s;
  }
  return normalize(q);
}

xf::M3 mat_of(Quat q) {
  q = normalize(q);
  const double x = q.x, y = q.y, z = q.z, w = q.w;
  xf::M3 r;
  r.m[0][0] = 1 - 2 * (y * y + z * z);
  r.m[0][1] = 2 * (x * y - z * w);
  r.m[0][2] = 2 * (x * z + y * w);
  r.m[1][0] = 2 * (x * y + z * w);
  r.m[1][1] = 1 - 2 * (x * x + z * z);
  r.m[1][2] = 2 * (y * z - x * w);
  r.m[2][0] = 2 * (x * z - y * w);
  r.m[2][1] = 2 * (y * z + x * w);
  r.m[2][2] = 1 - 2 * (x * x + y * y);
  return r;
}

Quat quat_euler_deg(DVec3 deg) { return quat_of(xf::euler_deg(deg)); }
DVec3 euler_of(Quat q) { return xf::to_euler_deg(mat_of(q)); }

Quat slerp(Quat a, Quat b, double t) {
  double d = dot(a, b);
  if (d < 0) {
    b = {-b.x, -b.y, -b.z, -b.w};
    d = -d;
  }
  if (d > 0.9995)
    return normalize({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
  const double th = std::acos(std::clamp(d, -1.0, 1.0)), s = std::sin(th);
  const double ka = std::sin((1 - t) * th) / s, kb = std::sin(t * th) / s;
  return normalize({a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb});
}

double angle_deg(Quat a, Quat b) {
  const double d = std::min(1.0, std::abs(dot(normalize(a), normalize(b))));
  return 2.0 * std::acos(d) / xf::kDeg;
}

// ---------------------------------------------------------------- 이름

const char* prop_name(Prop p) { return p == Prop::Position ? "position" : p == Prop::Rotation ? "rotation" : p == Prop::Scale ? "scale" : "morph"; }

std::optional<Prop> prop_of(const std::string& n) {
  if (n == "position") return Prop::Position;
  if (n == "rotation") return Prop::Rotation;
  if (n == "scale") return Prop::Scale;
  if (n == "morph") return Prop::Morph;
  return std::nullopt;
}

const Channel* Clip::find(const std::string& path, Prop p) const {
  for (const Channel& c : channels)
    if (c.prop == p && c.path == path) return &c;
  return nullptr;
}
Channel* Clip::find(const std::string& path, Prop p) {
  for (Channel& c : channels)
    if (c.prop == p && c.path == path) return &c;
  return nullptr;
}

double Animator::placement_end(const Placement& pl) const {
  const double len = pl.clip >= 0 && size_t(pl.clip) < clips.size() ? clips[size_t(pl.clip)].length : 0.0;
  return pl.start + len;
}

double Animator::timeline_length() const {
  double e = 0;
  for (const Track& tr : tracks)
    for (const Placement& pl : tr.items) e = std::max(e, placement_end(pl));
  return e;
}

double Animator::length() const {
  if (view == "timeline") return timeline_length();
  return active >= 0 && size_t(active) < clips.size() ? clips[size_t(active)].length : 0.0;
}

// ---------------------------------------------------------------- JSON

namespace {

DVec3 vec3(const Json& j, DVec3 d) {
  if (!j.is_arr() || j.size() != 3) return d;
  return {j[0].is_num() ? j[0].as_num() : d.x, j[1].is_num() ? j[1].as_num() : d.y, j[2].is_num() ? j[2].as_num() : d.z};
}
Json vjson(DVec3 v) {
  const double a[3] = {v.x, v.y, v.z};
  return Json::numbers(std::begin(a), std::end(a));
}

}  // namespace

Animator parse(const Json& j) {
  Animator a;
  if (!j.is_obj()) return a;
  if (const Json& cl = j["clips"]; cl.is_arr())
    for (const Json& cj : cl.arr()) {
      Clip c;
      c.name = cj.str("name", "동작 " + std::to_string(a.clips.size() + 1));
      c.length = std::max(0.0, cj.num("length", 1.0));
      c.root = cj.flag("root", false);
      if (const Json& chs = cj["channels"]; chs.is_arr())
        for (const Json& ch : chs.arr()) {
          const auto p = prop_of(ch.str("prop"));
          if (!p) continue;
          Channel c2;
          c2.path = ch.str("path");
          c2.prop = *p;
          if (*p == Prop::Morph) c2.morph = ch.str("morph");
          const DVec3 def = *p == Prop::Scale ? DVec3{1, 1, 1} : DVec3{0, 0, 0};
          if (const Json& ks = ch["keys"]; ks.is_arr())
            for (const Json& k : ks.arr()) {
              if (!k.is_obj()) continue;
              c2.keys.push_back({k.num("t", 0), vec3(k["v"], def), k.str("interp", "ease") == "linear"});
            }
          std::sort(c2.keys.begin(), c2.keys.end(), [](const Key& x, const Key& y) { return x.t < y.t; });
          c.channels.push_back(std::move(c2));
        }
      if (const Json& ev = cj["events"]; ev.is_arr())
        for (const Json& e : ev.arr())
          if (e.is_obj() && !e.str("name").empty()) c.events.push_back({std::max(0.0, e.num("t", 0)), e.str("name")});
      std::stable_sort(c.events.begin(), c.events.end(), [](const ClipEvent& x, const ClipEvent& y) { return x.t < y.t; });
      a.clips.push_back(std::move(c));
    }
  if (const Json& ts = j["tracks"]; ts.is_arr())
    for (const Json& tj : ts.arr()) {
      Track t;
      t.mode = tj.str("mode", "mix");
      if (const Json& it = tj["items"]; it.is_arr())
        for (const Json& pj : it.arr()) t.items.push_back({int(pj.num("clip", 0)), pj.num("start", 0)});
      std::sort(t.items.begin(), t.items.end(), [](const Placement& x, const Placement& y) { return x.start < y.start; });
      a.tracks.push_back(std::move(t));
    }
  a.active = int(j.num("active", 0));
  a.view = j.str("view", "clip");
  a.time = j.num("time", 0);
  if (const Json& r = j["range"]; r.is_arr() && r.size() == 2 && r[0].is_num() && r[1].is_num()) {
    a.range_a = r[0].as_num();
    a.range_b = r[1].as_num();
  }
  a.loop = j.flag("loop", true);
  a.auto_key = j.flag("auto_key", false);
  a.ik = j.flag("ik", false);
  a.autoplay = j.str("autoplay");
  if (const Json& t = j["tolerance"]; t.is_obj()) {
    a.tol_deg = t.num("deg", a.tol_deg);
    a.tol_m = t.num("m", a.tol_m);
  }
  if (const Json& r = j["rest"]; r.is_obj())
    for (const auto& [path, v] : r.obj()) {
      xf::Trs t;
      t.position = vec3(v["position"], t.position);
      t.rotation = vec3(v["rotation"], t.rotation);
      t.scale = vec3(v["scale"], t.scale);
      a.rest[path] = t;
    }
  return a;
}

Json to_json(const Animator& a) {
  Json j = Json::object();
  Json clips = Json::array();
  for (const Clip& c : a.clips) {
    Json cj = Json::object();
    cj.set("name", c.name);
    cj.set("length", c.length);
    if (c.root) cj.set("root", true);
    Json chs = Json::array();
    for (const Channel& ch : c.channels) {
      Json o = Json::object();
      o.set("path", ch.path);
      o.set("prop", prop_name(ch.prop));
      if (ch.prop == Prop::Morph) o.set("morph", ch.morph);
      Json ks = Json::array();
      for (const Key& k : ch.keys) {
        Json kj = Json::object();
        kj.set("t", k.t);
        kj.set("v", vjson(k.v));
        kj.set("interp", k.linear ? "linear" : "ease");
        ks.push(std::move(kj));
      }
      o.set("keys", std::move(ks));
      chs.push(std::move(o));
    }
    cj.set("channels", std::move(chs));
    if (!c.events.empty()) {
      Json ev = Json::array();
      for (const ClipEvent& e : c.events) {
        Json o = Json::object();
        o.set("t", e.t);
        o.set("name", e.name);
        ev.push(std::move(o));
      }
      cj.set("events", std::move(ev));
    }
    clips.push(std::move(cj));
  }
  j.set("clips", std::move(clips));
  Json tracks = Json::array();
  for (const Track& t : a.tracks) {
    Json tj = Json::object();
    tj.set("mode", t.mode);
    Json items = Json::array();
    for (const Placement& p : t.items) {
      Json pj = Json::object();
      pj.set("clip", double(p.clip));
      pj.set("start", p.start);
      items.push(std::move(pj));
    }
    tj.set("items", std::move(items));
    tracks.push(std::move(tj));
  }
  j.set("tracks", std::move(tracks));
  j.set("active", double(a.active));
  j.set("view", a.view);
  j.set("time", a.time);
  const double r[2] = {a.range_a, a.range_b};
  j.set("range", Json::numbers(std::begin(r), std::end(r)));
  j.set("loop", a.loop);
  j.set("auto_key", a.auto_key);
  j.set("ik", a.ik);
  if (!a.autoplay.empty()) j.set("autoplay", a.autoplay);
  Json tol = Json::object();
  tol.set("deg", a.tol_deg);
  tol.set("m", a.tol_m);
  j.set("tolerance", std::move(tol));
  Json rest = Json::object();
  for (const auto& [path, t] : a.rest) {
    Json o = Json::object();
    o.set("position", vjson(t.position));
    o.set("rotation", vjson(t.rotation));
    o.set("scale", vjson(t.scale));
    rest.set(path, std::move(o));
  }
  j.set("rest", std::move(rest));
  return j;
}

// ---------------------------------------------------------------- 재생

JointPose joint_of(const xf::Trs& t) { return {t.position, quat_euler_deg(t.rotation), t.scale}; }

xf::Trs trs_of(const JointPose& j) {
  xf::Trs t;
  t.position = j.p;
  t.rotation = euler_of(j.r);
  t.scale = j.s;
  return t;
}

namespace {

JointPose rest_of(const Animator& a, const std::string& path) {
  auto it = a.rest.find(path);
  return it != a.rest.end() ? joint_of(it->second) : JointPose{};
}

// 키 사이 u (0..1): 앞 키의 보간을 따른다
void bracket(const std::vector<Key>& ks, double t, size_t* i0, size_t* i1, double* u) {
  if (t <= ks.front().t) {
    *i0 = *i1 = 0;
    *u = 0;
    return;
  }
  if (t >= ks.back().t) {
    *i0 = *i1 = ks.size() - 1;
    *u = 0;
    return;
  }
  size_t k = 0;
  while (k + 1 < ks.size() && ks[k + 1].t <= t) ++k;
  *i0 = k;
  *i1 = k + 1;
  const double span = ks[k + 1].t - ks[k].t;
  const double raw = span > 1e-12 ? (t - ks[k].t) / span : 0.0;
  *u = ks[k].linear ? raw : ease(raw);
}

void sample_channel(const Channel& ch, double t, JointPose* jp) {
  if (ch.keys.empty()) return;
  size_t i0 = 0, i1 = 0;
  double u = 0;
  bracket(ch.keys, t, &i0, &i1, &u);
  const Key& a = ch.keys[i0];
  const Key& b = ch.keys[i1];
  if (ch.prop == Prop::Rotation) {
    jp->r = slerp(quat_euler_deg(a.v), quat_euler_deg(b.v), u);
  } else {
    const DVec3 v = a.v + (b.v - a.v) * u;
    if (ch.prop == Prop::Position) jp->p = v;
    else jp->s = v;
  }
}

JointPose blend(const JointPose& a, const JointPose& b, double u) {
  return {a.p + (b.p - a.p) * u, slerp(a.r, b.r, u), a.s + (b.s - a.s) * u};
}

struct Contribution {
  JointPose pose;
  bool used = false;
};

// 트랙 하나의 시각 t 포즈. 트랙이 닿지 않으면 거짓
bool track_pose(const Animator& a, const Track& tr, double t, std::map<std::string, Contribution>* out) {
  const auto& it = tr.items;
  auto valid = [&](const Placement& p) { return p.clip >= 0 && size_t(p.clip) < a.clips.size(); };
  for (size_t i = 0; i < it.size(); ++i) {
    if (!valid(it[i])) continue;
    const double s = it[i].start, e = a.placement_end(it[i]);
    if (t >= s && t <= e) {
      for (auto& [path, jp] : sample_clip(a, a.clips[size_t(it[i].clip)], t - s)) (*out)[path] = {jp, uses(a, path, jp)};
      return true;
    }
    // 이 클립 끝과 다음 클립 시작 사이 빈 구간 (490)
    if (i + 1 < it.size() && valid(it[i + 1]) && t > e && t < it[i + 1].start) {
      const Clip& ca = a.clips[size_t(it[i].clip)];
      const Clip& cb = a.clips[size_t(it[i + 1].clip)];
      const Pose pa = sample_clip(a, ca, ca.length), pb = sample_clip(a, cb, 0);
      const double u = ease((t - e) / (it[i + 1].start - e));
      std::map<std::string, bool> paths;
      for (auto& [p, v] : pa) paths[p] = true;
      for (auto& [p, v] : pb) paths[p] = true;
      for (auto& [path, unused] : paths) {
        const auto fa = pa.find(path), fb = pb.find(path);
        const JointPose ja = fa != pa.end() ? fa->second : rest_of(a, path);
        const JointPose jb = fb != pb.end() ? fb->second : rest_of(a, path);
        const JointPose j = blend(ja, jb, u);
        (*out)[path] = {j, uses(a, path, j)};
      }
      return true;
    }
  }
  return false;
}

JointPose average(const std::vector<JointPose>& v) {
  JointPose r = v.front();
  for (size_t i = 1; i < v.size(); ++i) {
    const double w = 1.0 / double(i + 1);
    r.p = r.p + (v[i].p - r.p) * w;
    r.s = r.s + (v[i].s - r.s) * w;
    r.r = slerp(r.r, v[i].r, w);
  }
  return r;
}

}  // namespace

Pose sample_clip(const Animator& a, const Clip& c, double t) {
  Pose out;
  t = std::clamp(t, 0.0, std::max(0.0, c.length));
  for (const Channel& ch : c.channels) {
    if (ch.prop == Prop::Morph) continue;
    auto it = out.find(ch.path);
    if (it == out.end()) it = out.emplace(ch.path, rest_of(a, ch.path)).first;
    sample_channel(ch, t, &it->second);
  }
  return out;
}

bool uses(const Animator& a, const std::string& path, const JointPose& jp) {
  const JointPose r = rest_of(a, path);
  if (xf::length(jp.p - r.p) > a.tol_m) return true;
  if (xf::length(jp.s - r.s) > a.tol_m) return true;
  return angle_deg(jp.r, r.r) > a.tol_deg;
}

Pose evaluate(const Animator& a, double t) {
  if (a.view != "timeline") {
    if (a.active < 0 || size_t(a.active) >= a.clips.size()) return {};
    return sample_clip(a, a.clips[size_t(a.active)], t);
  }
  std::vector<std::map<std::string, Contribution>> per;  // 트랙마다
  std::vector<bool> override_track;
  for (const Track& tr : a.tracks) {
    if (tr.mode == "mute") continue;
    std::map<std::string, Contribution> c;
    if (!track_pose(a, tr, t, &c)) continue;
    per.push_back(std::move(c));
    override_track.push_back(tr.mode == "override");
  }
  std::map<std::string, bool> paths;
  for (auto& m : per)
    for (auto& [p, v] : m) paths[p] = true;
  Pose out;
  for (auto& [path, unused] : paths) {
    // 위 트랙(나중 번호)의 override가 쓰면 그것
    bool done = false;
    for (size_t i = per.size(); i-- > 0;) {
      if (!override_track[i]) continue;
      auto f = per[i].find(path);
      if (f != per[i].end() && f->second.used) {
        out[path] = f->second.pose;
        done = true;
        break;
      }
    }
    if (done) continue;
    std::vector<JointPose> used;
    const JointPose* any = nullptr;
    for (auto& m : per) {
      auto f = m.find(path);
      if (f == m.end()) continue;
      if (!any) any = &f->second.pose;
      if (f->second.used) used.push_back(f->second.pose);
    }
    if (!used.empty()) out[path] = average(used);
    else if (any) out[path] = rest_of(a, path);  // 모두 기본자세: 바인드 포즈
  }
  return out;
}

// ---------------------------------------------------------------- 경로

std::optional<NodeId> resolve(const Scene& sc, NodeId root, const std::string& path) {
  if (!sc.has(root)) return std::nullopt;
  NodeId cur = root;
  size_t i = 0;
  while (i < path.size()) {
    const size_t j = path.find('/', i);
    const std::string part = path.substr(i, j == std::string::npos ? std::string::npos : j - i);
    i = j == std::string::npos ? path.size() : j + 1;
    if (part.empty()) continue;
    const Node* n = sc.get(cur);
    NodeId next = 0;
    for (NodeId c : n->children)
      if (const Node* cn = sc.get(c); cn && cn->name == part) {
        next = c;
        break;
      }
    if (!next) return std::nullopt;
    cur = next;
  }
  return cur;
}

std::string path_of(const Scene& sc, NodeId root, NodeId id) {
  std::vector<std::string> parts;
  NodeId cur = id;
  int guard = 0;
  while (cur && cur != root && guard++ < 10000) {
    const Node* n = sc.get(cur);
    if (!n) return "\x01";
    parts.push_back(n->name);
    cur = n->parent;
  }
  if (cur != root) return "\x01";
  std::string out;
  for (size_t k = parts.size(); k-- > 0;) {
    out += parts[k];
    if (k) out += '/';
  }
  return out;
}

bool is_under(const Scene& sc, NodeId root, NodeId id) { return sc.is_ancestor(root, id); }

NodeId animator_of(const Scene& sc, NodeId id) {
  int guard = 0;
  for (const Node* n = sc.get(id); n && guard++ < 10000; n = n->parent ? sc.get(n->parent) : nullptr)
    if (n->components["animator"].is_obj()) return n->id;
  return 0;
}

std::map<std::string, xf::Trs> capture(const Scene& sc, NodeId root) {
  std::map<std::string, xf::Trs> out;
  for (NodeId id : sc.subtree(root)) {
    const std::string p = path_of(sc, root, id);
    if (p == "\x01" || out.count(p)) continue;
    out[p] = node_trs(*sc.get(id));
  }
  return out;
}

size_t apply(Scene& sc, NodeId root, const Pose& pose) {
  size_t n = 0;
  for (const auto& [path, jp] : pose) {
    const auto id = resolve(sc, root, path);
    if (!id) continue;
    const Node* node = sc.get(*id);
    const xf::Trs cur = node_trs(*node);
    const JointPose cj = joint_of(cur);
    if (xf::length(cj.p - jp.p) < 1e-9 && xf::length(cj.s - jp.s) < 1e-9 && angle_deg(cj.r, jp.r) < 1e-6) continue;
    xf::Trs t = trs_of(jp);
    // 회전이 같으면 오일러 꼴을 그대로 둔다 (패널의 숫자가 뛰지 않게)
    if (angle_deg(cj.r, jp.r) < 1e-6) t.rotation = cur.rotation;
    Json tr = node_transform(*node);
    set_trs(tr, t);
    sc.set_component(*id, "transform", std::move(tr));
    ++n;
  }
  return n;
}

double sample_value(const Channel& ch, double t) {
  if (ch.keys.empty()) return 0;
  size_t i0 = 0, i1 = 0;
  double u = 0;
  bracket(ch.keys, t, &i0, &i1, &u);
  return ch.keys[i0].v.x + (ch.keys[i1].v.x - ch.keys[i0].v.x) * u;
}

size_t apply_morphs(Scene& sc, NodeId root, const Animator& a) {
  const KeyTarget k = key_target(a);
  if (k.clip < 0) return 0;
  size_t n = 0;
  for (const Channel& ch : a.clips[size_t(k.clip)].channels) {
    if (ch.prop != Prop::Morph || ch.keys.empty()) continue;
    const auto id = resolve(sc, root, ch.path);
    if (!id) continue;
    const double v = sample_value(ch, k.t);
    Json c = sc.get(*id)->components["morph"];
    if (!c.is_obj()) c = Json::object();
    Json w = c["weights"].is_obj() ? c["weights"] : Json::object();
    if (std::abs(w.num(ch.morph, 0) - v) < 1e-9) continue;
    w.set(ch.morph, v);
    c.set("weights", std::move(w));
    sc.set_component(*id, "morph", std::move(c));
    ++n;
  }
  return n;
}

bool deforms(const Node& n) { return n.components["skin"].is_obj() || n.components["morph"].is_obj() || !n.morph.empty(); }

void morph_amounts(const Node& n, const MeshData& mesh, std::vector<float>* out) {
  out->clear();
  if (mesh.morphs.empty()) return;
  if (!n.morph.empty()) {
    out->assign(n.morph.begin(), n.morph.end());
    out->resize(mesh.morphs.size(), 0.0f);
  } else if (const Json& w = n.components["morph"]["weights"]; w.is_obj()) {
    out->resize(mesh.morphs.size(), 0.0f);
    for (size_t i = 0; i < mesh.morphs.size(); ++i) (*out)[i] = float(w.num(mesh.morphs[i].name, 0));
  }
  if (std::all_of(out->begin(), out->end(), [](float x) { return x == 0; })) out->clear();
}

// ---------------------------------------------------------------- 키

KeyTarget key_target(const Animator& a) {
  if (a.view != "timeline") {
    if (a.active < 0 || size_t(a.active) >= a.clips.size()) return {};
    return {a.active, std::max(0.0, a.time)};
  }
  for (size_t i = a.tracks.size(); i-- > 0;) {
    const Track& tr = a.tracks[i];
    if (tr.mode == "mute") continue;
    for (const Placement& pl : tr.items)
      if (pl.clip >= 0 && size_t(pl.clip) < a.clips.size() && a.time >= pl.start && a.time <= a.placement_end(pl))
        return {pl.clip, a.time - pl.start};
  }
  return {};
}

bool set_key(Clip& c, const std::string& path, Prop p, double t, DVec3 v, std::optional<bool> linear) {
  t = std::max(0.0, t);
  Channel* ch = c.find(path, p);
  if (!ch) {
    c.channels.push_back({path, p, {}});
    ch = &c.channels.back();
  }
  if (t > c.length) c.length = t;
  for (Key& k : ch->keys)
    if (std::abs(k.t - t) < 1e-4) {
      const bool lin = linear.value_or(k.linear);
      if (xf::length(k.v - v) < 1e-9 && lin == k.linear) return false;
      k.v = v;
      k.linear = lin;
      return true;
    }
  ch->keys.push_back({t, v, linear.value_or(false)});
  std::sort(ch->keys.begin(), ch->keys.end(), [](const Key& x, const Key& y) { return x.t < y.t; });
  return true;
}

size_t set_interp(Clip& c, const std::string& path, double t, bool linear) {
  size_t n = 0;
  for (Channel& ch : c.channels) {
    if (!path.empty() && ch.path != path) continue;
    for (Key& k : ch.keys)
      if (std::abs(k.t - t) < 1e-4 && k.linear != linear) {
        k.linear = linear;
        ++n;
      }
  }
  return n;
}

size_t remove_keys(Clip& c, const std::string& path, double t) {
  size_t n = 0;
  for (Channel& ch : c.channels) {
    if (!path.empty() && ch.path != path) continue;
    const size_t before = ch.keys.size();
    std::erase_if(ch.keys, [&](const Key& k) { return std::abs(k.t - t) < 1e-4; });
    n += before - ch.keys.size();
  }
  std::erase_if(c.channels, [](const Channel& ch) { return ch.keys.empty(); });
  return n;
}

double place(Animator& a, int track, int clip, double start, double snap, int skip_index) {
  while (int(a.tracks.size()) <= track) a.tracks.push_back({});
  Track& tr = a.tracks[size_t(track)];
  const double len = clip >= 0 && size_t(clip) < a.clips.size() ? a.clips[size_t(clip)].length : 0.0;
  std::vector<std::pair<double, double>> others;
  for (size_t i = 0; i < tr.items.size(); ++i)
    if (int(i) != skip_index) others.push_back({tr.items[i].start, a.placement_end(tr.items[i])});
  start = std::max(0.0, start);
  // 자석: 가장 가까운 끝에 붙는다
  double best = snap;
  double snapped = start;
  auto consider = [&](double cand) {
    const double d = std::abs(cand - start);
    if (d < best) {
      best = d;
      snapped = cand;
    }
  };
  consider(0.0);
  for (auto& [s, e] : others) {
    consider(e);        // 내 앞이 남의 끝에
    consider(s - len);  // 내 끝이 남의 앞에
  }
  start = std::max(0.0, snapped);
  // 겹치면 겹친 클립 끝 뒤로 민다
  for (int guard = 0; guard < 1000; ++guard) {
    bool moved = false;
    for (auto& [s, e] : others)
      if (start < e - 1e-9 && start + len > s + 1e-9) {
        start = e;
        moved = true;
      }
    if (!moved) break;
  }
  if (skip_index >= 0 && size_t(skip_index) < tr.items.size()) tr.items.erase(tr.items.begin() + skip_index);
  tr.items.push_back({clip, start});
  std::sort(tr.items.begin(), tr.items.end(), [](const Placement& x, const Placement& y) { return x.start < y.start; });
  return start;
}

// ---------------------------------------------------------------- IK

xf::M3 rotation_between(DVec3 u, DVec3 v) {
  u = xf::normalize(u);
  v = xf::normalize(v);
  const DVec3 c = xf::cross(u, v);
  const double s = xf::length(c), d = xf::dot(u, v);
  if (s < 1e-12) {
    if (d > 0) return {};
    DVec3 perp = xf::cross(u, {1, 0, 0});
    if (xf::length(perp) < 1e-6) perp = xf::cross(u, {0, 1, 0});
    return xf::rot_axis(perp, xf::kPiD);
  }
  return xf::rot_axis(c, std::atan2(s, d));
}

namespace {

DVec3 any_perp(DVec3 d) {
  DVec3 p = xf::cross(d, {0, 0, 1});
  if (xf::length(p) < 1e-6) p = xf::cross(d, {1, 0, 0});
  return xf::normalize(p);
}

xf::Affine parent_world(const Scene& sc, const Node& n) { return n.parent ? node_world(sc, n.parent) : xf::Affine{}; }

}  // namespace

bool two_bone(const Scene& sc, NodeId end, DVec3 target, TwoBone* out) {
  const Node* e = sc.get(end);
  if (!e || !e->parent) return false;
  const Node* m = sc.get(e->parent);
  if (!m || !m->parent) return false;
  const Node* r = sc.get(m->parent);
  if (!r) return false;
  const xf::Affine Wr = node_world(sc, r->id), Wm = node_world(sc, m->id), We = node_world(sc, end);
  const DVec3 R = Wr.t, M = Wm.t, E = We.t;
  const double a = xf::length(M - R), b = xf::length(E - M);
  if (a < 1e-9 || b < 1e-9) return false;
  DVec3 to = target - R;
  if (xf::length(to) < 1e-9) to = E - R;
  const DVec3 dir = xf::normalize(to);
  const double d = std::clamp(xf::length(target - R), std::abs(a - b) + 1e-6, a + b - 1e-6);
  // 지금 굽은 쪽을 지킨다
  DVec3 ne = E - R;
  ne = xf::length(ne) > 1e-9 ? xf::normalize(ne) : dir;
  DVec3 side = (M - R) - ne * xf::dot(M - R, ne);
  side = side - dir * xf::dot(side, dir);
  side = xf::length(side) > 1e-6 ? xf::normalize(side) : any_perp(dir);
  const double cosA = std::clamp((a * a + d * d - b * b) / (2 * a * d), -1.0, 1.0);
  const double sinA = std::sqrt(std::max(0.0, 1 - cosA * cosA));
  const DVec3 M2 = R + dir * (a * cosA) + side * (a * sinA);
  const xf::M3 Q1 = rotation_between(M - R, M2 - R);
  const DVec3 E1 = R + Q1 * (E - R);
  const xf::M3 Q2 = rotation_between(E1 - M2, target - M2);
  const xf::Affine Pr = parent_world(sc, *r);
  const xf::M3 root_world_l = Q1 * Wr.l;
  const xf::Trs rl = node_trs(*r), ml = node_trs(*m);
  *out = {r->id, m->id, xf::decompose({xf::inverse(Pr.l) * root_world_l, rl.position}),
          xf::decompose({xf::inverse(root_world_l) * (Q2 * (Q1 * Wm.l)), ml.position})};
  // 위치는 그대로 (decompose가 다듬은 값 대신 원래 값을 쓴다)
  out->root_trs.position = rl.position;
  out->mid_trs.position = ml.position;
  return true;
}

std::map<NodeId, xf::Trs> two_bone_ik(const Scene& sc, NodeId end, DVec3 target) {
  TwoBone b;
  if (!two_bone(sc, end, target, &b)) return {};
  return {{b.root, b.root_trs}, {b.mid, b.mid_trs}};
}

// ---------------------------------------------------------------- 스키닝

namespace {

// 뼈 찾기가 아직 맞는가: 노드·이름·부모가 그대로인지만 본다
bool rig_ok(const Scene& sc, const SkinRig& rig, const std::string& asset, size_t joints) {
  if (rig.asset != asset || rig.joints.size() != joints || !sc.has(rig.ref)) return false;
  for (const SkinRig::Joint& j : rig.joints) {
    const Node* n = j.id ? sc.get(j.id) : nullptr;
    if (!n || n->parent != j.parent || n->name != j.name) return false;
  }
  return true;
}

const xf::Affine& rig_world(const Scene& sc, NodeId id, std::vector<std::pair<NodeId, xf::Affine>>* memo) {
  static const xf::Affine kIdentity;
  const Node* n = sc.get(id);
  if (!n) return kIdentity;
  for (const auto& [k, w] : *memo)
    if (k == id) return w;
  const xf::Affine w = n->parent ? rig_world(sc, n->parent, memo) * node_trs(*n).affine() : node_trs(*n).affine();
  memo->push_back({id, w});
  return memo->back().second;
}

}  // namespace

bool skin_matrices(const Scene& sc, NodeId id, SkinRig* rig, std::vector<xf::Affine>* out) {
  const Node* n = sc.get(id);
  if (!n) return false;
  const Json& skin = n->components["skin"];
  if (!skin.is_obj()) {
    if (!deforms(*n)) return false;
    // 표정만 있는 메시: 움직이지 않는 뼈 하나를 따르는 것으로 본다
    *rig = {};
    rig->asset = n->components["mesh"].str("asset");
    out->assign(1, {});
    return true;
  }
  const Json& joints = skin["joints"];
  if (!joints.is_arr()) return false;
  const std::string asset = n->components["mesh"].str("asset");
  if (!rig_ok(sc, *rig, asset, joints.size())) {
    NodeId ref = id;
    for (int up = int(skin.num("root_up", 0)); up > 0; --up) {
      const Node* r = sc.get(ref);
      if (!r || !r->parent) return false;
      ref = r->parent;
    }
    rig->asset = asset;
    rig->ref = ref;
    rig->joints.assign(joints.size(), {});
    const Json& ibm = skin["inverse_bind"];
    for (size_t j = 0; j < joints.size(); ++j) {
      SkinRig::Joint& k = rig->joints[j];
      if (ibm.is_arr() && j < ibm.size() && ibm[j].is_arr() && ibm[j].size() == 12) {
        const Json& m = ibm[j];
        for (int r = 0; r < 3; ++r)
          for (int c = 0; c < 3; ++c) k.bind.l.m[r][c] = m[size_t(r * 3 + c)].as_num();
        k.bind.t = {m[9].as_num(), m[10].as_num(), m[11].as_num()};
      }
      const auto jid = joints[j].is_str() ? resolve(sc, ref, joints[j].as_str()) : std::nullopt;
      if (!jid) continue;
      const Node* jn = sc.get(*jid);
      k.id = *jid;
      k.parent = jn->parent;
      k.name = jn->name;
    }
  }
  rig->worlds.clear();
  const xf::Affine inv_node = xf::inverse(rig_world(sc, id, &rig->worlds) * shape_local(*n));
  out->resize(joints.size());
  for (size_t j = 0; j < rig->joints.size(); ++j) {
    const SkinRig::Joint& k = rig->joints[j];
    (*out)[j] = k.id ? inv_node * rig_world(sc, k.id, &rig->worlds) * k.bind : xf::Affine{};
  }
  return true;
}

bool skinned_mesh(const Scene& sc, NodeId id, MeshData* out) {
  const Node* n = sc.get(id);
  if (!n) return false;
  const std::string asset = n->components["mesh"].str("asset");
  if (asset.empty()) return false;
  const MeshAsset* a = mesh_store().resolve(asset);
  if (!a) return false;
  const bool skin = n->components["skin"].is_obj() && a->data.skinned();
  if (!skin && a->data.morphs.empty()) return false;
  std::vector<float> amount;
  morph_amounts(*n, a->data, &amount);
  *out = a->data;
  out->apply_morphs(amount, &out->positions, &out->normals);
  if (!skin) return true;
  SkinRig rig;
  std::vector<xf::Affine> mats;
  if (!skin_matrices(sc, id, &rig, &mats)) return false;
  const MeshData src = *out;
  for (size_t v = 0; v < src.positions.size(); ++v) {
    const DVec3 p{src.positions[v][0], src.positions[v][1], src.positions[v][2]};
    const DVec3 nn = v < src.normals.size() ? DVec3{src.normals[v][0], src.normals[v][1], src.normals[v][2]} : DVec3{0, 1, 0};
    DVec3 sp{0, 0, 0}, sn{0, 0, 0};
    double wsum = 0;
    for (int k = 0; k < 4; ++k) {
      const double w = src.weights[v][size_t(k)];
      const size_t ji = src.joints[v][size_t(k)];
      if (w <= 0 || ji >= mats.size()) continue;
      sp = sp + mats[ji].point(p) * w;
      sn = sn + mats[ji].vector(nn) * w;
      wsum += w;
    }
    if (wsum <= 1e-9) continue;
    sp = sp * (1.0 / wsum);
    sn = xf::length(sn) > 1e-12 ? xf::normalize(sn) : nn;
    out->positions[v] = {float(sp.x), float(sp.y), float(sp.z)};
    if (v < out->normals.size()) out->normals[v] = {float(sn.x), float(sn.y), float(sn.z)};
  }
  return true;
}

}  // namespace prism::editor::anim

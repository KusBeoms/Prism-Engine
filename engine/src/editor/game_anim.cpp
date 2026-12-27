#include "prism/editor/game_anim.hpp"

#include "prism/editor/anim_graph.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace prism::editor {
namespace {

using anim::JointPose;

JointPose lerp(const JointPose& a, const JointPose& b, double u) {
  return {a.p + (b.p - a.p) * u, anim::slerp(a.r, b.r, u), a.s + (b.s - a.s) * u};
}

void sample_track(const AnimSet::Track& tr, double t, JointPose* out) {
  const size_t n = tr.t.size();
  size_t i = size_t(std::upper_bound(tr.t.begin(), tr.t.end(), t) - tr.t.begin());
  size_t j = std::min(i, n - 1);
  i = i ? i - 1 : 0;
  double u = 0;
  if (i != j && tr.t[j] > tr.t[i]) {
    u = std::clamp((t - tr.t[i]) / (tr.t[j] - tr.t[i]), 0.0, 1.0);
    if (!tr.linear[i]) u = anim::ease(u);
  }
  if (tr.prop == anim::Prop::Rotation) out->r = u > 0 ? anim::slerp(tr.q[i], tr.q[j], u) : tr.q[i];
  else (tr.prop == anim::Prop::Scale ? out->s : out->p) = tr.v[i] + (tr.v[j] - tr.v[i]) * u;
}

}  // namespace

int AnimSet::find(const std::string& name) const {
  for (size_t i = 0; i < clips.size(); ++i)
    if (clips[i].name == name) return int(i);
  return -1;
}

std::shared_ptr<const AnimSet> compile_anim(const anim::Animator& a) {
  auto s = std::make_shared<AnimSet>();
  std::map<std::string, int> joints;
  auto joint = [&](const std::string& path) {
    auto [it, fresh] = joints.try_emplace(path, int(s->paths.size()));
    if (fresh) {
      s->paths.push_back(path);
      auto r = a.rest.find(path);
      s->rest.push_back(r == a.rest.end() ? JointPose{} : anim::joint_of(r->second));
    }
    return it->second;
  };
  for (const anim::Clip& c : a.clips) {
    AnimSet::Clip k;
    k.name = c.name;
    k.length = std::max(1e-3, c.length);
    k.events = c.events;
    for (const anim::Channel& ch : c.channels) {
      if (ch.keys.empty()) continue;
      AnimSet::Track t;
      t.joint = joint(ch.prop == anim::Prop::Morph ? ch.path + '\x01' + ch.morph : ch.path);
      t.prop = ch.prop;
      for (const anim::Key& key : ch.keys) {
        t.t.push_back(key.t);
        t.linear.push_back(key.linear);
        if (ch.prop == anim::Prop::Rotation) t.q.push_back(anim::quat_euler_deg(key.v));
        else t.v.push_back(key.v);
      }
      k.tracks.push_back(std::move(t));
    }
    s->clips.push_back(std::move(k));
  }
  // 루트 모션: 위치를 움직이는 가장 위 관절(골반)의 가로 이동을 뽑는다. 관절은 클립마다가 아니라 애니메이터에 하나다
  auto depth = [&](int j) {
    const std::string& q = s->paths[size_t(j)];
    return q.empty() ? 0 : 1 + int(std::count(q.begin(), q.end(), '/'));
  };
  for (size_t i = 0; i < s->clips.size(); ++i)
    if (a.clips[i].root)
      for (const AnimSet::Track& t : s->clips[i].tracks)
        if (t.prop == anim::Prop::Position && (s->root_joint < 0 || depth(t.joint) < depth(s->root_joint))) s->root_joint = t.joint;
  if (s->root_joint >= 0) {
    const std::string& path = s->paths[size_t(s->root_joint)];
    for (size_t at = path.find('/'); at != std::string::npos; at = path.find('/', at + 1))
      if (auto r = a.rest.find(path.substr(0, at)); r != a.rest.end()) s->root_to = s->root_to * r->second.affine().l;
    s->root_from = xf::inverse(s->root_to);
    for (size_t i = 0; i < s->clips.size(); ++i) {
      if (!a.clips[i].root) continue;
      AnimSet::Clip& c = s->clips[i];
      for (size_t k = 0; k < c.tracks.size(); ++k)
        if (c.tracks[k].joint == s->root_joint && c.tracks[k].prop == anim::Prop::Position) c.root = int(k);
      if (c.root >= 0) sample_track(c.tracks[size_t(c.root)], 0, &c.from);
    }
  }
  for (AnimSet::Clip& c : s->clips) {
    c.used.assign(s->paths.size(), 0);
    for (const AnimSet::Track& t : c.tracks) c.used[size_t(t.joint)] = 1;
  }
  return s;
}

GameAnimator::GameAnimator(std::shared_ptr<const AnimSet> set) : set_(std::move(set)) {
  for (Layer& l : layers_) l.voices.reserve(4);
}

int GameAnimator::joint(const std::string& name) const {
  for (size_t i = 0; i < set_->paths.size(); ++i)
    if (set_->paths[i] == name) return int(i);
  for (size_t i = 0; i < set_->paths.size(); ++i) {
    const std::string& p = set_->paths[i];
    if (p.size() > name.size() && p.ends_with(name) && p[p.size() - name.size() - 1] == '/') return int(i);
  }
  return -1;
}

bool GameAnimator::play(const Play& p) {
  if (p.layer < 0 || p.layer >= kLayers || p.count < 1 || p.count > kBlend) return false;
  for (int i = 0; i < p.count; ++i)
    if (p.clips[size_t(i)] < 0 || size_t(p.clips[size_t(i)]) >= set_->clips.size()) return false;
  if (p.then >= int(set_->clips.size())) return false;
  Layer& l = layers_[size_t(p.layer)];
  if (!p.restart && !l.voices.empty()) {
    Voice& top = l.voices.back();
    if (top.out <= 0 && !top.done && top.p.count == p.count && top.p.loop == p.loop &&
        std::equal(p.clips.begin(), p.clips.begin() + p.count, top.p.clips.begin())) {
      top.p.speed = p.speed;
      top.p.at = p.at;
      return true;
    }
  }
  if (p.layer > 0) {
    l.mask.clear();
    if (p.mask >= 0) {
      const std::string& root = set_->paths[size_t(p.mask)];
      l.mask.resize(set_->paths.size());
      for (size_t i = 0; i < l.mask.size(); ++i) {
        const std::string& q = set_->paths[i];
        l.mask[i] = root.empty() || q == root || (q.size() > root.size() && q.starts_with(root) && q[root.size()] == '/');
      }
    }
  }
  Voice v;
  v.p = p;
  v.fade = std::max(0.0, p.fade);
  // 층 0의 첫 동작은 섞을 앞 동작이 없다. 위층은 아래층 위로 스며든다
  v.in = v.fade <= 0 || (p.layer == 0 && l.voices.empty()) ? 1 : 0;
  v.param = p.at[0];
  v.phase = std::clamp(p.start / set_->clips[size_t(p.clips[0])].length, 0.0, 1.0);
  if (v.in >= 1) l.voices.clear();
  else if (l.voices.size() >= 4) l.voices.erase(l.voices.begin());
  l.voices.push_back(v);
  dirty_ = true;
  return true;
}

void GameAnimator::stop(int layer, double fade) {
  if (layer < 0 || layer >= kLayers) return;
  Layer& l = layers_[size_t(layer)];
  if (fade <= 0) l.voices.clear();
  else
    for (Voice& v : l.voices)
      if (v.out <= 0) v.out = fade;
  dirty_ = true;
}
void GameAnimator::param(int layer, double v) {
  if (layer >= 0 && layer < kLayers && !layers_[size_t(layer)].voices.empty()) layers_[size_t(layer)].voices.back().param = v;
}
void GameAnimator::speed(int layer, double v) {
  if (layer >= 0 && layer < kLayers && !layers_[size_t(layer)].voices.empty()) layers_[size_t(layer)].voices.back().p.speed = v;
}
void GameAnimator::weight(int layer, double v) {
  if (layer < 0 || layer >= kLayers) return;
  layers_[size_t(layer)].weight = std::clamp(v, 0.0, 1.0);
  dirty_ = true;
}

void GameAnimator::pick(const Voice& v, int* a, int* b, double* u) const {
  int i = 0;
  while (i + 1 < v.p.count && v.param >= v.p.at[size_t(i + 1)]) ++i;
  const int j = std::min(i + 1, v.p.count - 1);
  const double span = v.p.at[size_t(j)] - v.p.at[size_t(i)];
  *a = v.p.clips[size_t(i)];
  *b = v.p.clips[size_t(j)];
  *u = span > 1e-12 ? std::clamp((v.param - v.p.at[size_t(i)]) / span, 0.0, 1.0) : 0.0;
}
// 클립이 그 자리까지 옮긴 가로 거리
DVec3 GameAnimator::root_at(int clip, double phase) const {
  const AnimSet::Clip& c = set_->clips[size_t(clip)];
  if (c.root < 0) return {};
  JointPose now;
  sample_track(c.tracks[size_t(c.root)], phase * c.length, &now);
  const DVec3 d = set_->root_to * (now.p - c.from.p);
  return {d.x, 0, d.z};
}
DVec3 GameAnimator::take_root() {
  const DVec3 r = root_;
  root_ = {0, 0, 0};
  return r;
}

double GameAnimator::length(const Voice& v) const {
  int a = 0, b = 0;
  double u = 0;
  pick(v, &a, &b, &u);
  return set_->clips[size_t(a)].length * (1 - u) + set_->clips[size_t(b)].length * u;
}

GameAnimator::State GameAnimator::state(int layer) const {
  State s;
  if (layer < 0 || layer >= kLayers || layers_[size_t(layer)].voices.empty()) return s;
  const Voice& v = layers_[size_t(layer)].voices.back();
  int a = 0, b = 0;
  double u = 0;
  pick(v, &a, &b, &u);
  s.clip = u > 0.5 ? b : a;
  s.length = length(v);
  s.time = v.phase * s.length;
  s.weight = v.in * v.out_w * layers_[size_t(layer)].weight;
  s.playing = !v.done && v.out <= 0;
  return s;
}

bool GameAnimator::idle() const {
  if (dirty_) return false;
  for (const Layer& l : layers_)
    for (const Voice& v : l.voices)
      if (!v.done || v.in < 1 || v.out > 0) return false;
  return true;
}

void GameAnimator::advance(double dt, std::vector<AnimEvent>* events) {
  for (int li = 0; li < kLayers; ++li) {
    Layer& l = layers_[size_t(li)];
    int then = -1;
    double then_fade = 0;
    DVec3 went{0, 0, 0};  // 루트 모션: 포즈와 같은 무게로 섞는다
    for (size_t vi = 0; vi < l.voices.size(); ++vi) {
      Voice& v = l.voices[vi];
      const bool top = vi + 1 == l.voices.size();
      if (v.in < 1) v.in = std::min(1.0, v.in + dt / std::max(1e-6, v.fade));
      if (v.out > 0) v.out_w = std::max(0.0, v.out_w - dt / v.out);
      const double w = v.in * v.out_w * l.weight;
      if (v.done || v.p.speed == 0) {
        went = went * (1 - w);
        continue;
      }
      int a = 0, b = 0;
      double u = 0;
      pick(v, &a, &b, &u);
      const int clip = u > 0.5 ? b : a;
      const double from = v.phase, step = dt * v.p.speed / length(v);
      double to = from + step;
      bool end = false;
      if (!v.p.loop && (to >= 1 || to <= 0) && step != 0 && (step > 0 ? to >= 1 : to <= 0)) {
        to = step > 0 ? 1 : 0;
        end = true;
      }
      // 사건: 지나온 구간 (되풀이하면 바퀴마다). 한 번에 너무 많이 돌지 않게 바퀴 수를 막는다
      const auto& ev = set_->clips[size_t(clip)].events;
      if (top && events && !ev.empty()) {
        const double len = set_->clips[size_t(clip)].length, lo = std::min(from, to), hi = std::max(from, to);
        const int first = int(std::floor(lo)), last = std::min(int(std::floor(hi)), first + 8);
        for (int turn = first; turn <= last; ++turn)
          for (const anim::ClipEvent& e : ev) {
            const double at = turn + std::min(e.t / len, v.p.loop ? 1.0 - 1e-9 : 1.0);
            // 앞으로: [from, to), 끝나면 끝도. 뒤로: (to, from]
            const bool hit = step > 0 ? at >= from && (at < to || (end && at <= to)) : at <= from && (at > to || (end && at >= to));
            if (hit) events->push_back({li, clip, e.name});
          }
      }
      v.phase = v.p.loop ? to - std::floor(to) : to;
      if (li == 0 && set_->root_joint >= 0) {
        auto moved = [&](int c) {
          return root_at(c, v.phase) - root_at(c, from) + root_at(c, 1) * (v.p.loop ? std::floor(to) : 0.0);
        };
        DVec3 d = moved(a);
        if (u > 0 && b != a) d = d * (1 - u) + moved(b) * u;
        went = went * (1 - w) + d * w;
      }
      if (end) {
        v.done = true;
        if (top && v.out <= 0) {
          if (events) events->push_back({li, clip, "end"});
          if (v.p.then >= 0) {
            then = v.p.then;
            then_fade = v.p.fade;
          } else if (li > 0) {
            v.out = std::max(1e-3, v.p.fade);
          }
        }
      }
    }
    if (li == 0) root_ = root_ + went;
    // 다 스며든 것 아래는 버리고, 다 나간 것도 버린다
    for (size_t vi = l.voices.size(); vi-- > 1;)
      if (l.voices[vi].in >= 1 && l.voices[vi].out <= 0) {
        l.voices.erase(l.voices.begin(), l.voices.begin() + std::ptrdiff_t(vi));
        break;
      }
    std::erase_if(l.voices, [](const Voice& v) { return v.out > 0 && v.out_w <= 0; });
    if (then >= 0) {
      Play p;
      p.clips[0] = then;
      p.layer = li;
      p.fade = then_fade;
      std::vector<uint8_t> mask = std::move(l.mask);
      play(p);
      l.mask = std::move(mask);
    }
  }
}

void GameAnimator::sample(const Voice& v, std::vector<JointPose>* out, std::vector<uint8_t>* used) const {
  int a = 0, b = 0;
  double u = 0;
  pick(v, &a, &b, &u);
  const AnimSet::Clip& ca = set_->clips[size_t(a)];
  out->assign(set_->rest.begin(), set_->rest.end());
  used->assign(ca.used.begin(), ca.used.end());
  for (const AnimSet::Track& t : ca.tracks) sample_track(t, v.phase * ca.length, &(*out)[size_t(t.joint)]);
  // 이동량은 노드가 옮겨지므로 자세에서는 뺀다
  auto in_place = [&](const AnimSet::Clip& c, std::vector<JointPose>& pose) {
    if (c.root < 0) return;
    DVec3& at = pose[size_t(set_->root_joint)].p;
    const DVec3 d = set_->root_to * (at - c.from.p);
    at = at - set_->root_from * DVec3{d.x, 0, d.z};
  };
  if (v.p.layer == 0) in_place(ca, *out);
  if (u <= 0 || a == b) return;
  const AnimSet::Clip& cb = set_->clips[size_t(b)];
  b_.assign(set_->rest.begin(), set_->rest.end());
  for (const AnimSet::Track& t : cb.tracks) sample_track(t, v.phase * cb.length, &b_[size_t(t.joint)]);
  if (v.p.layer == 0) in_place(cb, b_);
  for (size_t j = 0; j < out->size(); ++j) {
    if (!(*used)[j] && !cb.used[j]) continue;
    (*out)[j] = lerp((*out)[j], b_[j], u);
    (*used)[j] = 1;
  }
}

void GameAnimator::evaluate(std::vector<JointPose>* pose, std::vector<uint8_t>* touched) const {
  const size_t n = set_->paths.size();
  dirty_ = false;
  pose->assign(set_->rest.begin(), set_->rest.end());
  touched->assign(n, 0);
  for (int li = 0; li < kLayers; ++li) {
    const Layer& l = layers_[size_t(li)];
    if (l.voices.empty()) continue;
    // 층 0: 기본자세(또는 앞 동작)에서, 위층: 아래층 결과에서 스며든다
    for (const Voice& v : l.voices) {
      sample(v, &a_, &ua_);
      const double w = v.in * v.out_w * l.weight;
      for (size_t j = 0; j < n; ++j) {
        if (li > 0 && (!ua_[j] || (!l.mask.empty() && !l.mask[j]))) continue;
        if (li == 0 && !ua_[j] && !(*touched)[j]) continue;
        (*pose)[j] = w >= 1 ? a_[j] : lerp((*pose)[j], a_[j], w);
        (*touched)[j] = 1;
      }
    }
  }
}

GameAnim::GameAnim(NodeId id, std::shared_ptr<const AnimSet> set) : root(id), player(std::move(set)) {}
GameAnim::~GameAnim() = default;

}  // namespace prism::editor

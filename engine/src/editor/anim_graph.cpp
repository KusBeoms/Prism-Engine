#include "prism/editor/anim_graph.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace prism::editor {
namespace {

constexpr double kTriggerLife = 0.25;

int state_of(const AnimGraph::Layer& l, const std::string& name) {
  for (size_t i = 0; i < l.states.size(); ++i)
    if (l.states[i].name == name) return int(i);
  return -1;
}

bool holds(const AnimGraph::Cond& c, double v) {
  switch (c.op) {
    case AnimGraph::Op::Greater: return v > c.value;
    case AnimGraph::Op::Less: return v < c.value;
    case AnimGraph::Op::GreaterEqual: return v >= c.value;
    case AnimGraph::Op::LessEqual: return v <= c.value;
    case AnimGraph::Op::Equal: return std::abs(v - c.value) < 1e-9;
    case AnimGraph::Op::NotEqual: return std::abs(v - c.value) >= 1e-9;
  }
  return false;
}

}  // namespace

int AnimGraph::param(std::string_view name) const {
  for (size_t i = 0; i < params.size(); ++i)
    if (params[i].name == name) return int(i);
  return -1;
}

std::shared_ptr<const AnimGraph> compile_graph(const Json& j, const GameAnimator& player, std::string* why) {
  auto bad = [&](std::string s) {
    if (why) *why = std::move(s);
    return nullptr;
  };
  if (!j.is_obj()) return bad("상태 기계가 없음");
  auto g = std::make_shared<AnimGraph>();
  if (const Json& ps = j["params"]; ps.is_arr())
    for (const Json& p : ps.arr()) {
      AnimGraph::Param q;
      q.name = p.str("name");
      const std::string type = p.str("type", "number");
      if (q.name.empty()) return bad("이름이 없는 값이 있음");
      if (g->param(q.name) >= 0) return bad("같은 이름의 값이 둘: " + q.name);
      if (type != "number" && type != "flag" && type != "trigger") return bad("값의 종류는 number, flag, trigger: " + type);
      q.kind = type == "number" ? AnimGraph::Kind::Number : type == "flag" ? AnimGraph::Kind::Flag : AnimGraph::Kind::Trigger;
      const Json& v = p["value"];
      q.value = q.kind == AnimGraph::Kind::Trigger ? 0 : v.is_bool() ? double(v.as_bool()) : v.is_num() ? v.as_num() : 0;
      g->params.push_back(std::move(q));
    }
  auto param = [&](const std::string& name, std::string* e) {
    const int i = g->param(name);
    if (i < 0) *e = "없는 값: " + name;
    return i;
  };
  const Json& ls = j["layers"];
  if (!ls.is_arr() || ls.size() == 0) return bad("층이 하나는 있어야 함");
  if (ls.size() > size_t(GameAnimator::kLayers)) return bad("층은 4개까지");
  const AnimSet& set = player.set();
  std::string e;
  for (const Json& lj : ls.arr()) {
    AnimGraph::Layer l;
    const int li = int(g->layers.size());
    l.name = lj.str("name", li ? "층 " + std::to_string(li) : "온몸");
    int mask = -1;
    if (const std::string m = lj.str("mask"); !m.empty() && li > 0) {
      mask = player.joint(m);
      if (mask < 0) return bad(l.name + ": 클립이 움직이지 않는 관절: " + m);
    }
    const Json& ss = lj["states"];
    if (!ss.is_arr() || ss.size() == 0) return bad(l.name + ": 상태가 하나는 있어야 함");
    for (const Json& sj : ss.arr()) {
      AnimGraph::State s;
      s.name = sj.str("name");
      const std::string at = l.name + "/" + s.name;
      if (s.name.empty() || s.name == "*") return bad(l.name + ": 상태 이름이 비었거나 *");
      if (state_of(l, s.name) >= 0) return bad("같은 이름의 상태가 둘: " + at);
      s.play.layer = li;
      s.play.mask = mask;
      s.play.speed = sj.num("speed", 1);
      s.play.loop = sj.flag("loop", true);
      s.play.restart = true;
      auto clip = [&](const std::string& name) {
        const int c = set.find(name);
        if (c < 0) e = at + ": 없는 클립: " + name;
        return c;
      };
      if (const Json& row = sj["blend"]; row.is_arr() && row.size() > 0) {
        if (row.size() > size_t(GameAnimator::kBlend)) return bad(at + ": 섞을 클립은 8개까지");
        std::vector<std::pair<double, int>> list;
        for (const Json& r : row.arr()) {
          list.push_back({r.num("at", 0), clip(r.str("clip"))});
          if (list.back().second < 0) return bad(e);
        }
        std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        s.play.count = int(list.size());
        for (size_t i = 0; i < list.size(); ++i) {
          s.play.at[i] = list[i].first;
          s.play.clips[i] = list[i].second;
        }
        if (sj.str("by").empty()) return bad(at + ": 섞는 자리를 정할 값(by)이 없음");
        if ((s.by = param(sj.str("by"), &e)) < 0) return bad(at + ": " + e);
      } else if (const std::string name = sj.str("clip"); !name.empty()) {
        if ((s.play.clips[0] = clip(name)) < 0) return bad(e);
      } else if (li == 0) {
        return bad(at + ": 클립을 고른다 (빈 상태는 위층에만)");
      } else {
        s.empty = true;
      }
      if (const std::string by = sj.str("speed_by"); !by.empty() && (s.speed_by = param(by, &e)) < 0) return bad(at + ": " + e);
      l.states.push_back(std::move(s));
    }
    if (const std::string start = lj.str("start"); !start.empty() && (l.start = state_of(l, start)) < 0) return bad(l.name + ": 없는 시작 상태: " + start);
    if (const Json& ts = lj["transitions"]; ts.is_arr())
      for (const Json& tj : ts.arr()) {
        AnimGraph::Edge t;
        const std::string from = tj.str("from", "*"), to = tj.str("to"), at = l.name + "/" + from + " → " + to;
        if (from != "*" && (t.from = state_of(l, from)) < 0) return bad(at + ": 없는 상태: " + from);
        if ((t.to = state_of(l, to)) < 0) return bad(at + ": 없는 상태: " + to);
        t.fade = std::clamp(tj.num("fade", 0.2), 0.0, 10.0);
        if (tj["exit"].is_num()) t.exit = std::clamp(tj.num("exit", 1), 0.0, 1.0);
        if (const Json& cs = tj["when"]; cs.is_arr())
          for (const Json& cj : cs.arr()) {
            AnimGraph::Cond c;
            if ((c.param = param(cj.str("param"), &e)) < 0) return bad(at + ": " + e);
            if (g->params[size_t(c.param)].kind == AnimGraph::Kind::Number) {
              const std::string op = cj.str("op", ">");
              c.op = op == ">" ? AnimGraph::Op::Greater : op == "<" ? AnimGraph::Op::Less : op == ">=" ? AnimGraph::Op::GreaterEqual
                   : op == "<=" ? AnimGraph::Op::LessEqual : op == "==" ? AnimGraph::Op::Equal : AnimGraph::Op::NotEqual;
              if (c.op == AnimGraph::Op::NotEqual && op != "!=") return bad(at + ": 모르는 견주기: " + op);
              c.value = cj.num("value", 0);
            } else if (!cj.flag("is", true)) {
              if (g->params[size_t(c.param)].kind == AnimGraph::Kind::Trigger) return bad(at + ": 방아쇠는 당겨졌는지만 본다");
              c.op = AnimGraph::Op::Less;
            }
            t.when.push_back(c);
          }
        if (t.when.empty() && t.exit < 0) return bad(at + ": 조건도 없고 기다릴 자리(exit)도 없음");
        l.edges.push_back(std::move(t));
      }
    g->layers.push_back(std::move(l));
  }
  return g;
}

GraphRun::GraphRun(std::shared_ptr<const AnimGraph> graph) : graph_(std::move(graph)) {
  for (const AnimGraph::Param& p : graph_->params) values_.push_back(p.value);
  left_.assign(values_.size(), 0);
  now_.assign(graph_->layers.size(), -1);
  last_.assign(now_.size(), 0);
}

void GraphRun::set(int p, double v) {
  if (p < 0 || size_t(p) >= values_.size()) return;
  const AnimGraph::Kind k = graph_->params[size_t(p)].kind;
  values_[size_t(p)] = k == AnimGraph::Kind::Number ? v : v != 0 ? 1 : 0;
  if (k == AnimGraph::Kind::Trigger) left_[size_t(p)] = kTriggerLife;
}

// 섞는 자리와 빠르기를 값에서 넣는다
void GraphRun::feed(GameAnimator& player, int layer) const {
  const AnimGraph::State& s = graph_->layers[size_t(layer)].states[size_t(now_[size_t(layer)])];
  if (s.by >= 0) player.param(layer, values_[size_t(s.by)]);
  if (s.speed_by >= 0) player.speed(layer, std::clamp(s.play.speed * values_[size_t(s.speed_by)], -100.0, 100.0));
}

bool GraphRun::go(GameAnimator& player, int layer, int state, double fade) {
  if (layer < 0 || size_t(layer) >= now_.size() || state < 0 || size_t(state) >= graph_->layers[size_t(layer)].states.size()) return false;
  begun_ = begun_ || now_[size_t(layer)] >= 0;
  const AnimGraph::State& s = graph_->layers[size_t(layer)].states[size_t(state)];
  now_[size_t(layer)] = state;
  last_[size_t(layer)] = 0;
  if (s.empty) {
    player.stop(layer, fade);
    return true;
  }
  GameAnimator::Play p = s.play;
  p.fade = fade;
  player.play(p);
  feed(player, layer);
  return true;
}

void GraphRun::step(GameAnimator& player, double dt) {
  if (!begun_) {
    begun_ = true;
    for (size_t i = 0; i < now_.size(); ++i)
      if (now_[i] < 0) go(player, int(i), graph_->layers[i].start, 0);
  }
  for (size_t li = 0; li < now_.size(); ++li) {
    const AnimGraph::Layer& l = graph_->layers[li];
    const bool empty = l.states[size_t(now_[li])].empty;
    double at = 1;
    if (!empty) {
      const GameAnimator::State s = player.state(int(li));
      at = s.clip < 0 ? 1 : s.time / std::max(1e-9, s.length);
      // 되풀이하는 클립이 한 바퀴를 넘었으면 끝까지 간 것으로 본다
      const double seen = at;
      if (at < last_[li] - 1e-9) at = 1;
      last_[li] = seen;
    }
    for (const AnimGraph::Edge& t : l.edges) {
      if (t.from >= 0 ? t.from != now_[li] : t.to == now_[li]) continue;
      if (t.exit >= 0 && at < t.exit - 1e-9) continue;
      if (!std::all_of(t.when.begin(), t.when.end(), [&](const AnimGraph::Cond& c) { return holds(c, values_[size_t(c.param)]); })) continue;
      for (const AnimGraph::Cond& c : t.when)
        if (graph_->params[size_t(c.param)].kind == AnimGraph::Kind::Trigger) values_[size_t(c.param)] = 0;
      go(player, int(li), t.to, t.fade);
      break;
    }
    if (!l.states[size_t(now_[li])].empty) feed(player, int(li));
  }
  for (size_t i = 0; i < values_.size(); ++i)
    if (graph_->params[i].kind == AnimGraph::Kind::Trigger && values_[i] != 0 && (left_[i] -= dt) <= 0) values_[i] = 0;
}

}  // namespace prism::editor

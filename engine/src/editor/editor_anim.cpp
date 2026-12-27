// prism.anim 플러그인 명령 (C5-1 327–329, 486–491): 애니메이터 만들기, 시각 옮기기, 클립, 타임라인에 놓기·옮기기,
// 트랙 합성 방식, 키 찍기·지우기·보간, 포즈 잡기와 두 뼈 IK, glTF로 내보내기. 자동 키는 run_rules 끝에서 돈다.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <set>
#include <string>

#include "editor_impl.hpp"
#include "prism/editor/anim.hpp"
#include "prism/editor/anim_io.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/geometry.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double r4(double v) { return std::round(v * 10000.0) / 10000.0; }
Json vjson(DVec3 v) {
  const double a[3] = {r4(v.x), r4(v.y), r4(v.z)};
  return Json::numbers(std::begin(a), std::end(a));
}
DVec3 vec3(const Json& j, DVec3 d) {
  if (!j.is_arr() || j.size() != 3) return d;
  return {j[0].as_num(), j[1].as_num(), j[2].as_num()};
}

constexpr const char* kPlugin = "prism.anim";
constexpr const char* kIdProp = R"J("id":{"type":"integer","minimum":1,"title":"애니메이터 노드 (없으면 고른 노드의 애니메이터)"})J";

std::string schema(const char* title, const char* props, const char* extra = "") {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"anim","additionalProperties":false,)J" + extra +
         R"J("properties":{)J" + kIdProp + (props[0] ? "," : "") + props + "}}";
}

DVec3 trs_prop(const xf::Trs& t, anim::Prop p) {
  return p == anim::Prop::Position ? t.position : p == anim::Prop::Rotation ? t.rotation : t.scale;
}

}  // namespace

void Editor::Impl::anim_auto_key() {
  if (!ed.txn_ || ed.txn_->command.rfind("anim.", 0) == 0) return;
  for (auto& d : ed.txn_->scenes) {
    if (d.whole) continue;
    Scene* sc = ed.scene(d.scene);
    if (!sc) continue;
    std::map<NodeId, anim::Animator> anims;
    std::set<NodeId> dirty;
    for (auto& [id, before] : d.before) {
      const Node* n = sc->get(id);
      if (!n || !before.is_obj()) continue;  // 새로 만든 노드는 키를 찍지 않는다
      const Json& bt = before["components"]["transform"];
      if (bt == node_transform(*n)) continue;
      const NodeId root = anim::animator_of(*sc, id);
      if (!root) continue;
      auto it = anims.find(root);
      if (it == anims.end()) it = anims.emplace(root, anim::parse(sc->get(root)->components["animator"])).first;
      anim::Animator& an = it->second;
      if (!an.auto_key) continue;
      const anim::KeyTarget kt = anim::key_target(an);
      if (kt.clip < 0) continue;
      const std::string path = anim::path_of(*sc, root, id);
      Node old;
      old.components = Json::object();
      old.components.set("transform", bt);
      const xf::Trs b = node_trs(old), now = node_trs(*n);
      for (anim::Prop p : {anim::Prop::Position, anim::Prop::Rotation, anim::Prop::Scale})
        if (xf::length(trs_prop(b, p) - trs_prop(now, p)) > 1e-9 &&
            anim::set_key(an.clips[size_t(kt.clip)], path, p, kt.t, trs_prop(now, p), std::nullopt))
          dirty.insert(root);
    }
    for (NodeId root : dirty) sc->set_component(root, "animator", anim::to_json(anims[root]));
  }
}

void Editor::Impl::register_anim_commands() {
  Editor& E = ed;

  // 애니메이터 노드를 찾는다
  auto target = [&E](const Json& a, std::string* why) -> NodeId {
    const Scene& sc = E.scene();
    if (a.has("id")) {
      const NodeId id = NodeId(a.num("id", 0));
      if (!sc.has(id)) {
        *why = "없는 노드: " + std::to_string(id);
        return 0;
      }
      const NodeId r = anim::animator_of(sc, id);
      if (!r) *why = "애니메이터가 없음 (anim.setup으로 만든다)";
      return r;
    }
    for (NodeId s : E.selection())
      if (const NodeId r = anim::animator_of(sc, s)) return r;
    *why = "애니메이터를 찾지 못함 (id를 주거나 애니메이터 아래 노드를 고른다)";
    return 0;
  };
  auto load = [&E](NodeId root) { return anim::parse(E.scene().get(root)->components["animator"]); };
  auto store = [&E](NodeId root, const anim::Animator& an) { E.scene().set_component(root, "animator", anim::to_json(an)); };
  auto show = [&E](NodeId root, const anim::Animator& an) { return anim::apply(E.scene(), root, anim::evaluate(an, an.time)) + anim::apply_morphs(E.scene(), root, an); };
  auto clip_ok = [](const anim::Animator& an, int c) { return c >= 0 && size_t(c) < an.clips.size(); };

  def("anim.setup", "노드를 애니메이터로 만든다: 지금 이 노드와 아래 노드의 변형을 바인드 포즈(기본자세)로 잡고 빈 클립 하나를 둔다",
      schema("애니메이터 만들기",
             R"J("name":{"type":"string","maxLength":80,"default":"동작 1","title":"첫 클립 이름"},
                "length":{"type":"number","exclusiveMinimum":0,"maximum":3600,"default":2,"title":"첫 클립 길이(초)"})J")
          .c_str(),
      [&E](const Json& a) -> Out {
        Scene& sc = E.scene();
        NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection().front());
        if (!sc.has(id)) return err("애니메이터로 만들 노드를 고른다");
        if (sc.get(id)->components["animator"].is_obj()) return err("이미 애니메이터임");
        anim::Animator an;
        an.rest = anim::capture(sc, id);
        an.clips.push_back({a.str("name", "동작 1"), a.num("length", 2), {}});
        sc.set_component(id, "animator", anim::to_json(an));
        E.set_label("애니메이터 만듦: " + sc.get(id)->name);
        Json r = Json::object();
        r.set("id", double(id));
        r.set("joints", double(an.rest.size()));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.info", "애니메이터 상태: 클립(이름·길이·채널·키 시각), 트랙, 지금 시각·보기·길이, 키가 들어갈 클립. "
      "pose를 켜면 지금 포즈(관절마다 값과 기본자세가 아닌지), path를 주면 그 관절의 키",
      schema("애니메이터 상태",
             R"J("pose":{"type":"boolean","default":false,"title":"지금 포즈"},
                "path":{"type":"string","title":"키를 볼 관절 경로"},
                "node":{"type":"integer","minimum":1,"title":"키를 볼 관절 노드"})J", R"J("x-readonly":true,)J")
          .c_str(),
      [&E, target, load](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        const Scene& sc = E.scene();
        const anim::Animator an = load(root);
        Json r = Json::object();
        r.set("id", double(root));
        Json clips = Json::array();
        for (size_t i = 0; i < an.clips.size(); ++i) {
          const anim::Clip& c = an.clips[i];
          Json cj = Json::object();
          cj.set("index", double(i));
          cj.set("name", c.name);
          cj.set("length", r4(c.length));
          cj.set("channels", double(c.channels.size()));
          std::set<double> times;
          size_t keys = 0;
          for (auto& ch : c.channels) {
            keys += ch.keys.size();
            for (auto& k : ch.keys) times.insert(r4(k.t));
          }
          cj.set("keys", double(keys));
          cj.set("key_times", Json::numbers(times.begin(), times.end()));
          Json ev = Json::array();
          for (const anim::ClipEvent& e : c.events) {
            Json o = Json::object();
            o.set("time", r4(e.t));
            o.set("name", e.name);
            ev.push(std::move(o));
          }
          cj.set("events", std::move(ev));
          cj.set("root", c.root);
          clips.push(std::move(cj));
        }
        r.set("clips", std::move(clips));
        Json tracks = Json::array();
        for (const anim::Track& t : an.tracks) {
          Json tj = Json::object();
          tj.set("mode", t.mode);
          Json items = Json::array();
          for (const anim::Placement& p : t.items) {
            Json pj = Json::object();
            pj.set("clip", double(p.clip));
            pj.set("name", p.clip >= 0 && size_t(p.clip) < an.clips.size() ? an.clips[size_t(p.clip)].name : std::string());
            pj.set("start", r4(p.start));
            pj.set("end", r4(an.placement_end(p)));
            items.push(std::move(pj));
          }
          tj.set("items", std::move(items));
          tracks.push(std::move(tj));
        }
        r.set("tracks", std::move(tracks));
        r.set("time", r4(an.time));
        r.set("view", an.view);
        r.set("active", double(an.active));
        r.set("length", r4(an.length()));
        const double rg[2] = {an.range_a, an.range_b};
        r.set("range", Json::numbers(std::begin(rg), std::end(rg)));
        r.set("loop", an.loop);
        r.set("auto_key", an.auto_key);
        r.set("ik", an.ik);
        r.set("autoplay", an.autoplay);
        r.set("joints", double(an.rest.size()));
        const anim::KeyTarget kt = anim::key_target(an);
        Json kj = Json::object();
        kj.set("clip", double(kt.clip));
        kj.set("time", r4(kt.t));
        r.set("key_target", std::move(kj));
        if (a.flag("pose", false)) {
          Json pose = Json::array();
          for (const auto& [path, jp] : anim::evaluate(an, an.time)) {
            Json pj = Json::object();
            pj.set("path", path);
            const xf::Trs t = anim::trs_of(jp);
            pj.set("position", vjson(t.position));
            pj.set("rotation", vjson(t.rotation));
            pj.set("scale", vjson(t.scale));
            pj.set("used", anim::uses(an, path, jp));
            pose.push(std::move(pj));
          }
          r.set("pose", std::move(pose));
        }
        std::string path = a.str("path", "\x01");
        if (a.has("node")) path = anim::path_of(sc, root, NodeId(a.num("node", 0)));
        if (path != "\x01" && kt.clip >= 0) {
          const int ci = an.view == "timeline" ? kt.clip : an.active;
          Json keys = Json::array();
          if (ci >= 0 && size_t(ci) < an.clips.size())
            for (const anim::Channel& ch : an.clips[size_t(ci)].channels) {
              if (ch.path != path) continue;
              for (const anim::Key& k : ch.keys) {
                Json kk = Json::object();
                kk.set("prop", anim::prop_name(ch.prop));
                if (ch.prop == anim::Prop::Morph) kk.set("morph", ch.morph);
                kk.set("t", r4(k.t));
                kk.set("v", vjson(k.v));
                kk.set("interp", k.linear ? "linear" : "ease");
                keys.push(std::move(kk));
              }
            }
          r.set("path", path);
          r.set("keys", std::move(keys));
        }
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.time.set", "재생 헤드를 옮기고 그 시각 포즈를 노드에 보여 준다 (327 미리보기). 되돌리기 기록에 남지 않는다",
      schema("시각 옮기기", R"J("time":{"type":"number","minimum":0,"maximum":100000,"title":"시각(초)"})J", R"J("x-history":false,"required":["time"],)J")
          .c_str(),
      [target, load, store, show](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        an.time = std::max(0.0, a.num("time", 0));
        store(root, an);
        const size_t n = show(root, an);
        Json r = Json::object();
        r.set("time", r4(an.time));
        r.set("moved", double(n));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.set", "애니메이터 설정: 보기(clip·timeline), 키를 찍는 클립, 자동 키, IK, 되풀이, 재생 범위, 기본자세 허용치, 게임이 시작될 때 재생할 클립(autoplay)",
      schema("애니메이터 설정",
             R"J("view":{"type":"string","enum":["clip","timeline"],"title":"보기"},
                "active":{"type":"integer","minimum":0,"title":"키를 찍는 클립"},
                "auto_key":{"type":"boolean","title":"자동 키"},
                "ik":{"type":"boolean","title":"손발 끝 끌면 IK"},
                "loop":{"type":"boolean","title":"되풀이"},
                "range":{"type":"array","items":{"type":"number","minimum":0},"minItems":2,"maxItems":2,"title":"재생 범위(초)"},
                "autoplay":{"type":"string","maxLength":80,"title":"게임이 시작될 때 재생할 클립 이름 (비우면 없음)"},
                "tolerance_deg":{"type":"number","minimum":0,"maximum":45,"title":"기본자세 허용 각(도)"},
                "tolerance_m":{"type":"number","minimum":0,"maximum":1,"title":"기본자세 허용 거리(m)"})J")
          .c_str(),
      [&E, target, load, store, show, clip_ok](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        if (a.has("view")) an.view = a.str("view");
        if (a.has("active")) {
          if (!clip_ok(an, int(a.num("active", 0)))) return err("없는 클립: " + std::to_string(int(a.num("active", 0))));
          an.active = int(a.num("active", 0));
        }
        if (a.has("auto_key")) an.auto_key = a.flag("auto_key", false);
        if (a.has("ik")) an.ik = a.flag("ik", false);
        if (a.has("loop")) an.loop = a.flag("loop", true);
        if (a.has("autoplay")) {
          const std::string name = a.str("autoplay");
          if (!name.empty() && std::none_of(an.clips.begin(), an.clips.end(), [&](const anim::Clip& c) { return c.name == name; })) return err("없는 클립: " + name);
          an.autoplay = name;
        }
        if (a["range"].is_arr()) {
          an.range_a = a["range"][0].as_num();
          an.range_b = a["range"][1].as_num();
        }
        if (a.has("tolerance_deg")) an.tol_deg = a.num("tolerance_deg", 0.5);
        if (a.has("tolerance_m")) an.tol_m = a.num("tolerance_m", 0.001);
        store(root, an);
        if (a.has("view") || a.has("active")) show(root, an);
        E.set_label("애니메이터 설정");
        return ok();
      },
      kPlugin);

  def("anim.rest.set", "지금 포즈를 바인드 포즈(기본자세)로 다시 잡는다. 층 합성에서 '안 쓰는 관절'을 가르는 기준이다",
      schema("기본자세 다시 잡기", "").c_str(),
      [&E, target, load, store](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        an.rest = anim::capture(E.scene(), root);
        store(root, an);
        E.set_label("기본자세 다시 잡음");
        Json r = Json::object();
        r.set("joints", double(an.rest.size()));
        return ok(std::move(r));
      },
      kPlugin);

  // ---------------- 클립

  def("anim.clip.add", "새 클립을 만든다 (copy를 주면 그 클립을 복사). 만든 클립이 키를 찍는 클립이 된다",
      schema("클립 만들기",
             R"J("name":{"type":"string","maxLength":80,"title":"이름"},
                "length":{"type":"number","exclusiveMinimum":0,"maximum":3600,"default":2,"title":"길이(초)"},
                "copy":{"type":"integer","minimum":0,"title":"복사할 클립"})J")
          .c_str(),
      [&E, target, load, store, clip_ok](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        anim::Clip c;
        if (a.has("copy")) {
          const int src = int(a.num("copy", 0));
          if (!clip_ok(an, src)) return err("없는 클립: " + std::to_string(src));
          c = an.clips[size_t(src)];
          c.name += " 복사";
        } else {
          c.length = a.num("length", 2);
        }
        if (a.has("name")) c.name = a.str("name");
        if (c.name.empty()) c.name = "동작 " + std::to_string(an.clips.size() + 1);
        an.clips.push_back(std::move(c));
        an.active = int(an.clips.size()) - 1;
        store(root, an);
        E.set_label("클립 만듦: " + an.clips.back().name);
        Json r = Json::object();
        r.set("clip", double(an.active));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.clip.set", "클립 이름·길이를 바꾼다. root를 켜면 게임에서 그 클립의 가로 이동량으로 캐릭터를 옮긴다 (루트 모션: 벽에 막히고, 자세는 제자리에 남는다)",
      schema("클립 고치기",
             R"J("clip":{"type":"integer","minimum":0,"title":"클립"},
                "name":{"type":"string","minLength":1,"maxLength":80,"title":"이름"},
                "length":{"type":"number","exclusiveMinimum":0,"maximum":3600,"title":"길이(초)"},
                "root":{"type":"boolean","title":"루트 모션 (이동량으로 캐릭터 옮기기)"})J", R"J("required":["clip"],)J")
          .c_str(),
      [&E, target, load, store, clip_ok](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        const int ci = int(a.num("clip", 0));
        if (!clip_ok(an, ci)) return err("없는 클립: " + std::to_string(ci));
        if (a.has("name")) {
          if (an.autoplay == an.clips[size_t(ci)].name) an.autoplay = a.str("name");
          // 상태 기계가 가리키는 이름도 함께
          if (Json g = E.scene().get(root)->components["animgraph"]; g.is_obj()) {
            const std::string old = an.clips[size_t(ci)].name;
            std::function<Json(const Json&)> fix = [&](const Json& v) {
              Json out = v.is_arr() ? Json::array() : Json::object();
              if (v.is_arr())
                for (const Json& e : v.arr()) out.push(fix(e));
              else if (v.is_obj())
                for (const auto& [k, e] : v.obj()) out.set(k, k == "clip" && e.is_str() && e.as_str() == old ? Json(a.str("name")) : fix(e));
              else return v;
              return out;
            };
            E.scene().set_component(root, "animgraph", fix(g));
          }
          an.clips[size_t(ci)].name = a.str("name");
        }
        if (a.has("length")) an.clips[size_t(ci)].length = a.num("length", 1);
        if (a.flag("root", false) && std::none_of(an.clips[size_t(ci)].channels.begin(), an.clips[size_t(ci)].channels.end(), [](const anim::Channel& c) { return c.prop == anim::Prop::Position; }))
          return err("이 클립에는 위치를 움직이는 관절이 없음");
        if (a.has("root")) an.clips[size_t(ci)].root = a.flag("root", false);
        store(root, an);
        E.set_label("클립 고침: " + an.clips[size_t(ci)].name);
        return ok();
      },
      kPlugin);

  def("anim.event.set",
      "클립의 한 시각에 사건을 둔다(발소리, 타격). 게임에서 그 시각을 지나면 스크립트의 onAnimation(name)이 받는다. "
      "같은 시각·이름이면 그대로 두고, remove면 그 시각(0.01초 안)의 사건을 지운다 (name을 주면 그 이름만)",
      schema("클립 사건",
             R"J("clip":{"type":"integer","minimum":0,"title":"클립 (없으면 고른 클립)"},
                "time":{"type":"number","minimum":0,"maximum":3600,"title":"시각(초, 없으면 재생 헤드)"},
                "name":{"type":"string","maxLength":80,"title":"이름"},
                "remove":{"type":"boolean","default":false,"title":"지우기"})J",
             R"J("x-context":["node"],"x-when":{"has":["animator"]},)J")
          .c_str(),
      [&E, target, load, store, clip_ok](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        const anim::KeyTarget kt = anim::key_target(an);
        const int ci = a.has("clip") ? int(a.num("clip", 0)) : kt.clip;
        if (!clip_ok(an, ci)) return err("없는 클립: " + std::to_string(ci));
        const double t = a.has("time") ? a.num("time", 0) : kt.t;
        const std::string name = a.str("name");
        anim::Clip& c = an.clips[size_t(ci)];
        if (a.flag("remove", false)) {
          if (!std::erase_if(c.events, [&](const anim::ClipEvent& e) { return std::abs(e.t - t) <= 0.01 && (name.empty() || e.name == name); }))
            return err("그 시각에 사건이 없음");
        } else {
          if (name.empty()) return err("사건 이름(name)이 있어야 함");
          if (name == "end") return err("end는 동작이 끝났을 때 엔진이 쓰는 이름임");
          if (t > c.length) return err("클립 길이를 넘는 시각");
          if (std::none_of(c.events.begin(), c.events.end(), [&](const anim::ClipEvent& e) { return e.name == name && std::abs(e.t - t) < 1e-4; }))
            c.events.push_back({t, name});
          std::stable_sort(c.events.begin(), c.events.end(), [](const anim::ClipEvent& x, const anim::ClipEvent& y) { return x.t < y.t; });
        }
        const double count = double(c.events.size());
        store(root, an);
        E.set_label((a.flag("remove", false) ? "클립 사건 지움" : "클립 사건 둠: ") + name);
        Json r = Json::object();
        r.set("clip", double(ci));
        r.set("events", count);
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.clip.remove", "클립을 지운다 (타임라인에 놓인 것도 함께)",
      schema("클립 지우기", R"J("clip":{"type":"integer","minimum":0,"title":"클립"})J", R"J("required":["clip"],)J").c_str(),
      [&E, target, load, store, show, clip_ok](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        const int ci = int(a.num("clip", 0));
        if (!clip_ok(an, ci)) return err("없는 클립: " + std::to_string(ci));
        const std::string name = an.clips[size_t(ci)].name;
        an.clips.erase(an.clips.begin() + ci);
        for (anim::Track& t : an.tracks) {
          std::erase_if(t.items, [&](const anim::Placement& p) { return p.clip == ci; });
          for (anim::Placement& p : t.items)
            if (p.clip > ci) --p.clip;
        }
        if (an.active >= ci && an.active > 0) --an.active;
        store(root, an);
        show(root, an);
        E.set_label("클립 지움: " + name);
        return ok();
      },
      kPlugin);

  def("anim.clip.place", "클립을 타임라인 트랙에 놓는다 (488). 끝끼리 snap 초 안이면 자석처럼 붙고, 겹치면 겹친 클립 뒤로 민다. "
      "start가 없으면 그 트랙 끝에 붙인다. 트랙이 모자라면 만든다",
      schema("타임라인에 놓기",
             R"J("clip":{"type":"integer","minimum":0,"title":"클립"},
                "track":{"type":"integer","minimum":0,"maximum":31,"default":0,"title":"트랙 (0이 맨 아래)"},
                "start":{"type":"number","minimum":0,"maximum":100000,"title":"시작(초)"},
                "snap":{"type":"number","minimum":0,"maximum":10,"default":0.2,"title":"붙는 거리(초)"})J", R"J("required":["clip"],)J")
          .c_str(),
      [&E, target, load, store, show, clip_ok](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        const int ci = int(a.num("clip", 0));
        if (!clip_ok(an, ci)) return err("없는 클립: " + std::to_string(ci));
        const int tr = int(a.num("track", 0));
        double start = a.num("start", -1);
        if (start < 0) {
          start = 0;
          if (size_t(tr) < an.tracks.size())
            for (const anim::Placement& p : an.tracks[size_t(tr)].items) start = std::max(start, an.placement_end(p));
        }
        const double at = anim::place(an, tr, ci, start, a.num("snap", 0.2));
        store(root, an);
        if (an.view == "timeline") show(root, an);
        E.set_label("타임라인에 놓음: " + an.clips[size_t(ci)].name);
        Json r = Json::object();
        r.set("track", double(tr));
        r.set("start", r4(at));
        int index = 0;
        for (size_t i = 0; i < an.tracks[size_t(tr)].items.size(); ++i)
          if (std::abs(an.tracks[size_t(tr)].items[i].start - at) < 1e-9 && an.tracks[size_t(tr)].items[i].clip == ci) index = int(i);
        r.set("index", double(index));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.clip.move", "타임라인에 놓인 클립을 옮긴다 (다른 트랙으로도). 자석·밀어내기 규칙은 anim.clip.place와 같다",
      schema("타임라인에서 옮기기",
             R"J("track":{"type":"integer","minimum":0,"title":"지금 트랙"},
                "index":{"type":"integer","minimum":0,"title":"트랙 안 번호"},
                "start":{"type":"number","minimum":0,"maximum":100000,"title":"새 시작(초)"},
                "to_track":{"type":"integer","minimum":0,"maximum":31,"title":"옮길 트랙"},
                "snap":{"type":"number","minimum":0,"maximum":10,"default":0.2,"title":"붙는 거리(초)"})J",
             R"J("required":["track","index","start"],)J")
          .c_str(),
      [&E, target, load, store, show](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        const int tr = int(a.num("track", 0)), ix = int(a.num("index", 0));
        if (size_t(tr) >= an.tracks.size() || size_t(ix) >= an.tracks[size_t(tr)].items.size()) return err("놓인 클립이 없음");
        const int clip = an.tracks[size_t(tr)].items[size_t(ix)].clip;
        const int to = int(a.num("to_track", tr));
        double at;
        if (to == tr) {
          at = anim::place(an, tr, clip, a.num("start", 0), a.num("snap", 0.2), ix);
        } else {
          an.tracks[size_t(tr)].items.erase(an.tracks[size_t(tr)].items.begin() + ix);
          at = anim::place(an, to, clip, a.num("start", 0), a.num("snap", 0.2));
        }
        store(root, an);
        if (an.view == "timeline") show(root, an);
        E.set_label("타임라인에서 옮김");
        Json r = Json::object();
        r.set("track", double(to));
        r.set("start", r4(at));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.clip.unplace", "타임라인에서 클립 하나를 뺀다 (클립은 남는다)",
      schema("타임라인에서 빼기",
             R"J("track":{"type":"integer","minimum":0,"title":"트랙"},"index":{"type":"integer","minimum":0,"title":"트랙 안 번호"})J",
             R"J("required":["track","index"],)J")
          .c_str(),
      [&E, target, load, store, show](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        const int tr = int(a.num("track", 0)), ix = int(a.num("index", 0));
        if (size_t(tr) >= an.tracks.size() || size_t(ix) >= an.tracks[size_t(tr)].items.size()) return err("놓인 클립이 없음");
        an.tracks[size_t(tr)].items.erase(an.tracks[size_t(tr)].items.begin() + ix);
        store(root, an);
        if (an.view == "timeline") show(root, an);
        E.set_label("타임라인에서 뺌");
        return ok();
      },
      kPlugin);

  def("anim.layer.set", "트랙 합성 방식 (489): mix는 관절마다 기본자세가 아닌 트랙끼리 평균, override는 이 트랙이 쓰는 관절을 덮음, "
      "mute는 뺌. 없는 다음 번호를 주면 트랙을 만들고, remove는 트랙을 지운다",
      schema("트랙 합성",
             R"J("track":{"type":"integer","minimum":0,"maximum":31,"title":"트랙"},
                "mode":{"type":"string","enum":["mix","override","mute"],"title":"방식"},
                "remove":{"type":"boolean","default":false,"title":"트랙 지우기"})J", R"J("required":["track"],)J")
          .c_str(),
      [&E, target, load, store, show](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        const size_t tr = size_t(a.num("track", 0));
        if (a.flag("remove", false)) {
          if (tr >= an.tracks.size()) return err("없는 트랙");
          an.tracks.erase(an.tracks.begin() + long(tr));
        } else {
          if (tr > an.tracks.size()) return err("트랙은 차례로 만든다 (다음 번호: " + std::to_string(an.tracks.size()) + ")");
          if (tr == an.tracks.size()) an.tracks.push_back({});
          if (a.has("mode")) an.tracks[tr].mode = a.str("mode");
        }
        store(root, an);
        if (an.view == "timeline") show(root, an);
        E.set_label("트랙 합성 바꿈");
        return ok();
      },
      kPlugin);

  // ---------------- 키

  // 키를 찍을 클립과 그 클립 안 시각
  auto key_at = [clip_ok](const anim::Animator& an, const Json& a, anim::KeyTarget* kt, std::string* why) {
    if (a.has("clip")) {
      const int ci = int(a.num("clip", 0));
      if (!clip_ok(an, ci)) {
        *why = "없는 클립: " + std::to_string(ci);
        return false;
      }
      anim::Animator tmp = an;
      if (a.has("time")) tmp.time = a.num("time", 0);
      const anim::KeyTarget cur = anim::key_target(tmp);
      *kt = {ci, a.has("time") && tmp.view != "timeline" ? tmp.time : (cur.clip == ci ? cur.t : tmp.time)};
      return true;
    }
    anim::Animator tmp = an;
    if (a.has("time")) tmp.time = a.num("time", 0);
    *kt = anim::key_target(tmp);
    if (kt->clip < 0) {
      *why = an.view == "timeline" ? "재생 헤드 아래 클립이 없음" : "키를 찍을 클립이 없음";
      return false;
    }
    return true;
  };

  auto nodes_of = [this, &E](const Json& a, NodeId root) {
    std::vector<NodeId> out;
    for (NodeId id : ids_or_selection(a, "nodes"))
      if (E.scene().is_ancestor(root, id)) out.push_back(id);
    return out;
  };

  def("anim.key.set", "고른 관절(노드)의 지금 값으로 키를 찍는다 (328). 같은 시각 키는 바꾼다. interp로 이 키에서 다음 키까지의 "
      "보간을 고른다 (491: ease 완만-급격-완만, linear 일정). value_from keep이면 값은 두고 보간만 바꾼다",
      schema("키 찍기",
             R"J("nodes":{"type":"array","items":{"type":"integer","minimum":1},"title":"관절 노드 (없으면 고른 것)"},
                "props":{"type":"array","items":{"type":"string","enum":["position","rotation","scale"]},"minItems":1,"maxItems":3,"title":"속성"},
                "time":{"type":"number","minimum":0,"title":"시각 (없으면 재생 헤드)"},
                "clip":{"type":"integer","minimum":0,"title":"클립 (없으면 재생 헤드 아래)"},
                "interp":{"type":"string","enum":["ease","linear"],"title":"보간"},
                "value_from":{"type":"string","enum":["node","keep"],"default":"node","title":"값"})J")
          .c_str(),
      [&E, target, load, store, key_at, nodes_of](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        anim::KeyTarget kt;
        if (!key_at(an, a, &kt, &why)) return err(why);
        const std::vector<NodeId> nodes = nodes_of(a, root);
        if (nodes.empty()) return err("키를 찍을 관절이 없음 (애니메이터 아래 노드를 고른다)");
        std::vector<anim::Prop> props;
        if (a["props"].is_arr()) {
          for (const Json& p : a["props"].arr())
            if (auto pp = anim::prop_of(p.as_str())) props.push_back(*pp);
        } else {
          props = {anim::Prop::Position, anim::Prop::Rotation, anim::Prop::Scale};
        }
        std::optional<bool> linear;
        if (a.has("interp")) linear = a.str("interp") == "linear";
        anim::Clip& clip = an.clips[size_t(kt.clip)];
        size_t n = 0;
        for (NodeId id : nodes) {
          const std::string path = anim::path_of(E.scene(), root, id);
          if (a.str("value_from", "node") == "keep") {
            n += anim::set_interp(clip, path, kt.t, linear.value_or(false));
            continue;
          }
          const xf::Trs t = node_trs(*E.scene().get(id));
          for (anim::Prop p : props) n += anim::set_key(clip, path, p, kt.t, trs_prop(t, p), linear) ? 1 : 0;
        }
        store(root, an);
        E.set_label("키 찍음 (" + std::to_string(nodes.size()) + "개 관절)");
        Json r = Json::object();
        r.set("clip", double(kt.clip));
        r.set("time", r4(kt.t));
        r.set("keys", double(n));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.key.remove", "그 시각 키를 지운다. nodes가 없고 고른 것도 애니메이터 아래가 아니면 그 시각의 모든 관절 키",
      schema("키 지우기",
             R"J("nodes":{"type":"array","items":{"type":"integer","minimum":1},"title":"관절 노드"},
                "time":{"type":"number","minimum":0,"title":"시각 (없으면 재생 헤드)"},
                "clip":{"type":"integer","minimum":0,"title":"클립"})J")
          .c_str(),
      [&E, target, load, store, key_at, nodes_of](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        anim::Animator an = load(root);
        anim::KeyTarget kt;
        if (!key_at(an, a, &kt, &why)) return err(why);
        std::vector<NodeId> nodes = nodes_of(a, root);
        anim::Clip& clip = an.clips[size_t(kt.clip)];
        size_t n = 0;
        if (nodes.empty()) n = anim::remove_keys(clip, "", kt.t);
        for (NodeId id : nodes) {
          const std::string path = anim::path_of(E.scene(), root, id);
          if (path.empty()) {  // 뿌리: 빈 경로는 '모두'와 겹치므로 채널을 직접
            for (anim::Channel& ch : clip.channels)
              if (ch.path.empty()) n += size_t(std::erase_if(ch.keys, [&](const anim::Key& k) { return std::abs(k.t - kt.t) < 1e-4; }));
            std::erase_if(clip.channels, [](const anim::Channel& ch) { return ch.keys.empty(); });
          } else {
            n += anim::remove_keys(clip, path, kt.t);
          }
        }
        if (!n) return err("그 시각에 지울 키가 없음");
        store(root, an);
        E.set_label("키 지움");
        Json r = Json::object();
        r.set("removed", double(n));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.pose.set", "포즈를 잡는다 (486): 관절마다 위치·회전·크기를 주거나, ik로 손발 끝을 world 목표로 끌면 부모(팔꿈치·무릎)와 "
      "조부모(어깨·엉덩이)를 두 뼈 IK로 돌린다. key가 참(없으면 자동 키 설정)이면 바뀐 값으로 키도 찍는다",
      schema("포즈 잡기",
             R"J("items":{"type":"array","maxItems":1000,"title":"관절 값","items":{"type":"object","additionalProperties":false,"required":["node"],
                  "properties":{"node":{"type":"integer","minimum":1},
                    "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},
                    "rotation":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},
                    "scale":{"type":"array","items":{"type":"number","exclusiveMinimum":0},"minItems":3,"maxItems":3}}}},
                "ik":{"type":"object","additionalProperties":false,"required":["node","target"],"title":"두 뼈 IK",
                  "properties":{"node":{"type":"integer","minimum":1,"title":"손발 끝 노드"},
                    "target":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"목표 (월드)"}}},
                "key":{"type":"boolean","title":"키도 찍기"})J")
          .c_str(),
      [&E, target, load, store](const Json& a) -> Out {
        std::string why;
        Scene& sc = E.scene();
        Json probe = Json::object();
        if (a.has("id")) probe.set("id", a["id"]);
        else if (a["ik"].is_obj()) probe.set("id", a["ik"]["node"]);
        else if (a["items"].is_arr() && a["items"].size() > 0) probe.set("id", a["items"][0]["node"]);
        const NodeId root = target(probe, &why);
        if (!root) return err(why);
        std::map<NodeId, xf::Trs> changes;
        if (a["items"].is_arr())
          for (const Json& it : a["items"].arr()) {
            const NodeId id = NodeId(it.num("node", 0));
            if (!sc.has(id) || !sc.is_ancestor(root, id)) return err("애니메이터 아래가 아닌 노드: " + std::to_string(id));
            xf::Trs t = changes.count(id) ? changes[id] : node_trs(*sc.get(id));
            t.position = vec3(it["position"], t.position);
            t.rotation = vec3(it["rotation"], t.rotation);
            t.scale = vec3(it["scale"], t.scale);
            changes[id] = t;
          }
        if (a["ik"].is_obj()) {
          const NodeId end = NodeId(a["ik"].num("node", 0));
          if (!sc.has(end) || !sc.is_ancestor(root, end)) return err("애니메이터 아래가 아닌 노드: " + std::to_string(end));
          auto ik = anim::two_bone_ik(sc, end, vec3(a["ik"]["target"], {0, 0, 0}));
          if (ik.empty()) return err("IK에는 부모와 조부모가 있고 뼈 길이가 0이 아닌 관절이 필요함");
          for (auto& [id, t] : ik)
            if (!sc.is_ancestor(root, id)) return err("IK 뼈가 애니메이터 밖으로 나감");
          for (auto& [id, t] : ik) changes[id] = t;
        }
        if (changes.empty()) return err("바꿀 관절이 없음");
        anim::Animator an = load(root);
        const bool key = a.has("key") ? a.flag("key", false) : an.auto_key;
        anim::KeyTarget kt = anim::key_target(an);
        if (key && kt.clip < 0) return err("키를 찍을 클립이 없음");
        size_t keyed = 0;
        for (auto& [id, t] : changes) {
          const xf::Trs before = node_trs(*sc.get(id));
          Json tr = node_transform(*sc.get(id));
          set_trs(tr, t);
          sc.set_component(id, "transform", std::move(tr));
          if (!key) continue;
          const std::string path = anim::path_of(sc, root, id);
          for (anim::Prop p : {anim::Prop::Position, anim::Prop::Rotation, anim::Prop::Scale})
            if (xf::length(trs_prop(before, p) - trs_prop(t, p)) > 1e-9 || an.clips[size_t(kt.clip)].find(path, p))
              keyed += anim::set_key(an.clips[size_t(kt.clip)], path, p, kt.t, trs_prop(t, p), std::nullopt) ? 1 : 0;
        }
        if (keyed) store(root, an);
        E.set_label(a["ik"].is_obj() ? "IK로 포즈 잡음" : "포즈 잡음");
        Json r = Json::object();
        Json ids = Json::array();
        for (auto& [id, t] : changes) ids.push(double(id));
        r.set("nodes", std::move(ids));
        r.set("keys", double(keyed));
        if (a["ik"].is_obj()) {
          const DVec3 p = node_world(sc, NodeId(a["ik"].num("node", 0))).t;
          r.set("reached", vjson(p));
        }
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.export", "애니메이터 노드와 아래(메시·뼈대 메시 포함)를 클립과 함께 glTF(.gltf/.glb)로 내보낸다 (487). "
      "ease 키가 있는 채널은 1/30초마다 구워 같은 움직임을 남긴다",
      schema("동작 내보내기",
             R"J("path":{"type":"string","minLength":1,"title":"파일 (.gltf .glb)","x-widget":"file","x-save":true},
                "clips":{"type":"array","items":{"type":"integer","minimum":0},"title":"클립 (없으면 모두)"},
                "fps":{"type":"number","minimum":1,"maximum":240,"default":30,"title":"ease 굽기 초당 수"})J",
             R"J("x-history":false,"required":["path"],)J")
          .c_str(),
      [&E, target, load, clip_ok](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        const anim::Animator an = load(root);
        std::vector<int> clips;
        if (a["clips"].is_arr()) {
          for (const Json& c : a["clips"].arr()) {
            if (!clip_ok(an, int(c.as_num()))) return err("없는 클립: " + std::to_string(int(c.as_num())));
            clips.push_back(int(c.as_num()));
          }
        } else {
          for (size_t i = 0; i < an.clips.size(); ++i) clips.push_back(int(i));
        }
        AnimExportStats st;
        std::string error;
        if (!export_anim_gltf(E.scene(), root, an, clips, a.str("path"), a.num("fps", 30), &st, &error)) return err(error);
        E.notify("info", "동작 내보냄: " + std::filesystem::path(a.str("path")).filename().string() + " (클립 " +
                             std::to_string(st.clips) + "개, 노드 " + std::to_string(st.nodes) + "개)", "anim.export", root);
        Json r = Json::object();
        r.set("nodes", double(st.nodes));
        r.set("meshes", double(st.meshes));
        r.set("skins", double(st.skins));
        r.set("clips", double(st.clips));
        r.set("channels", double(st.channels));
        return ok(std::move(r));
      },
      kPlugin);
}

}  // namespace prism::editor

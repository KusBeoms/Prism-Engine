// 소리 명령 (C5-1 343·344, 플러그인 prism.audio).
//  - 소리 놓기는 scene.create {shape:"sound"} (sound 컴포넌트가 붙은 빈 노드), 값은 scene.set sound.
//  - audio.play·audio.stop: 에디터 안에서 듣기 (기록에 남지 않는다). 플레이를 시작하면 autoplay 소리가 저절로 돈다.
//  - audio.info: 소리 노드마다 재생 중인지, 지금 듣는 자리에서 크기·좌우·거리. audio.clip.check: 파일을 읽어 본다.
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "editor_impl.hpp"
#include "prism/editor/audio.hpp"
#include "prism/editor/geometry.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

constexpr const char* kPlugin = "prism.audio";

std::string schema(const char* title, const char* props, const char* extra = "") {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"audio","additionalProperties":false,)J" + extra +
         R"J("properties":{)J" + props + "}}";
}

double r3(double v) { return std::round(v * 1000.0) / 1000.0; }

}  // namespace

void Editor::audio_tick() {
  audio::Listener l;
  l.pos = view_eye;
  l.right = xf::length(view_right) > 1e-9 ? view_right * (1.0 / xf::length(view_right)) : DVec3{1, 0, 0};
  audio_->update(scene(), l);
}

void Editor::Impl::register_audio_commands() {
  Editor& E = ed;

  // ids (없으면 고른 것) 가운데 sound가 붙은 노드. all이면 씬의 모든 소리
  auto sources = [this, &E](const Json& a, bool all) {
    std::vector<NodeId> out;
    const Scene& sc = E.scene();
    if (all) {
      for (const auto& [id, n] : sc.nodes())
        if (n.components["sound"].is_obj()) out.push_back(id);
      return out;
    }
    for (NodeId id : ids_or_selection(a, "ids"))
      for (NodeId x : sc.subtree(id))
        if (const Node* n = sc.get(x); n && n->components["sound"].is_obj() &&
                                        std::find(out.begin(), out.end(), x) == out.end())
          out.push_back(x);
    return out;
  };

  def("audio.play", "소리 노드를 처음부터 재생한다 (344). ids가 없으면 고른 노드(아래 포함)의 소리, all이면 씬의 켜진 소리 모두. "
      "듣는 자리는 3D 뷰 카메라. 기록에 남지 않는다",
      schema("소리 재생",
             R"J("ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"소리 노드"},
                "all":{"type":"boolean","default":false,"title":"모두"})J", R"J("x-history":false,)J")
          .c_str(),
      [&E, sources](const Json& a) -> Out {
        const std::vector<NodeId> ids = sources(a, a.flag("all", false));
        if (ids.empty()) return err("재생할 소리가 없음 (scene.create {\"shape\":\"sound\"}로 놓거나 소리 노드를 고른다)");
        Json started = Json::array(), failed = Json::array();
        for (NodeId id : ids) {
          const audio::Spec sp = audio::spec_of(E.scene().get(id)->components["sound"]);
          if (!sp.enabled) continue;
          std::string why;
          if (E.audio().play(id, sp, &why)) started.push(double(id));
          else {
            Json f = Json::object();
            f.set("id", double(id));
            f.set("error", why);
            failed.push(std::move(f));
            E.notify("warn", why, "audio", id);
          }
        }
        E.audio_tick();
        if (started.size() == 0 && failed.size() > 0) return err(failed[0].str("error"));
        Json r = Json::object();
        r.set("playing", std::move(started));
        r.set("failed", std::move(failed));
        r.set("device", E.audio().device_open());
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.stop", "소리를 멈춘다 (344). ids가 없고 고른 노드에도 소리가 없으면 모두",
      schema("소리 멈춤",
             R"J("ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"소리 노드"},
                "all":{"type":"boolean","default":false,"title":"모두"})J", R"J("x-history":false,)J")
          .c_str(),
      [&E, sources](const Json& a) -> Out {
        std::vector<NodeId> ids = a.flag("all", false) ? std::vector<NodeId>{} : sources(a, false);
        size_t n = 0;
        if (ids.empty()) {
          n = E.audio().voices().size();
          E.audio().stop_all();
        } else {
          for (NodeId id : ids)
            if (E.audio().playing(id)) {
              E.audio().stop(id);
              ++n;
            }
        }
        Json r = Json::object();
        r.set("stopped", double(n));
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.set", "소리 전체 크기 (모든 소리에 곱한다). 기록에 남지 않는다",
      schema("소리 전체 크기", R"J("master":{"type":"number","minimum":0,"maximum":4,"title":"전체 크기"})J",
             R"J("x-history":false,"required":["master"],)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        E.audio().set_master(a.num("master", 1));
        Json r = Json::object();
        r.set("master", E.audio().master());
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.info", "소리 상태: 장치가 열렸는지, 전체 크기, 듣는 자리, 소리 노드마다 값과 재생 중인지·지금 들리는 크기·좌우(-1 왼쪽, 1 오른쪽)·거리",
      schema("소리 상태", "", R"J("x-readonly":true,)J").c_str(),
      [&E](const Json&) -> Out {
        E.audio_tick();
        const Scene& sc = E.scene();
        const audio::Listener l = E.audio().listener();
        std::map<NodeId, audio::VoiceInfo> playing;
        for (const audio::VoiceInfo& v : E.audio().voices()) playing[v.id] = v;
        Json r = Json::object();
        r.set("device", E.audio().device_open());
        r.set("rate", double(E.audio().device_rate()));
        r.set("master", E.audio().master());
        Json lj = Json::array();
        for (double x : {l.pos.x, l.pos.y, l.pos.z}) lj.push(r3(x));
        r.set("listener", std::move(lj));
        Json list = Json::array();
        size_t count = 0;
        for (const auto& [id, n] : sc.nodes()) {
          if (!n.components["sound"].is_obj()) continue;
          if (++count > 1000) break;
          const audio::Spec sp = audio::spec_of(n.components["sound"]);
          Json s = Json::object();
          s.set("id", double(id));
          s.set("name", n.name);
          s.set("clip", sp.clip);
          s.set("volume", sp.volume);
          s.set("loop", sp.loop);
          s.set("min_distance", sp.min_distance);
          s.set("max_distance", sp.max_distance);
          s.set("enabled", sp.enabled);
          s.set("autoplay", sp.autoplay);
          const DVec3 p = node_world(sc, id).t;
          const double d = xf::length(p - l.pos);
          s.set("distance", r3(d));
          auto it = playing.find(id);
          s.set("playing", it != playing.end() && it->second.playing);
          s.set("gain", r3(it != playing.end() ? it->second.gain : sp.volume * audio::attenuation(sp, d)));
          if (it != playing.end()) {
            s.set("pan", r3(it->second.pan));
            s.set("time", r3(it->second.time));
            s.set("length", r3(it->second.length));
          }
          list.push(std::move(s));
        }
        r.set("sources", std::move(list));
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.clip.check", "소리 파일(.wav)이나 내장 소리(tone:440·noise·hum·chime)를 읽어 본다: 길이·표본율·채널",
      schema("소리 파일 확인", R"J("clip":{"type":"string","minLength":1,"maxLength":1024,"title":"소리"})J",
             R"J("x-readonly":true,"required":["clip"],)J")
          .c_str(),
      [](const Json& a) -> Out {
        std::string why;
        const auto pcm = audio::load_clip(a.str("clip"), &why);
        if (!pcm) return err(why);
        Json r = Json::object();
        r.set("seconds", r3(pcm->seconds()));
        r.set("rate", double(pcm->rate));
        r.set("channels", double(pcm->channels));
        return ok(std::move(r));
      },
      kPlugin);
}

}  // namespace prism::editor

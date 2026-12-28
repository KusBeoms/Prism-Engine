// 변경 묶음(editor-app 토픽): 에디터 상태에서 바뀐 것이 있으면 지금 상태를 JSON 한 줄로, 없으면 빈 글.
// 웹(prism_changes, WASM 내보내기)과 네이티브 호스트(prism_editor_host)가 같이 쓴다. 페이지가 프레임마다 한 번 부른다.
// 담는 것: 씬 고침 번호, 연 씬, 씬 수, 고른 노드와 도시, 되돌리기 위치·길이, 마지막 알림 번호, 저장 안 함, 에셋 목록 번호, 명령 목록 번호.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "prism/editor/editor.hpp"
#include "prism/kernel/commands.hpp"

namespace prism::viewer {

class ChangeStamp {
public:
  const std::string& next(editor::Editor& ed) {
    State now;
    now.active = ed.active_scene();
    if (auto* sc = ed.scene(now.active)) now.revision = sc->revision();
    for (const auto& n : ed.scene_order()) now.scenes += n + '\n';
    now.selection = ed.selection();
    now.city = ed.city_selected();
    now.pos = ed.history_pos();
    now.size = ed.history().size();
    now.log = ed.log().empty() ? 0 : ed.log().back().seq;
    now.dirty = ed.dirty();
    now.assets = ed.asset_revision();
    now.commands = ed.kernel().commands().revision();
    if (now == last_) {
      out_.clear();
      return out_;
    }
    out_ = "{\"revision\":" + std::to_string(now.revision) + ",\"active\":" + json_quote(now.active) +
           ",\"scenes\":" + std::to_string(ed.scene_order().size()) + ",\"selection\":[";
    for (size_t i = 0; i < now.selection.size(); ++i) out_ += (i ? "," : "") + std::to_string(now.selection[i]);
    out_ += std::string("],\"city\":") + (now.city ? "true" : "false") + ",\"history\":{\"position\":" + std::to_string(now.pos) + ",\"size\":" + std::to_string(now.size) +
            "},\"log\":" + std::to_string(now.log) + ",\"assets\":" + std::to_string(now.assets) + ",\"commands\":" + std::to_string(now.commands) + ",\"dirty\":" + (now.dirty ? "true" : "false") + "}";
    last_ = std::move(now);
    return out_;
  }

private:
  struct State {
    uint64_t revision = ~0ull, log = 0, assets = 0, commands = 0;
    size_t pos = 0, size = 0;
    std::string active, scenes;
    std::vector<editor::NodeId> selection;
    bool dirty = false, city = false;
    bool operator==(const State&) const = default;
  };
  State last_;
  std::string out_;
};

}  // namespace prism::viewer

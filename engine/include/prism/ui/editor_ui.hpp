// 에디터 화면: Dear ImGui로 그린 패널들. 모든 버튼·메뉴·단축키는 에디터 명령(Editor::run)을 부른다.
// 그래서 사람이 누른 것과 MCP로 AI가 부른 것이 같은 명령, 같은 기록, 같은 검사를 지난다.
//
// 패널: 메뉴 막대, 아웃라이너(노드 나무), 인스펙터(컴포넌트·스키마 칸), 기록, 알림, MCP, 플러그인,
//       도움말, 설정(단축키 포함), 상태 막대, 명령 팔레트(Ctrl+K), 오른쪽 클릭 메뉴, 확인 창, 잠깐 뜨는 알림.
// 판: 네이티브(Vulkan)와 웹(WebGPU) 모두 같은 코드다. 앱은 ImGui 입력만 채우고 draw()를 부른다.
#pragma once

#include <imgui.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/editor.hpp"
#include "prism/ui/view_camera.hpp"

namespace prism::ui {

using editor::Json;
using editor::NodeId;

// 스키마로 입력 칸 하나를 그린다. 값이 바뀐 프레임에 true.
// active: 끌기처럼 이어지는 입력이 시작/끝난 때를 알린다 (기록 하나로 묶을 때 쓴다).
struct FieldEvents {
  bool changed = false;
  bool activated = false;    // 이 프레임에 입력을 잡기 시작함
  bool deactivated = false;  // 이 프레임에 입력을 놓음
};
FieldEvents schema_field(const char* label, const Json& schema, Json& value, bool mixed = false);
// 객체 스키마의 모든 칸 (명령 인자 폼, 설정)
bool schema_form(const Json& schema, Json& value, std::map<std::string, std::vector<editor::SchemaIssue>>* issues = nullptr);

class EditorUi {
public:
  explicit EditorUi(editor::Editor& editor);
  ~EditorUi();
  EditorUi(const EditorUi&) = delete;
  EditorUi& operator=(const EditorUi&) = delete;

  // ImGui::NewFrame()과 ImGui::Render() 사이에 부른다. 화면 크기는 io.DisplaySize.
  void draw();
  // 패널이 덮지 않은 가운데 3D 뷰 자리 (draw 뒤에 맞는 값)
  ViewRect view() const { return view_; }
  // 3D 뷰의 오른쪽 클릭·끌기를 UI가 쓰지 않을 때 true (앱이 카메라를 돌려도 됨)
  bool view_hovered() const { return view_hovered_; }

  // 노드의 세계 위치를 화면 좌표로 (AI 표시를 뷰포트에 그릴 때). 없으면 목록으로만 보인다.
  std::function<bool(NodeId, float* sx, float* sy)> project;
  // 단축키를 명령으로 보내기 전에 3D 뷰에 묻는다 (참이면 뷰가 썼다)
  std::function<bool(const std::string& key)> key_filter;
  // 3D 뷰가 오른쪽 버튼을 쓰는 중이면 참 (오른쪽 클릭 메뉴를 열지 않는다)
  std::function<bool()> busy;
  // 에디터 좌표 (0,0,0)의 월드 자리: 인스펙터의 셀 번호·월드 좌표 줄에 쓴다
  DVec3 world_origin{0, 0, 0};

  // --- 앱·테스트가 부르는 동작 (화면에서 누르는 것과 같은 길) ---
  // 단축키 하나 ("Ctrl+Z" 꼴). 명령이 있으면 돌리고 true.
  bool press_key(std::string_view key);
  // 명령을 부른다: 인자가 필요하면 폼을 열고, 되돌리기 어려우면 확인 창을 연다.
  // 바로 돌았으면 결과, 아니면 null.
  Json invoke(std::string_view command, const Json& args = Json::object());
  void open_palette(std::string query = {});
  void close_popups();
  void open_help(std::string command = {});
  void show_panel(std::string_view name, bool shown);
  bool panel_shown(std::string_view name) const;

  // 테스트가 보는 상태
  bool palette_open() const { return palette_open_; }
  const std::string& form_command() const { return form_cmd_; }
  const std::string& confirm_command() const { return confirm_cmd_; }
  bool confirm(bool yes);  // 확인 창의 "실행"/"취소"
  bool submit_form();      // 인자 폼의 "실행"
  Json& form_args() { return form_args_; }
  const std::string& form_error() const { return form_error_; }
  size_t toasts() const { return toasts_.size(); }
  const std::string& help_command() const { return help_cmd_; }

  // 키 이름 만들기: ImGui 키 + 수정키 → "Ctrl+Shift+D" (못 만들면 빈 문자열)
  static std::string key_name(ImGuiKey key, bool ctrl, bool shift, bool alt);

private:
  void register_commands();
  void handle_shortcuts();
  void draw_menu();
  void draw_outliner();
  void draw_node(const Json& node);
  void draw_inspector();
  void draw_transform_extras(const Json& info);
  void draw_bottom();
  void draw_history();
  void draw_log();
  void draw_mcp();
  void draw_plugins();
  void draw_help();
  void draw_settings();
  void draw_status();
  void draw_palette();
  void draw_form();
  void draw_confirm();
  void draw_context_menu();
  void draw_toasts();
  void draw_ai_overlay();
  bool command_item(const std::string& name, const char* label = nullptr, bool menu = true);
  void tooltip_for(const std::string& command);
  void select_node(NodeId id, bool add = false);
  void pump_log();
  Json run(std::string_view name, const Json& args = Json::object());

  editor::Editor& ed_;
  ViewRect view_;
  bool view_hovered_ = false;
  std::map<std::string, bool, std::less<>> panels_;
  std::string bottom_tab_ = "history";

  bool palette_open_ = false, palette_focus_ = false;
  std::string palette_query_;
  int palette_cursor_ = 0;

  std::string form_cmd_;
  Json form_args_;
  std::string form_error_;
  bool form_open_ = false;

  std::string confirm_cmd_;
  Json confirm_args_;
  std::string confirm_reason_;
  bool confirm_open_ = false;

  bool context_open_ = false;
  Json context_cmds_;

  std::string help_cmd_;
  std::string help_text_;
  bool help_focus_ = false;

  std::string add_component_query_;
  std::string keymap_capture_;  // 키를 받는 중인 명령
  std::string keymap_message_;
  bool editing_ = false;          // 인스펙터 끌기 중 (기록 하나로 묶는 중)

  struct Toast {
    std::string level, message;
    NodeId node = 0;
    double until = 0;
  };
  std::vector<Toast> toasts_;
  uint64_t log_seen_ = 0;
  double time_ = 0;
};

}  // namespace prism::ui

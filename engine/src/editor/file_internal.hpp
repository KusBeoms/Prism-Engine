// 파일 명령끼리만 쓰는 것 (editor_file_commands.cpp, project_file.cpp)
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "prism/editor/editor.hpp"

namespace prism::editor::file {

bool is_project_path(const std::string& path);  // .prism
bool same_file(const std::string& a, const std::string& b);
Json scene_file(const Json& scene);  // Scene::to_json → .pscene 꼴
// .pscene 꼴 → Scene::from_json 꼴. 옛 형식이면 *from에 그 버전
bool scene_from_file(const Json& j, Json* scene, int* from, std::string* error);
std::string unique_scene_name(Editor& E, const std::string& want);
uint64_t scene_content_hash(const Scene& sc);
// 씬이 가리키는 소리·하늘 그림 가운데 dir 아래에 있는 것의 파일 이름
std::vector<std::string> media_under(Json scene, const std::string& dir);

}  // namespace prism::editor::file

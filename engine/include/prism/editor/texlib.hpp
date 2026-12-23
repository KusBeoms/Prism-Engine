// 온라인 재질 라이브러리 (texlib): Hugging Face 데이터셋에 모아 둔 CC0 PBR 재질을 미리보기로 보고, 고르면 원본을 받아 재질로 만든다.
// 데이터셋 구조 (kusbeoms/prism-material-library):
//   material-index.jsonl   한 줄에 재질 하나: id, name, category("큰/중간/작은"), tags, source(출처 페이지),
//                          textures{baseColor[], normalOpenGL[], packedARM[], roughness[], ambientOcclusion[], height[]} (경로는 <id>/…)
//   manifest.json          출처 목록: 재질마다 작가, 파일마다 바이트 수·MD5. 엔진은 받을 크기를 보이려고 바이트 수만 읽는다
//   previews/<id>.jpg      256픽셀 미리보기 (tools/texlib/make_previews.py가 만든다). 없으면 바탕색 그림을 미리보기로 쓴다.
// 받은 파일은 캐시 폴더 <작업 폴더>/assets/texlib/<id>/에 두고, 재질(.pmat)은 그 파일을 상대 경로로 가리킨다.
// 내려받기는 메인 루프를 막지 않는다: 네이티브는 일꾼 스레드 넷까지가 curl 프로그램을 부르고, 웹은 브라우저 fetch를 쓴다.
// 끝난 내려받기는 poll()이 메인 스레드에서 넘겨준다 (명령·에디터 프레임이 부른다).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace prism::editor {

inline constexpr const char* kTexlibDefaultBase = "https://huggingface.co/datasets/kusbeoms/prism-material-library/resolve/main/";

struct TexlibEntry {
  std::string id, name, category, source;
  std::vector<std::string> tags;
  // 데이터셋 안 경로 (없으면 빈 글)
  std::string base, normal, arm, roughness, ao, height;
};

// 데이터셋 안 경로로 써도 되는가: 영문·숫자·_ . - / 만, "..", 빈 마디, 맨 앞 / 없음
bool texlib_safe_path(std::string_view path);
bool texlib_safe_id(std::string_view id);
// material-index.jsonl 내용을 읽는다. 틀린 줄·안전하지 않은 경로는 건너뛴다 (건너뛴 줄 수를 skipped에).
std::vector<TexlibEntry> texlib_parse_index(std::string_view jsonl, int* skipped = nullptr);
// manifest.json에서 데이터셋 안 경로(<id>/<파일>) → 바이트 수. 읽지 못하면 비어 있다
std::map<std::string, uint64_t, std::less<>> texlib_parse_sizes(std::string_view manifest);
// 기본 주소로 쓸 수 있는가 (https:// 또는 file://, 끝은 /)
bool texlib_base_ok(std::string_view base);

// 파일 내려받기 (메인 루프를 막지 않음). 끝난 것은 poll()로 받는다.
class Downloader {
public:
  Downloader();
  ~Downloader();
  Downloader(const Downloader&) = delete;
  Downloader& operator=(const Downloader&) = delete;

  struct Done {
    uint64_t ticket = 0;
    bool ok = false;
    std::string dest, error;
  };
  // url을 받아 dest에 쓴다 (dest 폴더는 만든다). 다 받은 뒤에만 dest가 생긴다.
  uint64_t start(const std::string& url, const std::string& dest);
  std::vector<Done> poll();
  size_t pending() const;
  // 이 빌드가 내려받을 수 있는가 (네이티브는 curl 프로그램이 있어야 한다)
  static bool available();

  struct State;

private:
  std::shared_ptr<State> state_;
};

}  // namespace prism::editor

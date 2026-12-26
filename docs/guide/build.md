# 빌드하고 실행하기

처음 `cmake`를 돌릴 때 ImGui 소스(`v1.93.1-docking`)를 받으므로 인터넷이 필요하다(받아 둔 폴더는 `-DPRISM_IMGUI_DIR=`). 게임 스크립트를 돌리는 QuickJS-ng(MIT, `v0.18.0`)도 이때 받는다.

## macOS (Apple Silicon)

```sh
xcode-select --install   # 처음 한 번
brew install cmake ninja rust molten-vk vulkan-loader vulkan-headers vulkan-validationlayers spirv-tools sdl3
cargo install naga-cli --version 31.0.1 --locked   # WGSL 셰이더를 SPIR-V로 바꾼다
cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix)"
cmake --build build/mac

# 뷰어와 엔진은 Metal로 돈다. 아래는 PRISM_GPU=vulkan과 Vulkan 검사를 돌릴 때만 필요하다
# Vulkan 로더가 MoltenVK와 검증 레이어를 찾게 한다(터미널을 새로 열면 다시)
export VK_DRIVER_FILES="$(brew --prefix)/etc/vulkan/icd.d/MoltenVK_icd.json"
export VK_LAYER_PATH="$(brew --prefix)/share/vulkan/explicit_layer.d"
export DYLD_FALLBACK_LIBRARY_PATH="$(brew --prefix)/lib"

./build/mac/engine/apps/viewer/prism_viewer
ctest --test-dir build/mac --output-on-failure   # 검사(삼각형·장면·화면 표시·뷰어·에디터 화면·커널·kit·도시)
```

에디터 화면 글꼴은 맥 기본 한글 글꼴(Apple SD Gothic Neo)을 쓴다. 다른 글꼴은 `PRISM_FONT=<.ttf 경로>`로 고른다.
화면 크기는 설정 탭의 `ui_scale`(바로 반영). 검증 레이어를 못 찾으면 뷰어는 검증 없이 그대로 뜬다. CI(`native.yml`의 macos 작업)가 Apple Silicon에서 같은 단계를 돈다.

## 웹 (크롬)

```sh
# Emscripten 4.0.10 이상(CI는 7.0.5)
git clone https://github.com/emscripten-core/emsdk.git ~/emsdk
~/emsdk/emsdk install 7.0.5 && ~/emsdk/emsdk activate 7.0.5 && source ~/emsdk/emsdk_env.sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release
# 한글 글꼴(나눔고딕, OFL)은 깔린 것을 찾고, 없으면 빌드가 고정한 판을 받아 wasm 옆에 넣는다
cmake --build build/web   # 다른 글꼴은 -DPRISM_WEB_FONT=<.ttf 경로>
python3 -m http.server 8080 --directory build/web/engine/apps/viewer
```

크롬에서 `http://localhost:8080`을 연다(WebGPU는 크롬 113 이상에서 기본으로 켜져 있다). 같은 C++ 코드가 캔버스에 씬과 성능·알림 디버그 화면을 그린다(처음에는 빈 씬이고, `?check`를 붙이면 예시 도시를 놓고 검사한다).
주소 끝에 `?edit-panels`를 붙이면 예전 ImGui 편집 패널이 뜬다(한글 입력기 조합은 안 된다).

에디터 브라우저 판(편집은 여기서):

```sh
cd editor-app && npm install
npm run build:web     # dist/web = 에디터 페이지 + engine/에 위 웹 빌드의 prism_viewer.js·.wasm (아무 정적 서버로 올린다)
npm run serve:web     # 시험: http://127.0.0.1:8040/ (엔진 폴더는 인자나 PRISM_ENGINE_DIR)
```

Electron 창과 같은 코드라 창·명령·되돌리기·MCP가 같다. 파일 열기는 파일 고르기(씬과 에셋 파일을 함께), 저장은 내려받기이고, 배치는 브라우저에 남는다.
페이지의 `window.prismModule`이 C++ 명령 API를 내보내고, `editor/native-bridge.ts`의 `registerNativeCommands`가 그 명령(`viewer.camera.get/set/reset`, `viewer.stats`)을 에디터 명령 등록부와 MCP 도구에 올린다.

## C++ MCP 서버 (`prism_mcp`)

같은 빌드에 화면 없는 에디터 코어 `prism_mcp`가 들어 있다. Claude Desktop이나 Claude Code의 MCP 설정에 실행 파일 경로를 넣으면,
에디터 명령(노드 만들기·지우기·복제·값 바꾸기, 실행 취소, 명령 찾기, 인스펙터, 플러그인 관리, 도움말 등 60여 개)이 같은 이름의 도구가 된다.

```sh
./build/mac/engine/apps/mcp/prism_mcp              # stdio MCP 서버 (localhost 전용, 네트워크 포트를 열지 않음)
./build/mac/engine/apps/mcp/prism_mcp --readonly   # AI는 읽기만
./build/mac/engine/apps/mcp/prism_mcp --docs       # 모든 명령 문서(마크다운)
./build/mac/engine/apps/mcp/prism_mcp --render     # 창 없이 3D 뷰를 그려 카메라·스크린샷 도구도 쓴다 (Vulkan 장치 필요, 없으면 그리지 않고 켜진다)
```

AI가 바꾼 것은 사람과 같은 실행 취소 기록에 남는다(`edit_undo`). 새 C++ 플러그인은 `plugin.scaffold`(또는 `engine/plugins/_template` 복사)로 만든다.

## 게임 플레이어 (`prism_app`)

[앱으로 내보내기](export.md)가 쓰는 실행 파일이다. 맥은 Metal, 윈도우·리눅스는 Vulkan으로 3D 화면을 그리고, 그 위에 투명한 웹뷰로 HTML·CSS·JS 2D 화면을 겹친다. 에디터와 MCP는 들어 있지 않다.

```sh
./build/mac/engine/apps/app/prism_app 게임.prism         # 프로젝트를 게임으로 켠다
./build/mac/engine/apps/app/prism_app --ui ~/my-ui/index.html
./build/mac/engine/apps/app/prism_app --screens ~/game/city.assets/ui   # 에디터 2D 화면 작업대가 씬 옆에 저장한 화면들
./build/mac/engine/apps/app/prism_app 게임.prism --frames 200 --png 사진.png --report 결과.json   # 검사
```

배포용은 `node tools/build-player.mjs`로 만든다(CMake `-DPRISM_PLAYER=ON`: SDL3를 안에 넣고, 테스트와 이 컴퓨터의 경로를 뺀다).

페이지에서는 `prism.call('viewer.camera.reset')`으로 에디터·MCP와 같은 엔진 명령을 부르고(이름·인자 자동완성, 타입은 `engine/apps/app/ui/prism.d.ts`), `prism.on('frame', fn)`으로 FPS 같은 프레임 정보를, `prism.on('state', fn)`으로 게임 상태 값(`ui.state.set`)을 받는다.
2D 화면 목록은 `ui` 플러그인([`engine/plugins/ui`](../../engine/plugins/ui/README.md))이 들고 있다. 앱은 `--ui` 페이지를 "main" 화면으로 더하고, 보이는 화면을 웹뷰에 띄운다. 에디터의 "2D 화면" 창과 MCP(`ui_screen_add`, `ui_screen_show` 등)가 같은 명령으로 화면을 더하고 보이거나 숨긴다.
단추·입력 칸과 `data-prism-ui`가 붙은 요소만 마우스를 받고, 나머지 자리는 3D 화면이 받는다(끌어서 돌리기, 휠로 당기기).
맥의 투명 배경은 애플의 비공개 설정(`drawsBackground`)을 쓴다. 앞으로 macOS가 바뀌면 배경이 흰색이 될 수 있다. 윈도우(WebView2)와 리눅스(WebKitGTK)의 겹치기는 코드만 있고 실제 데스크톱에서 아직 확인하지 못했다.

## 리눅스, Windows

- 리눅스: `apt install ninja-build clang libvulkan-dev mesa-vulkan-drivers vulkan-validationlayers spirv-tools`, naga 설치 후 `cmake --preset native -DPRISM_FETCH_SDL3=ON && cmake --build --preset native`.
- Windows: Vulkan 헤더·로더(vcpkg `vulkan-headers vulkan-loader` 또는 LunarG SDK)와 naga를 깔고 `cmake -S . -B build/win -A x64 -DPRISM_FETCH_SDL3=ON` 후 `cmake --build build/win --config Release`. 그래픽 드라이버가 Vulkan을 지원해야 창이 뜬다.


[← 문서 목록](README.md) · [← 처음 화면](../../README.md)

## 네이티브 엔진 호스트 (`prism_editor_host`)

에디터(`editor-app/`)가 띄우는 네이티브 엔진이다. 창 없이 맥은 Metal, 윈도우·리눅스는 Vulkan으로 3D 뷰(에디터 오버레이 포함)를 그리고, 웹 엔진과 같은 명령·같은 변경 묶음을 낸다. 하드웨어 광선 추적을 쓰고, 웹 엔진의 메모리 2 GB 한계가 없다. 소리도 이 프로그램이 낸다(SDL3).

```sh
cmake --build --preset native --target prism_editor_host
cd editor-app && PRISM_ENGINE=native npm start      # 또는 에디터의 창 > 엔진 > 네이티브
```

어느 엔진으로 켤지는 `PRISM_ENGINE`(`native`·`wasm`), 사람이 고른 설정(`engine.json`), 기본값 차례다. 설치한 앱의 기본은 네이티브, 소스에서 켠 에디터의 기본은 웹이다. 에디터 안에서 바꾸면 이번 실행에서는 그것이 `PRISM_ENGINE`보다 앞선다.
소스에서 켜면 `build/native-release`, `build/native`에서 찾고, 설치한 앱은 앱 안 `resources/host/`를 쓴다(다른 곳이면 `PRISM_HOST_EXE`).

못 띄우거나 도중에 죽으면 까닭을 알리고 웹 엔진으로 돌아간다. 호스트는 고친 뒤 손을 멈추면 하던 작업을 적어 두고(`--journal`), 죽으면 에디터가 그것을 프로젝트 파일로 되살려(`--rescue`) 웹 엔진에서 저장 안 한 상태로 연다. 되살린 파일은 앱 자료 폴더의 `rescued/`에 셋까지 남는다.

말은 한 줄에 JSON 하나다([`engine/apps/host/host_protocol.hpp`](../../engine/apps/host/host_protocol.hpp)): 명령(`call`), 목록(`list`), 변경 묶음(`changes`), 프레임(`frame` + 입력 사건). 맥·리눅스는 이름 있는 관(FIFO), 윈도우는 이름 있는 파이프로 잇는다. GPU가 그리는 동안에도 명령에 답하므로 무거운 그리기 방식에서도 창과 메뉴가 멈추지 않는다.
그림은 복사해 넘긴다. 맥·리눅스는 소켓(`--frames fd:3`), 윈도우는 번갈아 쓰는 파일 둘이다. 맥에서 파일을 프레임마다 덮어쓰면 디스크로 나가는 것이 밀려 쓰기가 100 ms 넘게 막힌다. GPU 텍스처를 바로 나눠 쓰는 길은 운영체제마다 Electron 네이티브 애드온이 필요해 아직 없다.

## 에디터 앱 묶기와 릴리즈

```sh
node tools/build-host.mjs              # editor-app/host/에 네이티브 엔진 (맥은 --arch arm64, --arch x64 따로)
cd editor-app && npm run package      # release/에 지금 운영체제용 설치 파일 (웹 엔진은 위 웹 빌드)
node e2e/packaged.mjs "<실행 파일>"   # 묶은 앱을 켜서 명령·되돌리기·3D 뷰 확인
node e2e/update.mjs "<설치된 실행 파일>" "<설치 파일>"   # 가짜 릴리즈로 자동 업데이트 확인
```

| 운영체제 | 설치 파일 | 설치 |
|---|---|---|
| 맥 | `…_mac-arm64.dmg`, `…_mac-x64.dmg` | 앱을 Applications로 끌어다 놓는다 |
| 윈도우 | `…_win-x64.exe` | 설치 마법사. 관리자 권한이 필요 없고 제거 프로그램이 같이 깔린다 |
| 리눅스 | `…_linux-x64.deb`, `…_linux-x64.AppImage` | 데비안·우분투는 deb, 그 밖은 AppImage에 실행 권한을 주고 켠다 |

맥 DMG 창의 배경과 `여는 법` 화면은 `editor-app/installer/mac/`에 있다. 배경을 고치면 맥에서 `node installer/mac/render-background.mjs`로 PNG를 다시 만든다.

앱에는 웹(WASM·WebGPU) 엔진과 네이티브 엔진이 함께 들어간다. 네이티브 엔진 폴더(`resources/host/`)에는 `prism_editor_host`, 셰이더 고쳐 보기가 쓰는 `naga`, 리눅스는 한글 글꼴이 있고, 라이선스는 `resources/licenses/`에 모은다. `PRISM_HOST_DIR=none`이면 웹 엔진만 넣는다. 지금 운영체제용만 만든다.
윈도우는 그래픽 드라이버가 까는 Vulkan을, 리눅스는 배포판의 Vulkan 드라이버를 쓴다. 없으면 웹 엔진으로 켜진다.

릴리즈는 `.github/workflows/release.yml`이 만든다.

1. `editor-app/package.json`의 버전을 올리고 `docs/releases/v<버전>.md`에 설명을 쓴다.
2. main에 합친 뒤 `git tag v<버전> && git push origin v<버전>`.
3. 맥(arm64·x64)·윈도우·리눅스 설치 파일을 만들고 설치한 앱을 켜 본 뒤 GitHub 릴리즈 초안에 붙인다. 확인하고 공개한다.

앱에 개발자 서명이 없다. 맥은 DMG 안의 `여는 법`에서 명령을 복사해 터미널에 붙여 넣으면 열린다(격리 표시를 지우는 `xattr`). 윈도우는 `추가 정보 > 실행`을 누른다.
### 자동 업데이트

설치한 앱은 켜고 5초 뒤, 그다음 6시간마다 GitHub 릴리즈를 보고 새 설치 파일을 뒤에서 받는다. 위 띠의 `<버전>로 다시 시작`을 누르거나 앱을 끄면 바뀐다. `도움말 > 업데이트 확인…`에서 바로 확인하고 저절로 받기를 끈다.
릴리즈를 공개하면 바로 퍼진다(초안은 보이지 않는다). 따로 올릴 파일은 없다. 파일 이름의 끝(`_mac-arm64.dmg` 등)은 업데이트가 찾는 이름이라 바꾸지 않는다.

| 운영체제 | 바꾸는 법 |
|---|---|
| 맥 | DMG 안의 앱을 옆에 복사해 두고 끌 때 바꿔 끼운다. 여는 법을 다시 할 필요가 없다 |
| 윈도우 | 설치 파일을 조용히 돌린다 |
| 리눅스 AppImage | 파일을 바꿔 끼운다 |
| 리눅스 deb | `다시 시작`을 누르면 관리자 확인을 받아 깐다 |

받은 파일은 GitHub가 알려 준 크기·SHA-256과 다르면 버린다. 쓸 권한이 없는 자리에 깔린 앱은 새 버전이 있다고만 알린다. 코드는 `editor-app/src/main/updater.ts`, 화면은 `src/features/updates/`.
개발자 서명이 없어 Electron 기본 업데이트(맥 Squirrel)는 쓰지 못한다. 릴리즈를 올릴 권한이 곧 앱을 바꿀 권한이므로 GitHub 계정을 지킨다.

크로미움 샌드박스를 막는 리눅스(우분투 24.04 등)에서는 deb를 쓴다. deb는 AppArmor 프로필을 같이 깔지만 AppImage는 켜지지 않을 수 있다.

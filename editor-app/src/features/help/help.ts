// 도움말 창
import {h, panelFrame, type PanelView} from '@prism/editor';

/** 도움말: 이 에디터의 큰 그림과 자주 쓰는 키. 명령마다의 설명은 명령 찾기(Ctrl+K)와 기능 창의 설명 칸에 있다 */
export const HELP_SECTIONS: [string, string[]][] = [
  ['이 에디터', [
    'Prism의 에디터는 이 창(Electron)이다. 같은 코드를 브라우저 판으로도 낸다(크롬 WebGPU).',
    '창과 AI(MCP)는 같은 엔진 명령을 부르고 같은 되돌리기 기록을 쓴다. AI가 한 일은 되돌리기 기록에 보라색으로 보인다.',
    'C++ 엔진 안의 ImGui 화면(prism_viewer)은 성능·알림 같은 디버그 화면만 남겼다. 예전 편집 패널은 prism_viewer --edit-panels로 켠다.',
  ]],
  ['3D 뷰', [
    'Alt+왼쪽 끌기 돌리기, 가운데 끌기 옮기기, 휠 확대·축소. 오른쪽 끌기 시점 돌리기(마우스는 제자리), 누른 채 WASD·QE로 날기.',
    '트랙패드: 두 손가락 스크롤 옮기기(가운데 끌기와 같음), Shift+스크롤 시점 돌리기(오른쪽 끌기와 같음), 벌리기·오므리기 확대·축소. 장치를 잘못 가리면 3D 뷰 도구 줄의 더 보기에서 고른다.',
    'W 옮기기, E 돌리기, R 크기. F 고른 것 보기, T 평면도, Shift+H 고른 것만 보기.',
    '오른쪽 클릭은 그 자리에서 쓸 명령 메뉴. 아웃라이너 줄의 오른쪽 클릭도 같은 메뉴다.',
  ]],
  ['파일', [
    '저장의 기본은 프로젝트 파일(.prism)이다. 열린 씬 모두와 쓰는 메시·재질·그림·소리·2D 화면이 파일 하나에 담겨, 그 파일만 옮기면 다른 컴퓨터에서 그대로 열린다.',
    '파일 > 이 씬만 저장은 .pscene(글 파일)과 그 옆 <이름>.assets/ 폴더에 쓴다. 담지 못한 것이 있으면 저장할 때 이름을 알린다.',
    '파일 > 앱으로 내보내기로 에디터 없이 켜지는 게임을 만든다(맥·윈도우·리눅스 앱, 브라우저). 이름·아이콘·첫 씬은 프로젝트에 저장된다.',
    '받은 파일의 2D 화면 스크립트는 2D 화면 창에서 "스크립트 켜기"를 누르기 전에는 돌지 않는다.',
    '브라우저 판: 열기는 파일 고르기(.prism 하나, 또는 씬과 에셋 파일을 함께), 저장은 내려받기다. 배치는 브라우저에 남는다.',
  ]],
  ['찾기와 단축키', [
    'Ctrl+K 명령 찾기: 모든 엔진 명령을 이름·설명으로 찾고, 입력이 필요한 명령은 칸을 채워 부른다.',
    'Ctrl+Z 되돌리기, Ctrl+Shift+Z 다시 하기, Ctrl+S 저장, Ctrl+D 복제, Ctrl+G 묶기. 키 바꾸기는 설정·단축키 창.',
  ]],
  ['멈췄을 때', [
    '화면이 0.5초 넘게 막히면 그때 돌던 명령의 이름과 시간을 이 컴퓨터의 로그 폴더에 남긴다. 도움말 > 로그 폴더 열기 (Electron 판).',
    '명령에 넣은 값, 씬 내용, 파일 이름은 적지 않고 밖으로 보내지 않는다.',
  ]],
  ['AI(MCP) 잇기', [
    'claude mcp add prism -- node <저장소>/mcp/server.mjs --token-file ~/.prism/mcp-token 뒤 에디터를 켜면 툴바에 연결 표시가 뜬다.',
    '브라우저 판은 주소 끝에 ?mcpToken=<토큰>&mcpPort=7357을 붙인다. 툴바의 "읽기만"을 누르면 AI가 바꾸는 도구가 막힌다.',
  ]],
];

export function helpPanel(): PanelView {
  const {root, body} = panelFrame();
  root.classList.add('pr-help-panel');
  for (const [title, lines] of HELP_SECTIONS)
    body.append(h('section', {}, h('h3', {}, title), h('ul', {}, ...lines.map((l) => h('li', {}, l)))));
  return {element: root};
}

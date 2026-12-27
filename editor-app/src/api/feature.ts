// 기능 하나가 에디터에 더하는 것의 모양. 기능 폴더의 index.ts가 defineFeature(...)를 기본으로 내보내면 빌드가 찾아 붙인다.
import type {AiToolsApi, ExportApi, McpAdd, TerminalApi, UpdateApi} from '../app/platform.js';
import type {PanelContext} from './dom.js';

/** UI API 판. 여기서 내보낸 것의 모양이 예전 기능과 맞지 않게 바뀌면 올린다. 다른 판으로 만든 기능은 붙이지 않고 알린다 */
export const EDITOR_API = 1;

/** 기능이 에디터에 닿는 길 전부. 엔진 상태는 engine()의 명령으로만 바꾼다 */
export interface EditorApp extends PanelContext {
  /** 상태 줄에 한 줄 알림 */
  notify(level: 'info' | 'warn' | 'error', message: string): void;
  /** 명령을 부르고, 안 되면 까닭을 알린다 */
  run(command: string, args?: unknown): void;
  /** 창을 연다(이미 열려 있으면 앞으로) */
  showPanel(id: string): void;
  /** 작업 공간으로 가서 그 안의 창을 앞으로 가져온다 */
  showWorkspace(id: string, panel?: string): void;
  /** 바뀐 씬과 화면 파일을 사람이 연 운영체제 파일에 쓴다(연 파일이 없으면 아무 일도 안 함) */
  syncFiles(): Promise<unknown>;
  /** 지금 프로젝트를 .prism으로 저장하고(처음이면 자리를 묻는다) 그 운영체제 경로를 돌려준다. 그만두면 null */
  saveProject(): Promise<string | null>;
  /** 앱으로 내보내기. Electron 에디터에만 있다 */
  exporter?: ExportApi;
  /** 프로젝트 폴더의 셸. Electron 에디터에만 있다 */
  terminal?: TerminalApi;
  /** AI 도구의 설정에 MCP 서버 더하기. Electron 에디터에만 있다 */
  aiTools?: AiToolsApi;
  /** AI CLI에 MCP 서버를 더하는 명령(이 컴퓨터의 경로). Electron 에디터에만 있다 */
  mcpAdd?: McpAdd[];
  /** 앱 자동 업데이트. 설치한 앱에만 있다 */
  updates?: UpdateApi;
  /** 멈춤 기록 폴더를 연다. Electron 판에만 있다 */
  openLogs?(): void;
  /** 엔진이 그리는 3D 뷰와 그 위 안내 글, 게임의 2D 화면이 겹치는 자리. 하나뿐이라 3D 뷰 창만 쓴다 */
  view: {canvas: HTMLCanvasElement; message: HTMLElement; game: HTMLElement};
}

/** 만들어진 창 하나 */
export interface PanelView {
  element: HTMLElement;
  /** 창을 닫을 때: 구독·타이머를 끊는다 */
  dispose?(): void;
}

/** 작업 공간의 어느 자리에 탭으로 넣을지 */
export interface PanelPlace {
  /** 작업 공간 id (WorkspaceSpec.id) */
  workspace: string;
  /** right 인스펙터 묶음, bottom 아래 독, center 3D 뷰 왼쪽 */
  side: 'right' | 'bottom' | 'center';
  /** 작을수록 앞. 맨 앞 탭이 보인다 */
  order?: number;
}

export interface PanelSpec {
  /** 배치 파일에 남는 이름이라 정한 뒤에는 바꾸지 않는다 */
  id: string;
  title: string;
  /** 창 메뉴에서의 차례. 작을수록 위(기본 1000) */
  order?: number;
  /** false면 창 메뉴에 넣지 않는다 */
  menu?: boolean;
  places?: PanelPlace[];
  /** 모든 작업 공간의 오른쪽 묶음에 맨 뒤 탭으로 둔다. 닫았다 열어도 떠 있는 창이 아니라 그 자리로 온다 */
  dock?: 'right';
  /** 거짓이면 이 판에는 창이 없다(켤 때 한 번 본다) */
  when?(app: EditorApp): boolean;
  /** 이 창이 다루는 명령 앞부분. 여기 없는 플러그인 명령은 저절로 만든 창으로 나온다 */
  prefixes?: string[];
  create(app: EditorApp): PanelView;
}

/** 위 띠의 작업 공간 탭 */
export interface WorkspaceSpec {
  id: string;
  title: string;
  order?: number;
  /** 이 공간에서 닫아 둘 기본 창(자리를 넓힌다. 창 메뉴로 다시 연다) */
  hide?: string[];
  /** 가운데 창이 3D 뷰와 나눠 갖는 비율(기본 0.74) */
  centerRatio?: number;
}

/** 메뉴 한 칸. command, panel, action 가운데 하나를 적는다 */
export interface MenuEntry {
  /** 넣을 메뉴 제목(파일, 편집, 만들기, 창, 도움말). 없는 제목이면 새 메뉴가 생긴다 */
  menu: string;
  label: string;
  /** 차례. 백의 자리가 같은 것끼리 한 묶음이고, 묶음 사이에 줄이 그어진다(기본 900) */
  order?: number;
  /** 엔진 명령과 인자 */
  command?: string;
  args?: unknown;
  /** 열 창 id */
  panel?: string;
  action?(app: EditorApp): void;
  /** 거짓이면 메뉴에 넣지 않는다(켤 때 한 번 본다) */
  when?(app: EditorApp): boolean;
  /** 보여 줄 단축키 글. 키는 엔진 키맵이 받는다 */
  keys?: string;
  /** 눌러도 되는 때. command면 기본 'engine'(엔진이 뜬 뒤), 아니면 늘 */
  needs?: 'engine' | 'selection';
}

export interface EditorFeature {
  /** 기능 이름. 엔진 플러그인이면 플러그인 이름과 같게(예: acme.trees) */
  id: string;
  /** 만들 때의 EDITOR_API */
  api: number;
  panels?: PanelSpec[];
  workspaces?: WorkspaceSpec[];
  menus?: MenuEntry[];
  /** 위 띠 오른쪽에 둘 것(상태 표시·단추). 없으면 null */
  titlebar?(app: EditorApp): HTMLElement | null;
  /** 엔진이 뜬 뒤 한 번. 창이 닫혀 있어도 도는 뒷일을 여기서 시작한다 */
  activate?(app: EditorApp): void;
}

/** 기능 선언. 모양 검사만 하고 그대로 돌려준다 */
export const defineFeature = (feature: EditorFeature): EditorFeature => feature;

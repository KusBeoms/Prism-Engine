// 작은 창들: 3D 뷰, 플레이 뷰(자리), 기록·알림, 되돌리기 기록.
// 아웃라이너는 outliner.ts, 인스펙터는 inspector.ts.
import type {PanelDef} from '../dock.js';
import {h, panelFrame, subscribe, type PanelContext} from './common.js';
import {viewContextMenu} from './context-menu.js';
import {viewToolbar} from './viewtools.js';


export function scenePanel(ctx: PanelContext, canvas: HTMLCanvasElement, message: HTMLElement): PanelDef {
  return {
    component: 'scene', title: '3D 뷰',
    create() {
      const view = h('div', {class: 'pr-view'}, canvas, message);
      // 카메라 자리(셀·월드 좌표)는 상태 줄에 보인다
      const tools = viewToolbar(ctx, canvas, (s) => window.dispatchEvent(new CustomEvent('prism:camera', {detail: s})));
      const root = h('div', {class: 'pr-view-wrap'}, tools.el, view);
      viewContextMenu(canvas, () => ctx.engine());
      // 뷰를 누르면 키가 엔진으로 간다(엔진은 캔버스 포커스일 때만 키를 받는다)
      canvas.addEventListener('pointerdown', () => canvas.focus());
      // 에셋 브라우저의 메시·프리팹을 3D 뷰에 놓기
      canvas.addEventListener('dragover', (e) => {if (e.dataTransfer?.types.includes('application/x-prism-asset')) e.preventDefault();});
      canvas.addEventListener('drop', (e) => {
        const id = e.dataTransfer?.getData('application/x-prism-asset');
        if (!id || e.dataTransfer?.getData('application/x-prism-asset-kind') === 'material') return;
        e.preventDefault();
        const r = ctx.engine()?.tryCall('asset.place', {id});
        if (r && !r.ok) console.warn(`asset.place: ${r.error}`);
      });
      return {element: root, dispose: tools.dispose};
    },
  };
}

export function playPanel(): PanelDef {
  return {
    component: 'play', title: '플레이 뷰',
    create: () => ({element: h('div', {class: 'pr-empty'}, '플레이 카메라 화면은 다음 단계에서 붙입니다. 지금은 3D 뷰에서 플레이하세요.')}),
  };
}

export function consolePanel(ctx: PanelContext): PanelDef {
  return {
    component: 'console', title: '기록·알림',
    create() {
      const {root, body} = panelFrame();
      const render = () => {
        const engine = ctx.engine();
        if (!engine) return;
        const r = engine.tryCall('log.list', {limit: 200});
        if (!r.ok) return;
        const entries = (r.result as {entries: {seq: number; level: string; message: string; source: string; node?: number; scene?: string}[]}).entries;
        body.replaceChildren(...entries.map((e) => {
          const row = h('div', {class: 'pr-row'},
            h('span', {class: e.level}, `${e.level === 'info' ? '·' : e.level === 'warn' ? '!' : '×'} ${e.message}`));
          row.title = e.source;
          // 원인 노드가 있는 알림은 누르면 그 노드를 고른다(다른 씬이면 그 씬을 연다)
          if (e.node) row.addEventListener('click', () => {
            const engine = ctx.engine();
            if (e.scene) engine?.tryCall('scene.open', {name: e.scene});
            engine?.tryCall('selection.set', {ids: [e.node], mode: 'replace'});
          });
          return row;
        }));
        body.scrollTop = body.scrollHeight;
      };
      const off = subscribe(ctx, ['log', 'engine'], render);
      render();
      return {element: root, dispose: off};
    },
  };
}

export function historyPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'history', title: '되돌리기 기록',
    create() {
      const {root, body} = panelFrame();
      const render = () => {
        const engine = ctx.engine();
        if (!engine) return;
        const r = engine.tryCall('edit.history', {limit: 200});
        if (!r.ok) return;
        const hist = r.result as {position: number; entries: {index: number; label: string; origin: string; applied: boolean}[]};
        body.replaceChildren(...hist.entries.map((e) => {
          // AI(MCP)가 한 것은 ImGui 기록처럼 보라색으로 (사람과 AI가 같은 기록을 쓴다)
          const row = h('div', {class: `pr-row${e.applied ? '' : ' undone'}${e.origin === 'mcp' ? ' ai' : ''}`}, `${e.origin === 'mcp' ? 'AI · ' : ''}${e.label}`);
          if (e.origin === 'mcp') row.title = 'AI(MCP)가 한 일';
          row.addEventListener('click', () => ctx.engine()?.tryCall('edit.jump', {index: e.index}));
          return row;
        }));
        if (!hist.entries.length) body.append(h('div', {class: 'pr-empty'}, '기록이 없습니다'));
      };
      const off = subscribe(ctx, ['history', 'engine'], render);
      render();
      return {element: root, dispose: off};
    },
  };
}

/** 도움말: 이 에디터의 큰 그림과 자주 쓰는 키. 명령마다의 설명은 명령 찾기(Ctrl+K)와 기능 창의 설명 칸에 있다 */
export const HELP_SECTIONS: [string, string[]][] = [
  ['이 에디터', [
    'Prism의 에디터는 이 창(Electron)이다. 같은 코드를 브라우저 판으로도 낸다(크롬 WebGPU).',
    '창과 AI(MCP)는 같은 엔진 명령을 부르고 같은 되돌리기 기록을 쓴다. AI가 한 일은 되돌리기 기록에 보라색으로 보인다.',
    'C++ 엔진 안의 ImGui 화면(prism_viewer)은 성능·알림 같은 디버그 화면만 남겼다. 예전 편집 패널은 prism_viewer --edit-panels로 켠다.',
  ]],
  ['3D 뷰', [
    'Alt+왼쪽 끌기 돌리기, 가운데 끌기 옮기기, 휠 확대·축소. 오른쪽 버튼을 누른 채 WASD·QE로 날기.',
    'W 옮기기, E 돌리기, R 크기. F 고른 것 보기, T 평면도, Shift+H 고른 것만 보기.',
    '오른쪽 클릭은 그 자리에서 쓸 명령 메뉴. 아웃라이너 줄의 오른쪽 클릭도 같은 메뉴다.',
  ]],
  ['파일', [
    'Electron 판: 열기·저장은 대화 상자로 고른 .pscene 파일과 그 옆 <이름>.assets/ 폴더만 읽고 쓴다.',
    '브라우저 판: 열기는 파일 고르기(씬과 에셋 파일을 함께 고른다), 저장은 내려받기다. 배치는 브라우저에 남는다.',
  ]],
  ['찾기와 단축키', [
    'Ctrl+K 명령 찾기: 모든 엔진 명령을 이름·설명으로 찾고, 입력이 필요한 명령은 칸을 채워 부른다.',
    'Ctrl+Z 되돌리기, Ctrl+Shift+Z 다시 하기, Ctrl+S 저장, Ctrl+D 복제, Ctrl+G 묶기. 키 바꾸기는 설정·단축키 창.',
  ]],
  ['AI(MCP) 잇기', [
    'claude mcp add prism -- node <저장소>/mcp/server.mjs --token-file ~/.prism/mcp-token 뒤 에디터를 켜면 툴바에 연결 표시가 뜬다.',
    '브라우저 판은 주소 끝에 ?mcpToken=<토큰>&mcpPort=7357을 붙인다. 툴바의 "읽기만"을 누르면 AI가 바꾸는 도구가 막힌다.',
  ]],
];

export function helpPanel(): PanelDef {
  return {
    component: 'help', title: '도움말',
    create() {
      const {root, body} = panelFrame();
      root.classList.add('pr-help-panel');
      for (const [title, lines] of HELP_SECTIONS)
        body.append(h('section', {}, h('h3', {}, title), h('ul', {}, ...lines.map((l) => h('li', {}, l)))));
      return {element: root};
    },
  };
}

// 웹 에디터 셸. 오른쪽 도킹 창에 탭으로 플러그인 패널과 기본 패널(명령, 기록, 프로파일러, MCP)을 띄운다.
// 상태는 모두 명령으로 바꾸므로, 여기서 누른 것과 MCP 에이전트가 부른 것이 한 기록에 쌓인다.
// 게임이 openEditor(engine)를 부르거나, maybeOpenEditor(engine)로 주소에 ?editor=1이 있을 때만 연다.
import type {Engine} from '../kernel/engine.js';
import type {EditorApi, EditorPanelDef} from '../kernel/plugin.js';
import {buildForm, h} from './forms.js';
import {connectMcpBridge} from './mcp-bridge.js';

const CSS = `
.prism-ed{position:fixed;top:0;right:0;bottom:0;width:380px;z-index:99999;display:flex;flex-direction:column;
  background:rgba(18,20,26,.94);color:#e6e8ee;font:12px/1.4 system-ui,sans-serif;border-left:1px solid #333}
.prism-ed.hidden{display:none}
.prism-ed header{display:flex;flex-wrap:wrap;gap:2px;padding:4px;border-bottom:1px solid #333}
.prism-ed header button{background:#2a2e38;color:inherit;border:0;padding:3px 7px;border-radius:3px;cursor:pointer}
.prism-ed header button.on{background:#4a6cf7}
.prism-ed .prism-body{flex:1;overflow:auto;padding:6px}
.prism-ed button{background:#2a2e38;color:inherit;border:1px solid #444;border-radius:3px;padding:2px 8px;margin:2px;cursor:pointer}
.prism-ed input,.prism-ed select,.prism-ed textarea{background:#111;color:inherit;border:1px solid #444;border-radius:3px;padding:2px 4px;max-width:100%}
.prism-ed label{display:block;margin:3px 0}
.prism-ed .prism-out{white-space:pre-wrap;max-height:40vh;overflow:auto;background:#0c0d10;padding:4px;margin:4px 0}
.prism-ed .prism-row{cursor:pointer;padding:1px 4px}.prism-ed .prism-row:hover{background:#2a2e38}
`;

function apiOf(engine: Engine): EditorApi {
  return {
    execute: (name, input) => {
      const r = engine.commands.execute(name, input ?? {}, 'editor');
      return r.ok ? {ok: true, result: r.result} : {ok: false, error: r.error};
    },
    commands: engine.commands, bus: engine.bus, profiler: engine.profiler,
  };
}

/** 엔진에 들어 있는 명령을 아무거나 골라 스키마로 만든 칸에 값을 넣고 부른다. */
const commandsPanel: EditorPanelDef = {id: 'editor.commands', title: '명령', mount(el, api) {
  const pick = h('select', {}) as HTMLSelectElement;
  for (const c of api.commands.list()) pick.append(h('option', {value: c.name}, `${c.name} · ${c.title}`));
  const desc = h('div', {}), slot = h('div', {}), out = h('pre', {class: 'prism-out'});
  let form: ReturnType<typeof buildForm> | null = null;
  const show = () => {
    const c = api.commands.list().find(x => x.name === pick.value);
    if (!c) return;
    desc.textContent = c.description;
    form = buildForm(c.schema);
    slot.replaceChildren(form.el);
  };
  const run = h('button', {}, '실행');
  run.onclick = () => {out.textContent = JSON.stringify(api.execute(pick.value, form?.value() ?? {}), null, 1);};
  pick.onchange = show;
  el.append(pick, desc, slot, run, out);
  show();
}};

const historyPanel: EditorPanelDef = {id: 'editor.history', title: '기록', mount(el, api) {
  const list = h('div', {});
  const draw = () => {
    const hist = api.commands.history();
    list.replaceChildren(
      ...hist.undo.slice().reverse().map(e => h('div', {}, `${e.label} · ${e.source}`)),
      ...(hist.redo.length ? [h('div', {style: 'opacity:.5'}, `다시 하기 ${hist.redo.length}개`)] : []),
    );
  };
  const undo = h('button', {}, '되돌리기'), redo = h('button', {}, '다시 하기');
  undo.onclick = () => {api.execute('history.undo'); draw();};
  redo.onclick = () => {api.execute('history.redo'); draw();};
  const off = api.commands.onEvent(draw);
  el.append(undo, redo, list);
  draw();
  return off;
}};

const profilerPanel: EditorPanelDef = {id: 'editor.profiler', title: '프로파일러', mount(el, api) {
  const out = h('pre', {class: 'prism-out'});
  const draw = () => {
    const s = api.profiler.snapshot();
    const lines = [`프레임 ${s.frame}  평균 ${s.frameMs.avg.toFixed(2)}ms  p95 ${s.frameMs.p95.toFixed(2)}ms`, '',
      ...s.entries.slice(0, 30).map(e => `${e.kind.toUpperCase()} ${e.avgMs.toFixed(3).padStart(8)}ms  ${e.name}  (${e.plugin})`)];
    out.textContent = lines.join('\n');
  };
  const id = setInterval(draw, 500);
  el.append(out);
  draw();
  return () => clearInterval(id);
}};

/** MCP 연결은 에디터가 가진다. 패널 탭을 바꿔도 끊기지 않는다(패널은 상태를 보여 주고 연결·끊기만 한다). */
function createMcpLink(engine: Engine) {
  let bridge: ReturnType<typeof connectMcpBridge> | null = null;
  let status = '연결 안 됨';
  const listeners = new Set<(s: string) => void>();
  const setStatus = (s: string) => {status = s; for (const f of listeners) f(s);};
  return {
    connect(token: string, port: string, readOnly: boolean) {
      bridge?.close();
      bridge = connectMcpBridge(engine.commands, {url: `ws://127.0.0.1:${port}`, token, readOnly,
        onStatus: s => setStatus({connecting: '연결 중', open: '연결됨', closed: '끊김(다시 시도)'}[s])});
    },
    disconnect() {bridge?.close(); bridge = null; setStatus('연결 안 됨');},
    get status() {return status;},
    watch(f: (s: string) => void) {listeners.add(f); return () => {listeners.delete(f);};},
  };
}

function mcpPanel(link: ReturnType<typeof createMcpLink>, q: URLSearchParams): EditorPanelDef {
  return {id: 'editor.mcp', title: 'MCP', mount(el) {
    const token = h('input', {placeholder: '서버가 찍어 준 토큰'}) as HTMLInputElement;
    token.value = q.get('mcpToken') ?? '';
    const port = h('input', {value: q.get('mcpPort') ?? '7357', size: '6'}) as HTMLInputElement;
    const ro = h('input', {type: 'checkbox'}) as HTMLInputElement;
    const status = h('div', {}, link.status);
    const btn = h('button', {}, '연결');
    btn.onclick = () => link.connect(token.value, port.value, ro.checked);
    const off = h('button', {}, '끊기');
    off.onclick = () => link.disconnect();
    const roLabel = h('label', {}, ' 읽기 전용');
    roLabel.prepend(ro);
    el.append(h('div', {}, 'npm run mcp로 서버를 켜고, 찍힌 토큰을 넣어요.'), token, port, roLabel, btn, off, status);
    return link.watch(s => {status.textContent = s;});
  }};
}

export interface EditorHandle {toggle(): void; close(): void; el: HTMLElement}

export function openEditor(engine: Engine, root: HTMLElement = document.body): EditorHandle {
  if (!document.getElementById('prism-ed-css')) {
    const style = h('style', {id: 'prism-ed-css'}); style.textContent = CSS; document.head.append(style);
  }
  const api = apiOf(engine);
  const q = typeof location === 'undefined' ? new URLSearchParams() : new URLSearchParams(location.search);
  const link = createMcpLink(engine);
  // ?mcpToken=...이 주소에 있으면 바로 잇는다(MCP 탭을 열지 않아도).
  if (q.get('mcpToken')) link.connect(q.get('mcpToken')!, q.get('mcpPort') ?? '7357', q.get('mcpReadOnly') === '1');
  const panels: EditorPanelDef[] = [commandsPanel, historyPanel, profilerPanel, mcpPanel(link, q), ...engine.panels];
  const el = h('div', {class: 'prism-ed'}), tabs = h('header', {}), body = h('div', {class: 'prism-body'});
  let unmount: (() => void) | void;
  const show = (p: EditorPanelDef, b: HTMLElement) => {
    unmount?.();
    body.replaceChildren();
    for (const x of tabs.children) x.classList.toggle('on', x === b);
    try {unmount = p.mount(body, api);} catch (e) {body.textContent = `패널 오류: ${(e as Error).message}`;}
  };
  for (const p of panels) {
    const b = h('button', {}, p.title);
    b.onclick = () => show(p, b);
    tabs.append(b);
  }
  el.append(tabs, body);
  root.append(el);
  show(panels[0], tabs.children[0] as HTMLElement);

  const typing = (t: EventTarget | null) => t instanceof HTMLElement && /INPUT|TEXTAREA|SELECT/.test(t.tagName);
  const onKey = (e: KeyboardEvent) => {
    if (e.key === 'F2') {el.classList.toggle('hidden'); e.preventDefault(); return;}
    if (el.classList.contains('hidden') || typing(e.target) || !(e.ctrlKey || e.metaKey) || e.key.toLowerCase() !== 'z') return;
    api.execute(e.shiftKey ? 'history.redo' : 'history.undo');
    e.preventDefault();
  };
  addEventListener('keydown', onKey);
  return {
    el,
    toggle: () => el.classList.toggle('hidden'),
    close() {unmount?.(); link.disconnect(); removeEventListener('keydown', onKey); el.remove();},
  };
}

/** 주소에 ?editor=1이 있을 때만 연다. 게임은 이 한 줄만 부르면 된다. */
export function maybeOpenEditor(engine: Engine): EditorHandle | null {
  if (typeof location === 'undefined' || new URLSearchParams(location.search).get('editor') !== '1') return null;
  return openEditor(engine);
}

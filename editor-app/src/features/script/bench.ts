// 스크립트 창: 왼쪽 파일 목록과 새로 만들기, 가운데 코드, 아래 상태와 오류(누르면 그 줄로).
// 모든 고침은 script.* 명령으로 한다(되돌리기·MCP와 같은 기록).
import {codeBox, h, subscribe, type PanelContext, type PanelView} from '@prism/editor';
import {debugView, stepOf} from './debug.js';
import {compileErrors, listScripts, type ScriptFile} from './service.js';

const TEMPLATES: [string, string, string][] = [
  ['third-person', '3인칭 캐릭터', 'player.ts'], ['first-person', '1인칭 캐릭터', 'player.ts'],
  ['collect', '모으는 물건', 'pickup.ts'], ['platform', '오가는 발판', 'platform.ts'], ['empty', '빈 스크립트', 'script.ts']];

/** 겹치지 않는 파일 이름: player.ts, player-2.ts … */
export function freeName(want: string, taken: Iterable<string>): string {
  const used = new Set(taken);
  const stem = want.replace(/\.ts$/, '');
  let name = `${stem}.ts`;
  for (let i = 2; used.has(name); ++i) name = `${stem}-${i}.ts`;
  return name;
}

/** "player.ts:12: 까닭" 앞의 파일과 줄 */
export function errorPlace(message: string): {path: string; line: number} | null {
  const m = /^([^\s:]+\.(?:ts|js))(?::(\d+))?[: ]/.exec(message);
  return m ? {path: m[1], line: Number(m[2] ?? 1)} : null;
}

/** 다른 창이 열어 달라고 한 파일. 창이 만들어지기 전에 와도 남는다 */
let wanted: {path: string; line?: number} | null = null;
window.addEventListener('prism:open-script', (e) => {wanted = (e as CustomEvent<{path: string; line?: number}>).detail;});

export function scriptBench(ctx: PanelContext): PanelView {
  let files: ScriptFile[] = [];
  let file = '';
  let shown = '';
  let editing = false;
  let timer: ReturnType<typeof setTimeout> | null = null;
  const engine = () => ctx.engine();

  const status = h('div', {class: 'pr-ui-status'});
  const say = (msg: string, bad = false) => {
    status.textContent = msg;
    status.classList.toggle('bad', bad);
  };
  const call = (name: string, args: unknown = {}) => {
    const r = engine()?.tryCall(name, args);
    if (r && !r.ok) say(r.error, true);
    return r?.ok ? r.result : null;
  };

  const template = h('select', {class: 'pr-select', title: '처음 글'}, ...TEMPLATES.map(([v, t]) => h('option', {value: v, textContent: t})));
  const newBtn = h('button', {class: 'pr-btn', textContent: '새로 만들기', title: 'script.add'});
  const attach = h('button', {class: 'pr-btn', textContent: '고른 노드에 붙이기', title: '고른 노드의 script 컴포넌트가 이 파일을 쓰게 한다'});
  const remove = h('button', {class: 'pr-btn', textContent: '빼기', title: 'script.remove (되돌릴 수 있다)'});
  const list = h('div', {class: 'pr-ui-tree', role: 'listbox', ariaLabel: '스크립트'});
  const allowBtn = h('button', {class: 'pr-btn', textContent: '스크립트 켜기'});
  const trust = h('div', {class: 'pr-ui-trust', hidden: true},
    h('span', {textContent: '받은 파일의 스크립트라 막아 두었습니다. 파일이나 인터넷에는 닿지 못하지만, 믿는 사람이 보낸 것만 켜세요.'}), allowBtn);
  const code = codeBox();
  const empty = h('div', {class: 'pr-empty'}, '스크립트가 없습니다. 왼쪽 위에서 처음 글을 고르고 새로 만들기를 누르세요.');
  const errors = h('div', {class: 'pr-script-errors', role: 'list', ariaLabel: '스크립트 오류', hidden: true});
  const mark = () => code.marks(debug.points(file), debug.state.stopped?.file === file ? debug.state.stopped.line : null);
  const debug = debugView((name, args = {}) => call(name, args), (path, line) => {if (files.some((f) => f.path === path)) open(path, line);}, () => mark());
  code.onMark((line) => {
    flush();
    if (file) debug.toggle(file, line);
  });
  const root = h('div', {class: 'pr-script-bench'},
    h('div', {class: 'pr-ui-left'}, h('div', {class: 'pr-ui-toolbar'}, template, newBtn), list),
    h('div', {class: 'pr-script-main'}, h('div', {class: 'pr-ui-codebar'}, h('div', {class: 'pr-ui-tabs'}, attach, remove), status), trust, empty, code.element, debug.element, errors));
  root.addEventListener('keydown', (e) => {
    const kind = debug.state.stopped && stepOf(e);
    if (!kind) return;
    e.preventDefault();
    e.stopPropagation();
    debug.element.querySelector<HTMLButtonElement>(`[data-step=${kind}]`)?.click();
  }, true);

  const flush = () => {
    if (timer) clearTimeout(timer);
    timer = null;
    if (!editing || !file) return;
    editing = false;
    call('script.file.set', {path: file, text: code.value});
  };
  code.onInput(() => {
    editing = true;
    if (timer) clearTimeout(timer);
    timer = setTimeout(flush, 700);
  });
  code.onBlur(flush);
  code.onSave(flush);

  const draw = () => {
    list.replaceChildren(...files.map((f) => {
      const row = h('div', {class: `pr-ui-row${f.path === file ? ' sel' : ''}`, role: 'option', tabIndex: 0}, h('span', {}, f.path),
        h('span', {class: 'pr-ui-dim'}, f.script ? '' : '함께 쓰는 코드'));
      row.dataset.file = f.path;
      row.onclick = () => open(f.path);
      row.onkeydown = (e) => {if (e.key === 'Enter') open(f.path);};
      return row;
    }));
    empty.hidden = !!file;
    code.element.hidden = !file;
    attach.disabled = !files.find((f) => f.path === file)?.script;
    remove.disabled = !file;
  };
  const show = () => {
    const r = file ? engine()?.tryCall('script.file.get', {path: file}) : null;
    const text = r?.ok ? (r.result as {text: string}).text : '';
    if (shown !== file) {
      shown = file;
      if (file) code.open(`scripts/${file}`, text, false);
    } else if (!editing && !code.focused() && code.value !== text) code.value = text;
  };
  const open = (path: string, line?: number) => {
    flush();
    file = path;
    draw();
    show();
    mark();
    if (line) code.reveal(line);
  };

  let known = '';
  const refresh = () => {
    const e = engine();
    if (!e) return;
    const l = listScripts(e);
    files = l.files;
    trust.hidden = !l.blocked;
    if (wanted && files.some((f) => f.path === wanted!.path)) {
      const w = wanted;
      wanted = null;
      return open(w.path, w.line);
    }
    if (!files.some((f) => f.path === file)) {
      editing = false;
      file = files[0]?.path ?? '';
    }
    draw();
    show();
    // 다른 파일을 import할 때 자동완성이 알아보게
    const all = e.tryCall('script.get');
    const texts = all.ok ? (all.result as {files: Record<string, string>}).files : {};
    const rest = Object.fromEntries(Object.entries(texts).filter(([p]) => p.endsWith('.ts') && p !== file).map(([p, t]) => [`scripts/${p}`, t]));
    const key = JSON.stringify(rest);
    if (key !== known) {
      known = key;
      code.project(rest);
    }
  };

  newBtn.onclick = () => {
    flush();
    const t = TEMPLATES.find(([v]) => v === template.value)!;
    const path = freeName(t[2], files.map((f) => f.path));
    if (call('script.add', {path, template: t[0]})) {
      file = path;
      refresh();
    }
  };
  remove.onclick = () => {
    editing = false;
    if (file) call('script.remove', {path: file});
    refresh();
  };
  attach.onclick = () => {
    flush();
    const sel = call('inspector.get') as {ids?: number[]; components?: {name: string}[]; partial?: string[]} | null;
    if (!sel?.ids?.length) return say('먼저 노드를 고르세요', true);
    const {ids} = sel;
    call('edit.group.begin', {label: `스크립트 붙이기: ${file}`});
    try {
      if (!sel.components?.some((c) => c.name === 'script')) call('component.add', {ids, component: 'script'});
      if (call('scene.set', {ids, component: 'script', key: 'file', value: file})) say(`${ids.length}개 노드에 ${file}을(를) 붙였다`);
    } finally {
      call('edit.group.end');
    }
  };
  allowBtn.onclick = () => {
    engine()?.allowScripts();
    refresh();
  };

  // 도는 게임의 상태와 오류
  let errorText = '';
  const poll = () => {
    debug.update();
    const r = engine()?.tryCall('script.status');
    if (!r?.ok) return;
    const s = r.result as {running: boolean; blocked: boolean; scripts: number; frame_ms: number; memory: number; errors: {node: number; message: string}[]};
    trust.hidden = !s.blocked;  // 플레이 때 물어 켰을 수도 있다
    if (s.running) say(`도는 중: 스크립트 ${s.scripts}개, ${s.frame_ms.toFixed(2)} ms, ${(s.memory / 1048576).toFixed(1)} MB`);
    else if (/^도는 중/.test(status.textContent ?? '')) say('');
    s.errors = [...[...compileErrors.values()].map((message) => ({node: 0, message})), ...s.errors];
    const text = JSON.stringify(s.errors);
    if (text === errorText) return;
    errorText = text;
    errors.hidden = !s.errors.length;
    errors.replaceChildren(...s.errors.map((e) => {
      const at = errorPlace(e.message);
      const b = h('button', {class: 'pr-script-error', role: 'listitem', textContent: e.message, title: at ? '누르면 그 줄로' : ''});
      b.onclick = () => {
        if (e.node) engine()?.tryCall('selection.set', {ids: [e.node]});
        if (at && files.some((f) => f.path === at.path)) open(at.path, at.line);
      };
      return b;
    }));
  };
  const polling = setInterval(poll, 500);
  const onOpen = () => refresh();
  window.addEventListener('prism:open-script', onOpen);
  const off = subscribe(ctx, ['history', 'engine'], refresh);
  refresh();
  poll();
  return {element: root, dispose() {
    flush();
    off();
    clearInterval(polling);
    window.removeEventListener('prism:open-script', onOpen);
    code.dispose();
  }};
}

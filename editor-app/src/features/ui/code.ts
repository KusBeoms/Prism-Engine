// 코드 칸: 처음에는 글 상자로 바로 쓸 수 있고, monaco 묶음을 다 읽으면 그 자리에서 바꾼다(못 읽으면 글 상자 그대로).
import {h} from '@prism/editor';
import type {CodeEditor, MonacoModule} from './code-types.js';

let loading: Promise<MonacoModule> | null = null;

/** code/monaco.js를 한 번만 읽는다. 묶음이 약 10 MB라 코드 칸을 처음 열 때 읽는다 */
function loadMonaco(): Promise<MonacoModule> {
  return loading ??= new Promise((ok, no) => {
    document.head.append(h('link', {rel: 'stylesheet', href: 'code/monaco.css'}));
    const s = h('script', {src: 'code/monaco.js'});
    s.onload = () => ok((globalThis as unknown as {prismMonaco: MonacoModule}).prismMonaco);
    s.onerror = () => {loading = null; no(new Error('code/monaco.js를 읽지 못함'));};
    document.head.append(s);
  });
}

function plain(host: HTMLElement): CodeEditor {
  const t = h('textarea', {class: 'pr-ui-code', spellcheck: false, ariaLabel: '코드'});
  host.replaceChildren(t);
  const saves: (() => void)[] = [];
  t.addEventListener('keydown', (e) => {
    if (e.key === 'Tab' && !t.readOnly) {
      e.preventDefault();
      t.setRangeText('  ', t.selectionStart, t.selectionEnd, 'end');
      t.dispatchEvent(new Event('input'));
    }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') {e.preventDefault(); saves.forEach((f) => f());}
  });
  return {
    open(_path, text, readOnly) {t.value = text; t.readOnly = readOnly;},
    get value() {return t.value;},
    set value(v) {if (t.value !== v) t.value = v;},
    focused: () => document.activeElement === t,
    onInput: (f) => t.addEventListener('input', f),
    onBlur: (f) => t.addEventListener('blur', f),
    onSave: (f) => void saves.push(f),
    dispose() {t.remove();},
  };
}

export interface CodeBox extends CodeEditor {element: HTMLElement}

export function codeBox(load: () => Promise<MonacoModule> = loadMonaco): CodeBox {
  const host = h('div', {class: 'pr-ui-codehost'});
  host.addEventListener('keydown', (e) => e.stopPropagation());  // 에디터 단축키(지우기 등)가 글 칸을 건드리지 않게
  let now = plain(host);
  let file: [string, boolean] | null = null;
  let closed = false;
  const hooks: ((c: CodeEditor) => void)[] = [];
  const hook = (f: (c: CodeEditor) => void) => {hooks.push(f); f(now);};
  let ready: MonacoModule | null = null;
  // 글 상자에 치는 중이면 커서를 뺏지 않고, 칸을 떠날 때 바꾼다
  const swap = () => {
    if (!ready || closed || now.focused()) return;
    const m = ready;
    ready = null;
    const text = now.value;
    host.replaceChildren();
    now = m.create(host);
    if (file) now.open(file[0], text, file[1]);
    hooks.forEach((f) => f(now));
  };
  now.onBlur(() => setTimeout(swap));
  load().then((m) => {ready = m; swap();}, (e) => console.warn('코드 편집기 대신 글 상자를 씀:', e));
  return {
    element: host,
    open(path, text, readOnly) {file = [path, readOnly]; now.open(path, text, readOnly);},
    get value() {return now.value;},
    set value(v) {now.value = v;},
    focused: () => now.focused(),
    onInput: (f) => hook((c) => c.onInput(f)),
    onBlur: (f) => hook((c) => c.onBlur(f)),
    onSave: (f) => hook((c) => c.onSave(f)),
    dispose() {closed = true; now.dispose();},
  };
}

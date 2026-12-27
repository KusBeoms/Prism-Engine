// 코드 편집기 묶음(monaco-editor, MIT). 크기가 커서 페이지(app.js)와 따로 묶고, 코드 칸을 처음 열 때 <script>로 읽는다.
// 게임 코드 타입: 앱 웹뷰의 window.prism 타입(prism.d.ts)과 엔진이 만든 명령 타입(prism-api.d.ts)을 그대로 넣어
// prism.call('…')의 명령 이름·인자·결과가 자동완성된다. 언어 분석은 웹 워커(code/*.worker.js)에서 돈다.
import * as monaco from 'monaco-editor/editor/editor.main.js';
import apiTypes from 'virtual:text/engine/bindings/ts/prism-api.d.ts';
import gameTypes from 'virtual:text/engine/bindings/ts/prism-game.d.ts';
import appTypes from 'virtual:text/engine/apps/app/ui/prism.d.ts';
import type {CodeEditor, MonacoModule} from './types.js';

const WORKERS: Record<string, string> = {typescript: 'ts', javascript: 'ts', css: 'css', html: 'html', json: 'json'};
const base = new URL('.', (document.currentScript as HTMLScriptElement).src).href;
(self as unknown as {MonacoEnvironment: unknown}).MonacoEnvironment = {
  getWorker: (_id: string, label: string) => new Worker(`${base}${WORKERS[label] ?? 'editor'}.worker.js`, {name: label}),
};

const {typescriptDefaults, javascriptDefaults} = monaco.typescript;
for (const d of [typescriptDefaults, javascriptDefaults]) {
  d.setCompilerOptions({
    target: monaco.typescript.ScriptTarget.ESNext, module: monaco.typescript.ModuleKind.ESNext,
    moduleResolution: monaco.typescript.ModuleResolutionKind.NodeJs, moduleDetection: 3 /* force: 화면 스크립트는 모두 모듈 */,
    strict: d === typescriptDefaults, allowJs: true, allowNonTsExtensions: true, noEmit: true,
  });
  d.addExtraLib(apiTypes, 'file:///prism/engine/bindings/ts/prism-api.d.ts');
  d.addExtraLib(gameTypes, 'file:///prism/engine/bindings/ts/prism-game.d.ts');
  d.addExtraLib(appTypes, 'file:///prism/engine/apps/app/ui/prism.d.ts');
}

// monaco의 TS 자동완성은 묻고 답하는 사이에 더 친 글까지 바꿀 범위에 넣는다. 그대로 두면 고를 때 뒤의 `')`까지 지워진다.
// 그사이 글이 바뀌었으면 범위를 물은 자리에서 끊는다(그 뒤에 친 글자는 편집기가 알아서 더한다). 언어 기능은 첫 파일을 열 때 등록되므로 그 전에 끼운다.
const register = monaco.languages.registerCompletionItemProvider;
monaco.languages.registerCompletionItemProvider = (language, provider) => register(language, {...provider, triggerCharacters: provider.triggerCharacters,
  resolveCompletionItem: provider.resolveCompletionItem?.bind(provider),
  async provideCompletionItems(model, position, context, token) {
    const version = model.getVersionId();
    const list = await provider.provideCompletionItems(model, position, context, token);
    if (!list || model.isDisposed() || model.getVersionId() === version) return list;
    for (const item of list.suggestions) {
      const r = item.range;
      if (r && 'endColumn' in r && r.endLineNumber === position.lineNumber && r.endColumn > position.column)
        item.range = {startLineNumber: r.startLineNumber, startColumn: r.startColumn, endLineNumber: position.lineNumber, endColumn: position.column};
    }
    return list;
  }});

const LANG: Record<string, string> = {ts: 'typescript', js: 'javascript', css: 'css', html: 'html', json: 'json', svg: 'xml', md: 'markdown'};
const css = (name: string) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
const color = (name: string, otherwise: string) => /^#[0-9a-f]{6}$/i.test(css(name)) ? css(name) : otherwise;

const uriOf = (path: string) => monaco.Uri.parse(`file:///ui/${path.split('/').map(encodeURIComponent).join('/')}`);

function create(host: HTMLElement): CodeEditor {
  monaco.editor.defineTheme('prism', {base: 'vs-dark', inherit: true, rules: [],
    colors: {'editor.background': color('--pr-bg-1', '#191a1e'), 'editorGutter.background': color('--pr-bg-1', '#191a1e'), 'focusBorder': '#00000000'}});
  const ed = monaco.editor.create(host, {
    theme: 'prism', automaticLayout: true, minimap: {enabled: false}, fontSize: 12, lineHeight: 19, tabSize: 2, insertSpaces: true, detectIndentation: false,
    scrollBeyondLastLine: false, fixedOverflowWidgets: true, model: null, ariaLabel: '코드', stickyScroll: {enabled: false},
    quickSuggestions: {other: true, comments: false, strings: true},  // 명령 이름은 따옴표 안에 쓴다
  });
  let model: monaco.editor.ITextModel | null = null;
  const libs: monaco.IDisposable[] = [];
  let quiet = false;
  const inputs: (() => void)[] = [];
  const blurs: (() => void)[] = [];
  const saves: (() => void)[] = [];
  const picks: ((line: number) => void)[] = [];
  let marks: monaco.editor.IEditorDecorationsCollection | null = null;
  ed.onDidBlurEditorText(() => blurs.forEach((f) => f()));
  ed.addCommand(monaco.KeyMod.CtrlCmd | monaco.KeyCode.KeyS, () => saves.forEach((f) => f()));
  const {MouseTargetType} = monaco.editor;
  ed.onMouseDown((e) => {
    const line = e.target.position?.lineNumber;
    if (line && (e.target.type === MouseTargetType.GUTTER_GLYPH_MARGIN || e.target.type === MouseTargetType.GUTTER_LINE_NUMBERS)) picks.forEach((f) => f(line));
  });
  return {
    open(path, text, readOnly) {
      const uri = uriOf(path);
      const old = model;
      if (old?.uri.toString() !== uri.toString()) {
        model = monaco.editor.createModel(text, LANG[path.split('.').pop() ?? ''] ?? 'plaintext', uri);
        model.onDidChangeContent(() => {if (!quiet) inputs.forEach((f) => f());});
        ed.setModel(model);
        old?.dispose();
      } else this.value = text;
      ed.updateOptions({readOnly});
    },
    get value() {return model?.getValue(monaco.editor.EndOfLinePreference.LF) ?? '';},
    // 밖(AI·되돌리기)에서 바뀐 글: 커서와 편집기 안 되돌리기를 남긴 채 바꾼다
    set value(text: string) {
      if (!model || this.value === text) return;
      quiet = true;
      model.pushEditOperations([], [{range: model.getFullModelRange(), text}], () => null);
      quiet = false;
    },
    focused: () => ed.hasTextFocus(),
    onInput: (f) => void inputs.push(f),
    onBlur: (f) => void blurs.push(f),
    onSave: (f) => void saves.push(f),
    project(files) {
      libs.splice(0).forEach((l) => l.dispose());
      for (const [path, text] of Object.entries(files)) if (path.endsWith('.ts')) libs.push(typescriptDefaults.addExtraLib(text, uriOf(path).toString()));
    },
    reveal(line) {
      ed.setPosition({lineNumber: line, column: 1});
      ed.revealLineInCenter(line);
      ed.focus();
    },
    marks(points, stopped) {
      marks ??= ed.createDecorationsCollection();
      const row = (line: number, options: monaco.editor.IModelDecorationOptions) => ({range: new monaco.Range(line, 1, line, 1), options});
      marks.set([...points.map((l) => row(l, {glyphMarginClassName: 'pr-code-point', glyphMarginHoverMessage: {value: '중단점'}})),
        ...(stopped ? [row(stopped, {isWholeLine: true, className: 'pr-code-stopped', linesDecorationsClassName: 'pr-code-here'})] : [])]);
    },
    onMark(f) {
      if (!picks.length) {  // 디버거를 쓰는 창에만 칸과 키를 단다
        ed.updateOptions({glyphMargin: true});
        ed.addCommand(monaco.KeyCode.F9, () => {
          const line = ed.getPosition()?.lineNumber;
          if (line) picks.forEach((k) => k(line));
        });
      }
      picks.push(f);
    },
    dispose() {libs.forEach((l) => l.dispose()); ed.dispose(); model?.dispose();},
  };
}

(globalThis as unknown as {prismMonaco: MonacoModule}).prismMonaco = {create, monaco};

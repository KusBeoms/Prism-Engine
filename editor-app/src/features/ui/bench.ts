// 2D 화면 작업대 (8단계): 왼쪽 화면·파일·요소 나무, 가운데 게임 화면 위 미리보기, 오른쪽 스타일, 아래 코드.
// 모든 고침은 ui.* 명령으로 한다(되돌리기·MCP와 같은 기록). 글을 고치면 조금 뒤 ui.file.set으로 넣고 미리보기를 다시 그린다.
import {codeBox, h, subscribe, type PanelContext, type PanelView, TOUCH} from '@prism/editor';
import {composeDocument, getDeclarations, selectorsFor, setDeclaration, STYLE_FIELDS} from './compose.js';
import {PreviewFrame, type PickedElement, type TreeNode} from './frame.js';
import {runtimeWith} from './runtime.js';
import {grabGame, readScreens, type UiScreen} from './service.js';

const SIZES: [string, number, number][] = [['1280×720', 1280, 720], ['1920×1080', 1920, 1080], ['390×844 (폰)', 390, 844]];
const LANG: Record<string, string> = {html: 'HTML', css: 'CSS', ts: 'TS', js: 'JS', json: 'JSON', svg: 'SVG', md: 'MD', txt: '글'};

export function uiBenchPanel(ctx: PanelContext): PanelView {
  const frame = new PreviewFrame();
  let screens: UiScreen[] = [];
  let screen = '';
  let file = '';
  let picked: PickedElement | null = null;
  let selector = '';
  let size = SIZES[0];
  let editing = false;  // 코드 칸에 아직 넣지 않은 글이 있다
  let pushTimer: ReturnType<typeof setTimeout> | null = null;
  let loadedHash = '';
  let loadedBlocked = false;

  const engine = () => ctx.engine();
  const call = (name: string, args: unknown) => {
    const e = engine();
    if (!e) return null;
    const r = e.tryCall(name, args);
    if (!r.ok) setStatus(r.error, true);
    return r.ok ? r.result : null;
  };
  const cur = () => screens.find((s) => s.name === screen);

  // ---- 틀
  const status = h('div', {class: 'pr-ui-status'});
  const setStatus = (msg: string, bad = false) => {
    status.textContent = msg;
    status.classList.toggle('bad', bad);
  };
  const screenList = h('div', {class: 'pr-ui-list', role: 'listbox', ariaLabel: '2D 화면'});
  const fileList = h('div', {class: 'pr-ui-list', role: 'listbox', ariaLabel: '파일'});
  const treeEl = h('div', {class: 'pr-ui-tree', role: 'tree', ariaLabel: '요소'});
  const newBtn = h('button', {class: 'pr-btn', textContent: '새 화면', title: 'ui.screen.add (처음 파일 만들기)'});
  const touchBtn = h('button', {class: 'pr-btn', textContent: '터치 조작', title: '휴대폰·태블릿의 스틱과 단추가 든 화면을 만든다. 터치 기기에서만 보인다'});
  const newFileBtn = h('button', {class: 'pr-btn', textContent: '새 파일', title: 'ui.file.set'});
  const left = h('div', {class: 'pr-ui-left'},
    h('div', {class: 'pr-ui-head'}, h('span', {textContent: '화면'}), newBtn, touchBtn), screenList,
    h('div', {class: 'pr-ui-head'}, h('span', {textContent: '파일'}), newFileBtn), fileList,
    h('div', {class: 'pr-ui-head'}, h('span', {textContent: '요소'})), treeEl);

  const sizeSel = h('select', {class: 'pr-select', title: '미리보기 크기'},
    ...SIZES.map(([label], i) => h('option', {value: String(i), textContent: label})));
  const pickBtn = h('button', {class: 'pr-btn', textContent: '요소 고르기', title: '미리보기에서 누른 요소를 고른다 (끄면 화면 단추가 동작한다)'});
  const bgBtn = h('button', {class: 'pr-btn', textContent: '게임 화면 다시 뜨기', title: '배경을 지금 3D 뷰로'});
  const shotBtn = h('button', {class: 'pr-btn', textContent: '그림 뜨기', title: 'ui.preview.capture: AI도 같은 그림을 ui.preview.get으로 본다'});
  const visBtn = h('button', {class: 'pr-btn', textContent: '앱에서 보이기', title: 'ui.screen.show'});
  pickBtn.setAttribute('aria-pressed', 'true');
  const picking = () => pickBtn.getAttribute('aria-pressed') === 'true';
  const backdrop = h('img', {class: 'pr-ui-backdrop', alt: ''});
  // 연 파일에 든 스크립트는 사람이 켜야 돈다
  const trustBtn = h('button', {class: 'pr-btn', textContent: '스크립트 켜기'});
  const trustBar = h('div', {class: 'pr-ui-trust', hidden: true},
    h('span', {textContent: '연 파일에 든 화면이라 스크립트를 막아 두었다. 스크립트는 엔진 명령을 부를 수 있으니 믿는 파일만 켜세요.'}), trustBtn);
  const stageInner = h('div', {class: 'pr-ui-stage-inner'}, backdrop, frame.iframe);
  const stage = h('div', {class: 'pr-ui-stage'}, stageInner);
  const center = h('div', {class: 'pr-ui-center'},
    h('div', {class: 'pr-ui-toolbar'}, sizeSel, pickBtn, bgBtn, visBtn, shotBtn), trustBar, stage);

  const selSel = h('select', {class: 'pr-select', title: '고칠 규칙 (CSS 선택자)'});
  const cssFileSel = h('select', {class: 'pr-select', title: '규칙을 쓸 CSS 파일'});
  const styleRows = h('div', {class: 'pr-ui-style'});
  const right = h('div', {class: 'pr-ui-right'},
    h('div', {class: 'pr-ui-head'}, h('span', {textContent: '스타일'})),
    h('label', {class: 'pr-ui-field'}, h('span', {textContent: '규칙'}), selSel),
    h('label', {class: 'pr-ui-field'}, h('span', {textContent: '파일'}), cssFileSel), styleRows);

  const tabs = h('div', {class: 'pr-ui-tabs', role: 'tablist'});
  const code = codeBox();
  const bottom = h('div', {class: 'pr-ui-bottom'}, h('div', {class: 'pr-ui-codebar'}, tabs, status), code.element);
  const root = h('div', {class: 'pr-ui-bench'}, left, center, right, bottom);

  // ---- 미리보기
  const fit = () => {
    const [, w, hgt] = size;
    Object.assign(stageInner.style, {width: `${w}px`, height: `${hgt}px`});
    const r = stage.getBoundingClientRect();
    const k = Math.max(0.01, Math.min(1, (r.width - 16) / w, (r.height - 16) / hgt));
    stageInner.style.transform = `scale(${k})`;
    stageInner.style.left = `${Math.round((r.width - w * k) / 2)}px`;
    stageInner.style.top = `${Math.round((r.height - hgt * k) / 2)}px`;
  };
  // 배경: 지금 3D 뷰 카메라로 본 게임 화면 (3D 뷰 창이 가려져 있어도 화면 밖에서 그린다)
  // 못 받으면(3D 뷰가 아직 준비되지 않았거나 그리기가 느릴 때) 작업대가 떠 있는 동안 다시 받는다
  let grabbing = false;
  let again = false;  // 받는 동안 크기나 엔진이 바뀌었다
  let disposed = false;
  let retry: ReturnType<typeof setTimeout> | undefined;
  const grabBackdrop = async () => {
    const e = engine();
    if (!e || disposed) return;
    if (grabbing) {
      again = true;
      return;
    }
    grabbing = true;
    clearTimeout(retry);
    // 배경은 반 크기로 뜬다 (늘려 보여도 충분하고, 소프트웨어 그리기에서도 빠르다)
    const k = Math.min(1, 640 / size[1]);
    const img = await grabGame(e, Math.round(size[1] * k), Math.round(size[2] * k), 90000).finally(() => {grabbing = false;});
    if (disposed) return;
    if (img) backdrop.src = img.src;
    if (again) {
      again = false;
      void grabBackdrop();
    } else if (!img) retry = setTimeout(() => void grabBackdrop(), 2000);
  };
  const reload = () => {
    const s = cur();
    if (!s) {
      frame.iframe.removeAttribute('src');
      return;
    }
    const blocked = engine()?.scriptsBlocked ?? false;
    loadedBlocked = blocked;
    trustBar.hidden = !blocked;
    const {html, problems} = composeDocument(s.files, s.entry, runtimeWith(TOUCH), !blocked);
    loadedHash = JSON.stringify(s.files);
    setStatus(problems.length ? problems.join(' · ') : `${s.name}: 미리보기 새로 그림`, problems.length > 0);
    const st = engine()?.tryCall('ui.state.get');
    if (st?.ok) frame.setState((st.result as {values?: Record<string, unknown>}).values ?? {});
    void frame.load(html).then(() => frame.setPicking(picking()));
  };
  trustBtn.onclick = () => {
    const e = engine();
    e?.allowScripts();
    reload();
  };
  frame.onCall = (name, args) => {
    if (loadedBlocked) throw new Error('스크립트를 막아 둔 화면');
    const r = engine()?.tryCall(name, args);
    if (!r) throw new Error('엔진이 아직 없음');
    if (!r.ok) throw new Error(r.error);
    return r.result;
  };
  frame.onError = (m) => setStatus(`미리보기 오류: ${m}`, true);
  frame.onTree = (t) => drawTree(t);
  frame.onPicked = (el) => {
    picked = el;
    const cands = selectorsFor({id: el.id, classes: el.classes, path: el.css});
    selector = cands.includes(selector) ? selector : cands[0] ?? '';
    selSel.replaceChildren(...cands.map((c) => h('option', {value: c, textContent: c, selected: c === selector})));
    drawStyle();
    for (const row of treeEl.querySelectorAll('.pr-ui-node')) row.classList.toggle('sel', (row as HTMLElement).dataset.path === el.path.join('.'));
  };

  // ---- 왼쪽
  const drawScreens = () => {
    screenList.replaceChildren(...screens.map((s) => {
      const row = h('div', {class: `pr-ui-row${s.name === screen ? ' sel' : ''}`, role: 'option', title: `진입 ${s.entry}`},
        h('span', {textContent: s.name}), h('span', {class: 'pr-ui-dim', textContent: s.visible ? '보임' : '숨김'}));
      row.dataset.screen = s.name;
      row.onclick = () => openScreen(s.name);
      return row;
    }));
    if (!screens.length) screenList.append(h('div', {class: 'pr-ui-empty', textContent: '화면이 없다. 새 화면을 누른다'}));
    visBtn.textContent = cur()?.visible ? '앱에서 숨기기' : '앱에서 보이기';
  };
  const drawFiles = () => {
    const s = cur();
    const names = s ? Object.keys(s.files).sort() : [];
    fileList.replaceChildren(...names.map((f) => {
      const ext = f.split('.').pop() ?? '';
      const row = h('div', {class: `pr-ui-row${f === file ? ' sel' : ''}`, role: 'option'},
        h('span', {textContent: f}), h('span', {class: 'pr-ui-dim', textContent: LANG[ext] ?? ext}));
      row.dataset.file = f;
      row.onclick = () => openFile(f);
      return row;
    }));
    tabs.replaceChildren(...names.filter((f) => !(f.endsWith('.js') && names.includes(f.slice(0, -3) + '.ts'))).map((f) => {
      const t = h('button', {class: `pr-ui-tab${f === file ? ' on' : ''}`, textContent: f, role: 'tab'});
      t.onclick = () => openFile(f);
      return t;
    }));
    const css = names.filter((f) => f.endsWith('.css'));
    const keep = cssFileSel.value;
    cssFileSel.replaceChildren(...css.map((f) => h('option', {value: f, textContent: f, selected: f === keep})));
  };
  const drawTree = (t: TreeNode) => {
    const rows: HTMLElement[] = [];
    const walk = (n: TreeNode, depth: number) => {
      const label = `${n.tag}${n.id ? `#${n.id}` : ''}${n.classes.length ? `.${n.classes.join('.')}` : ''}`;
      const row = h('div', {class: 'pr-ui-node', role: 'treeitem', title: n.text},
        h('span', {textContent: label}), h('span', {class: 'pr-ui-dim', textContent: n.text}));
      row.style.paddingLeft = `${6 + depth * 12}px`;
      row.dataset.path = n.path.join('.');
      row.onclick = () => frame.select(n.path);
      rows.push(row);
      n.children.forEach((c) => walk(c, depth + 1));
    };
    walk(t, 0);
    treeEl.replaceChildren(...rows);
  };
  let shown = '';  // 코드 칸에 연 파일
  const showFile = (s: UiScreen | undefined, f: string) => {
    const readOnly = !!s && f.endsWith('.js') && (f.slice(0, -3) + '.ts') in s.files;
    shown = `${screen}/${f}`;
    code.open(shown, s?.files[f] ?? '', readOnly);
    code.element.title = readOnly ? '.ts를 바꿔 만든 파일이라 읽기만 한다' : '';
  };
  const openFile = (f: string) => {
    flush();
    file = f;
    const s = cur();
    showFile(s, f);
    editing = false;
    drawFiles();
  };
  const openScreen = (name: string) => {
    flush();
    screen = name;
    picked = null;
    const s = cur();
    file = s ? (s.entry in s.files ? s.entry : Object.keys(s.files)[0] ?? '') : '';
    drawScreens();
    openFile(file);
    drawStyle();
    reload();
  };

  // ---- 코드: 조금 쉬면 넣는다 (한 번 넣기가 되돌리기 하나)
  const flush = () => {
    if (pushTimer) clearTimeout(pushTimer);
    pushTimer = null;
    if (!editing || !screen || !file) return;
    editing = false;
    call('ui.file.set', {name: screen, path: file, text: code.value});
  };
  code.onInput(() => {
    editing = true;
    if (pushTimer) clearTimeout(pushTimer);
    pushTimer = setTimeout(flush, 700);
  });
  code.onBlur(flush);
  code.onSave(flush);

  // ---- 스타일: 고른 요소 규칙의 속성 (빈 칸이면 규칙에서 뺀다)
  const drawStyle = () => {
    const s = cur();
    const cssFile = cssFileSel.value;
    if (!s || !picked || !selector || !cssFile) {
      styleRows.replaceChildren(h('div', {class: 'pr-ui-empty', textContent: picked ? 'CSS 파일이 없다' : '미리보기나 요소 나무에서 요소를 고른다'}));
      return;
    }
    const decl = getDeclarations(s.files[cssFile] ?? '', selector);
    styleRows.replaceChildren(...STYLE_FIELDS.map((f) => {
      const now = picked!.computed[f.prop === 'background' ? 'background-color' : f.prop] ?? '';
      const input = h('input', {class: 'pr-input', value: decl[f.prop] ?? '', placeholder: now || f.hint || ''});
      input.dataset.prop = f.prop;
      input.addEventListener('keydown', (e) => {
        e.stopPropagation();
        if (e.key === 'Enter') input.blur();
      });
      input.addEventListener('change', () => {
        const sc = cur();
        if (!sc) return;
        let next: string;
        try {
          next = setDeclaration(sc.files[cssFile] ?? '', selector, f.prop, input.value);
        } catch (err) {
          setStatus((err as Error).message, true);
          return;
        }
        call('ui.file.set', {name: sc.name, path: cssFile, text: next});
      });
      return h('label', {class: 'pr-ui-field'}, h('span', {textContent: f.label, title: f.prop}), input);
    }));
  };
  selSel.onchange = () => {
    selector = selSel.value;
    drawStyle();
  };
  cssFileSel.onchange = drawStyle;

  // ---- 단추
  // 알림은 다음 프레임에야 오므로 목록을 바로 다시 읽는다
  const openNew = (name: string) => {
    screens = readScreens(engine()!);
    openScreen(name);
  };
  newBtn.onclick = () => {
    const taken = new Set(screens.map((s) => s.name));
    let name = 'hud';
    for (let i = 2; taken.has(name); ++i) name = `screen-${i}`;
    if (call('ui.screen.add', {name})) openNew(name);
  };
  touchBtn.onclick = () => {
    if (screens.some((s) => s.name === 'touch')) openScreen('touch');
    else if (call('ui.screen.add', {name: 'touch', kind: 'touch'})) openNew('touch');
  };
  newFileBtn.onclick = () => {
    if (!screen) return;
    const taken = new Set(Object.keys(cur()?.files ?? {}));
    let f = 'new.css';
    for (let i = 2; taken.has(f); ++i) f = `new-${i}.css`;
    if (call('ui.file.set', {name: screen, path: f, text: ''})) {
      refresh();
      openFile(f);
    }
  };
  sizeSel.onchange = () => {
    size = SIZES[Number(sizeSel.value)] ?? SIZES[0];
    fit();
    void grabBackdrop();
  };
  pickBtn.onclick = () => {
    pickBtn.setAttribute('aria-pressed', String(!picking()));
    frame.setPicking(picking());
  };
  bgBtn.onclick = () => void grabBackdrop();
  visBtn.onclick = () => {
    const s = cur();
    if (s) call('ui.screen.show', {name: s.name, visible: !s.visible});
  };
  shotBtn.onclick = async () => {
    const s = cur();
    if (!s) return;
    const r = call('ui.preview.capture', {name: s.name, width: size[1], height: size[2]});
    if (!r) return;
    setStatus('그림 뜨는 중…');
    for (let i = 0; i < 40; ++i) {
      await new Promise((res) => setTimeout(res, 250));
      const g = engine()?.tryCall('ui.preview.get', {name: s.name});
      if (g?.ok && (g.result as {ready?: boolean}).ready) {
        setStatus(`그림을 떴다 (${size[1]}×${size[2]}). AI는 ui_preview_get으로 같은 그림을 본다`);
        return;
      }
    }
    setStatus('그림을 받지 못함', true);
  };

  // ---- 엔진이 바뀌면 (사람·AI 모두)
  const refresh = () => {
    const e = engine();
    if (!e) return;
    screens = readScreens(e);
    if (!cur()) screen = screens[0]?.name ?? '';
    const s = cur();
    if (s && !(file in s.files)) file = s.entry in s.files ? s.entry : Object.keys(s.files)[0] ?? '';
    drawScreens();
    drawFiles();
    if (shown !== `${screen}/${file}`) showFile(s, file);
    else if (s && !editing && !code.focused()) {
      const text = s.files[file] ?? '';
      if (code.value !== text) code.value = text;
    }
    if (s && (JSON.stringify(s.files) !== loadedHash || loadedBlocked !== e.scriptsBlocked)) reload();
    else if (!s) reload();
    drawStyle();
  };
  const off = subscribe(ctx, ['history', 'engine'], refresh);
  const stateTimer = setInterval(() => {
    const st = engine()?.tryCall('ui.state.get');
    if (st?.ok) frame.setState((st.result as {values?: Record<string, unknown>}).values ?? {});
  }, 500);
  const ro = new ResizeObserver(fit);
  ro.observe(stage);
  queueMicrotask(() => {
    fit();
    refresh();
    void grabBackdrop();
  });
  // 엔진이 늦게 준비되면 그때 배경을 뜬다
  const offEngine = ctx.topics.on('engine', () => void grabBackdrop());
  return {
    element: root,
    dispose() {
      disposed = true;
      clearTimeout(retry);
      flush();
      off();
      offEngine();
      ro.disconnect();
      clearInterval(stateTimer);
      frame.dispose();
      code.dispose();
    },
  };
}

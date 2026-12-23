import {h, type EditorApp, type PanelView, type UpdateState} from '@prism/editor';

/** 상태를 사람이 읽을 한 줄로 */
export function updateText(s: UpdateState): string {
  switch (s.phase) {
    case 'checking': return '새 버전을 확인하는 중…';
    case 'latest': return '최신 버전입니다';
    case 'downloading': return `${s.version} 받는 중… ${Math.round((s.progress ?? 0) * 100)}%`;
    case 'ready': return `${s.version}을(를) 받았습니다. 앱을 끄거나 다시 시작하면 바뀝니다`;
    case 'manual': return `새 버전 ${s.version}이(가) 있습니다. 릴리즈 쪽에서 받아 주세요`;
    case 'error': return '확인하지 못했습니다';
    default: return '';
  }
}

/** 저장 안 한 것이 있으면 다시 시작하지 않는다 */
function restart(app: EditorApp): void {
  const r = app.engine()?.tryCall('file.status');
  if (r?.ok && (r.result as {scenes?: {dirty?: boolean}[]}).scenes?.some((s) => s.dirty)) return app.notify('warn', '저장하지 않은 것이 있습니다. 저장한 뒤 다시 시작하세요');
  app.updates?.apply();
}

function watch(app: EditorApp, fn: (s: UpdateState) => void): (() => void) | undefined {
  void app.updates?.get().then(fn);
  return app.updates?.onChange(fn);
}

/** 위 띠 단추: 손댈 일이 있을 때만 보인다 */
export function updateButton(app: EditorApp): HTMLElement | null {
  if (!app.updates) return null;
  const b = h('button', {class: 'pr-update', hidden: true});
  let ready = false;
  b.addEventListener('click', () => ready ? restart(app) : app.showPanel('updates'));
  watch(app, (s) => {
    ready = s.phase === 'ready';
    b.hidden = !ready && s.phase !== 'manual';
    b.textContent = ready ? `${s.version}로 다시 시작` : `새 버전 ${s.version}`;
    b.title = s.message ?? updateText(s);
  });
  return b;
}

export function updatePanel(app: EditorApp): PanelView {
  const {updates} = app;
  if (!updates) return {element: h('div', {class: 'pr-empty'}, '이 판은 자동 업데이트가 없습니다')};
  const version = h('div', {class: 'pr-update-version'});
  const text = h('div', {}), why = h('div', {class: 'pr-help'});
  const bar = h('progress', {max: 1, hidden: true});
  const go = h('button', {class: 'primary', hidden: true}, '다시 시작');
  const check = h('button', {}, '지금 확인');
  const page = h('button', {}, '릴리즈 쪽 열기');
  const auto = h('input', {type: 'checkbox'});
  go.addEventListener('click', () => restart(app));
  check.addEventListener('click', () => updates.check());
  page.addEventListener('click', () => updates.openPage());
  auto.addEventListener('change', () => updates.setAuto(auto.checked));
  const dispose = watch(app, (s) => {
    version.textContent = `Prism Engine ${s.current}`;
    text.textContent = updateText(s);
    why.textContent = s.message ?? '';
    bar.hidden = s.phase !== 'downloading';
    bar.value = s.progress ?? 0;
    go.hidden = s.phase !== 'ready';
    check.disabled = s.phase === 'checking' || s.phase === 'downloading' || s.phase === 'ready';
    auto.checked = s.auto;
  });
  return {dispose, element: h('div', {class: 'pr-update-panel'}, version, text, bar, why, h('div', {class: 'pr-fx-actions'}, go, check, page),
    h('label', {}, auto, ' 새 버전을 저절로 확인하고 받기'))};
}

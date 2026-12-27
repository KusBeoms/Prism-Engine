// 표정 창: 고른 모델의 표정(모프)을 막대로 섞고 키로 찍는다. morph.* 명령만 부른다(MCP와 같은 명령, 같은 기록).
import {groupedRange, h, panelFrame, subscribe, type PanelContext, type PanelView} from '@prism/editor';

interface Info {id: number; animator: number; morphs: {name: string; value: number; vertices: number}[]}

export function facePanel(ctx: PanelContext): PanelView {
  const find = h('input', {type: 'search', className: 'pr-input', placeholder: '표정 찾기'});
  const key = h('button', {textContent: '표정 키 찍기', title: '재생 헤드 자리에 지금 표정을 키로 찍는다 (morph.key)'});
  const zero = h('button', {textContent: '모두 0으로', title: '표정을 모두 지운다 (morph.set)'});
  const note = h('span', {class: 'pr-badge'});
  const {root, body} = panelFrame([find, zero, key, h('span', {class: 'pr-vt-spacer'}), note]);
  let info: Info | null = null, made = '';
  let rows: {el: HTMLElement; name: string; set(v: number): void; end(): void}[] = [];
  const call = (name: string, args: Record<string, unknown>) => {
    const r = ctx.engine()?.tryCall(name, args);
    note.textContent = r && !r.ok ? r.error : '';
    note.classList.toggle('error', !!r && !r.ok);
  };
  const put = (name: string, v: number) => {if (info && Number.isFinite(v)) call('morph.set', {id: info.id, weights: {[name]: Math.min(4, Math.max(-4, v))}});};
  key.onclick = () => {if (info) call('morph.key', {id: info.id});};
  zero.onclick = () => {if (info) call('morph.set', {id: info.id, weights: {}, reset: true});};
  const filter = () => rows.forEach((r) => {r.el.hidden = !r.name.toLowerCase().includes(find.value.trim().toLowerCase());});
  find.addEventListener('input', filter);
  find.addEventListener('keydown', (e) => e.stopPropagation());
  const load = () => {
    const r = ctx.engine()?.tryCall('morph.info', {});
    info = r?.ok ? r.result as Info : null;
    for (const el of [find, zero, key]) el.disabled = !info;
    key.disabled = !info?.animator;
    const want = info ? `${info.id}\n${info.morphs.map((m) => m.name).join('\n')}` : '';
    if (want !== made || !body.childElementCount) {
      made = want;
      rows.forEach((x) => x.end());
      rows = (info?.morphs ?? []).map((m) => {
        const num = h('input', {type: 'number', className: 'pr-input', step: '0.05'});
        num.setAttribute('aria-label', `${m.name} 값`);
        num.addEventListener('change', () => put(m.name, Number(num.value)));
        num.addEventListener('keydown', (e) => {if (e.key === 'Enter') num.blur(); e.stopPropagation();});
        const range = groupedRange(ctx, m.name, {min: 0, max: 1, step: 0.01}, (v) => {num.value = String(v); put(m.name, v);});
        const el = h('div', {class: 'pr-field-row'}, h('span', {class: 'pr-label', title: `정점 ${m.vertices}개`}, m.name), h('div', {class: 'pr-cell pr-slider'}, range.el, num));
        return {el, name: m.name, end: range.end, set: (v: number) => {range.set(v); if (document.activeElement !== num) num.value = String(Math.round(v * 1000) / 1000);}};
      });
      body.replaceChildren(...(info ? [h('div', {class: 'pr-controls'}, ...rows.map((x) => x.el))]
        : [h('div', {class: 'pr-empty'}, '표정이 든 모델을 고르세요. glTF의 모프 타깃(blend shape)이 표정으로 들어옵니다.')]));
      filter();
    }
    info?.morphs.forEach((m, i) => rows[i]?.set(m.value));
  };
  const off = subscribe(ctx, ['selection', 'nodes', 'history', 'engine'], load);
  load();
  return {element: root, dispose: () => {off(); rows.forEach((x) => x.end());}};
}

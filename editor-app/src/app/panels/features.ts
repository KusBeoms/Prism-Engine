// 기능 창: 광원·그리기, 환경·날씨, 입자, 물, 물리, 애니메이션, 소리, 길 찾기, 도시·지형, 월드 셀, 성능, 셰이더·재질, 플러그인, 레이어, MCP, 2D 화면.
// 창마다 그 기능의 엔진 명령 묶음(이름 앞부분)을 보여 준다.
// - 위: 상태 명령(읽기만)을 변경 토픽이 올 때마다 다시 불러 값을 보인다
// - 아래: 그 묶음의 명령. 누르면 그 명령 스키마로 만든 칸(MCP 도구 입력과 같은 스키마)과 실행 단추가 열린다
// 그래서 사람이 창에서 하는 일과 AI가 MCP로 하는 일이 같은 명령, 같은 되돌리기 기록이다.
import {buildForm} from '../../../../editor/forms.js';
import type {ObjectSchema} from '../../../../kernel/schema.js';
import type {PanelDef} from '../dock.js';
import {icon} from '../icons.js';
import {h, panelFrame, subscribe, type PanelContext} from './common.js';
import type {EditorTopics} from '../topics.js';
import {section, type CustomPanel} from './controls.js';
import {firePanel, particlePanel, waterPanel} from './effects.js';
import {environmentPanel} from './environment.js';
import {audioPanel} from './audio.js';
import {cityPanel} from './city.js';
import {renderPanel} from './render.js';

export interface FeatureDef {
  id: string;
  title: string;
  /** 이 창에 넣을 명령 이름 앞부분(예: "light.") */
  prefixes: string[];
  /** 자동으로 불러 보일 읽기 명령(입력 없이 부를 수 있는 것) */
  status: string[];
  /** 상태를 다시 읽을 토픽 */
  refresh?: (keyof EditorTopics)[];
  /** 상태와 명령 사이에 넣을 이 창만의 칸(예: MCP 승인 목록). 상태를 다시 읽을 때 함께 다시 그린다 */
  extra?: (ctx: PanelContext, refresh: () => void) => HTMLElement | null;
  /** 사람이 바로 쓰는 칸(막대·단추). 있으면 이것이 앞에 오고, 상태 값과 명령 목록은 아래에 접어 둔다 */
  panel?: (ctx: PanelContext) => CustomPanel;
}

/** MCP 사람 확인: 기다리는 AI 요청마다 승인·거절 단추 (ImGui MCP 패널과 같다) */
export function mcpPendingBox(ctx: PanelContext, refresh: () => void): HTMLElement | null {
  const engine = ctx.engine();
  if (!engine) return null;
  const r = engine.tryCall('mcp.pending', {});
  const list = r.ok ? ((r.result as {pending?: {id: number; title: string; command: string; args: unknown; seconds_ago: number}[]}).pending ?? []) : [];
  const box = h('section', {class: 'pr-component pr-mcp-pending'}, h('div', {class: 'pr-component-header'}, h('span', {}, `AI 요청 확인 (${list.length})`)));
  if (!list.length) box.append(h('div', {class: 'pr-empty'}, '기다리는 AI 요청이 없음. MCP 설정의 approval을 켜면 AI가 바꾸기 전에 여기서 확인한다'));
  for (const p of list) {
    const ok = h('button', {textContent: '승인'});
    const no = h('button', {textContent: '거절'});
    const act = (command: 'mcp.approve' | 'mcp.reject') => {
      ctx.engine()?.tryCall(command, {id: p.id});
      refresh();
    };
    ok.addEventListener('click', () => act('mcp.approve'));
    no.addEventListener('click', () => act('mcp.reject'));
    const row = h('div', {class: 'pr-field-row'}, h('span', {class: 'pr-label', title: JSON.stringify(p.args).slice(0, 2000)}, `${p.title} (${p.seconds_ago}초 전)`), ok, no);
    row.dataset.pending = String(p.id);
    box.append(row);
  }
  return box;
}

export const FEATURES: FeatureDef[] = [
  {id: 'f-light', title: '광원·그리기', prefixes: ['light.', 'render.', 'probe.', 'post.'], status: ['render.mode', 'light.list', 'render.info', 'probe.info'], panel: renderPanel},
  {id: 'f-env', title: '환경·날씨', prefixes: ['time.', 'weather.', 'wind.', 'environment.'], status: ['time.get', 'weather.get', 'wind.get'], panel: environmentPanel},
  {id: 'f-fx', title: '입자', prefixes: ['particles.'], status: ['particles.info'], panel: particlePanel},
  {id: 'f-water', title: '물', prefixes: ['water.'], status: ['water.info'], panel: waterPanel},
  {id: 'f-fire', title: '불·폭발·자국', prefixes: ['fx.', 'fire.'], status: ['fx.info'], panel: firePanel},
  {id: 'f-physics', title: '물리', prefixes: ['physics.', 'play.'], status: ['physics.info', 'play.state']},
  {id: 'f-anim', title: '애니메이션', prefixes: ['anim.'], status: ['anim.info']},
  {id: 'f-audio', title: '소리', prefixes: ['audio.'], status: ['audio.info', 'audio.contact.info', 'audio.env.info', 'audio.ambience.info'], panel: audioPanel},
  {id: 'f-socket', title: '메시 소켓', prefixes: ['socket.', 'attach.'], status: ['socket.list']},
  {id: 'f-nav', title: '길 찾기·군중', prefixes: ['nav.'], status: ['nav.info', 'nav.sim.info']},
  {id: 'f-city', title: '도시·지형', prefixes: ['city.', 'terrain.', 'place.'], status: ['city.info'], panel: cityPanel},
  {id: 'f-world', title: '월드 셀', prefixes: ['world.'], status: ['world.cells']},
  {id: 'f-perf', title: '성능', prefixes: ['perf.'], status: ['perf.stats', 'perf.memory'], refresh: ['nodes', 'history']},
  {id: 'f-material', title: '셰이더·재질', prefixes: ['shader.', 'material.', 'texlib.'], status: ['shader.list', 'texlib.status']},
  {id: 'f-plugin', title: '플러그인', prefixes: ['plugin.'], status: ['plugin.list']},
  {id: 'f-layer', title: '레이어', prefixes: ['layer.'], status: ['layer.list']},
  {id: 'f-mcp', title: 'MCP', prefixes: ['mcp.'], status: ['mcp.status', 'mcp.activity'], refresh: ['nodes', 'history', 'log'], extra: mcpPendingBox},
  {id: 'f-edit', title: '편집 도구', prefixes: ['transform.', 'align.', 'array.', 'curve.', 'layout.', 'mesh.', 'prefab.', 'selection.', 'cursor.', 'measure.', 'decal.', 'node.'],
    status: ['selection.get', 'cursor.get']},
  {id: 'f-scenes', title: '씬 목록', prefixes: ['scene.list', 'scene.new', 'scene.open', 'scene.clone', 'scene.remove'], status: ['scene.list']},
  {id: 'f-settings', title: '설정·단축키·복구', prefixes: ['settings.', 'keymap.', 'help.', 'file.status', 'file.autosave', 'file.recover', 'log.clear'],
    status: ['settings.get', 'file.status']},
  // 7단계: 게임의 2D 화면(HTML·CSS·TS) 목록과 게임 상태 값. 빌드한 앱(prism_app)이 같은 명령으로 웹뷰에 띄운다
  {id: 'f-ui', title: '2D 화면', prefixes: ['ui.screen.', 'ui.state.'], status: ['ui.screen.list', 'ui.state.get'], refresh: ['history', 'engine']},
];

/** 상태 값 하나를 짧게: 숫자·글은 그대로, 배열은 길이, 객체는 칸 수 */
export function summarize(v: unknown): string {
  if (v === null || v === undefined) return '—';
  if (typeof v === 'number') return Number.isInteger(v) ? String(v) : v.toFixed(3);
  if (typeof v === 'string' || typeof v === 'boolean') return String(v);
  if (Array.isArray(v)) return v.length <= 4 && v.every((x) => typeof x === 'number') ? `[${v.map((x) => summarize(x)).join(', ')}]` : `${v.length}개`;
  return `{${Object.keys(v as object).length}칸}`;
}

type Schemaish = {title?: string; description?: string; properties?: Record<string, Schemaish>; items?: Schemaish};

/** 키 이름을 읽기 좋게: 스키마 제목이 있으면 그것, 없으면 밑줄을 띄어쓰기로 */
export function labelFor(key: string, schema?: Schemaish): string {
  return schema?.properties?.[key]?.title ?? key.replace(/_/g, ' ');
}

/** 결과 값을 이름·값 표로. 객체와 객체 배열은 접힌 줄로 두고 누르면 펼친다 */
export function kvTable(value: unknown, schema?: Schemaish): HTMLElement {
  const dl = h('dl', {class: 'pr-kv'});
  const entries: [string, unknown][] = Array.isArray(value)
    ? value.map((v, i) => [String(i + 1), v])
    : value && typeof value === 'object' ? Object.entries(value as Record<string, unknown>) : [['값', value]];
  if (!entries.length) dl.append(h('dd', {class: 'pr-kv-more off'}, '비어 있음'));
  for (const [k, v] of entries) {
    const sub = Array.isArray(value) ? schema?.items : schema?.properties?.[k];
    const label = Array.isArray(value) ? k : labelFor(k, schema);
    const nested = v !== null && typeof v === 'object' && !(Array.isArray(v) && v.length <= 4 && v.every((x) => typeof x === 'number'));
    if (!nested) {
      const dd = h('dd', {}, typeof v === 'boolean' ? (v ? '켜짐' : '꺼짐') : summarize(v));
      if (typeof v === 'boolean') dd.className = v ? 'on' : 'off';
      dl.append(h('dt', {title: sub?.description ?? k}, label), dd);
      continue;
    }
    const n = Array.isArray(v) ? v.length : Object.keys(v as object).length;
    const btn = h('button', {class: 'pr-disclosure'}, icon('chevron', 12), h('span', {}, label));
    btn.setAttribute('aria-expanded', 'false');
    const count = h('dd', {class: 'off'}, Array.isArray(v) ? `${n}개` : `값 ${n}개`);
    const dt = h('dt', {title: sub?.description ?? k}, btn);
    let open: HTMLElement | null = null;
    btn.addEventListener('click', () => {
      if (open) {open.remove(); open = null; btn.setAttribute('aria-expanded', 'false'); return;}
      open = kvTable(v, sub);
      count.after(open);
      btn.setAttribute('aria-expanded', 'true');
    });
    dl.append(dt, count);
  }
  return dl;
}

export function featurePanel(def: FeatureDef, ctx: PanelContext): PanelDef {
  return {
    component: def.id, title: def.title,
    create() {
      const {root, body} = panelFrame();
      const statusBox = h('div', {class: 'pr-feature-status'});
      const actions = h('div', {class: 'pr-feature-actions'});
      const values = def.panel ? section('자세한 값', false, statusBox) : null;
      const custom = h('div');
      let panel: CustomPanel | null = null;
      if (values) {
        body.append(custom, values, section('모든 명령', false, actions));
        values.addEventListener('toggle', () => renderStatus());
      } else body.append(statusBox, actions);
      const renderStatus = () => {
        const engine = ctx.engine();
        if (!engine) return;
        panel?.refresh();
        if (values && !values.open) return;
        const meta = new Map(engine.list().map((c) => [c.name, c]));
        statusBox.replaceChildren(...def.status.map((name) => {
          const schema = meta.get(name)?.schema as (Schemaish & {'x-result'?: Schemaish}) | undefined;
          const title = schema?.title ?? name;
          const block = h('section', {class: 'pr-feature-block'}, h('div', {class: 'pr-section-title', title: name}, title));
          block.dataset.command = name;
          const r = engine.tryCall(name, {});
          if (!r.ok) block.append(h('div', {class: 'pr-empty'}, r.error));
          else block.append(kvTable(r.result, schema?.['x-result']));
          return block;
        }));
        const extra = def.extra?.(ctx, renderStatus);
        if (extra) statusBox.append(extra);
      };
      const renderActions = () => {
        const engine = ctx.engine();
        if (!engine) return;
        if (def.panel) {
          panel?.dispose();
          panel = def.panel(ctx);
          custom.replaceChildren(panel.el);
        }
        const cmds = engine.list().filter((c) => def.prefixes.some((p) => c.name.startsWith(p)))
          .sort((a, b) => a.name.localeCompare(b.name));
        actions.replaceChildren(h('div', {class: 'pr-section-title'}, '할 수 있는 일'), ...cmds.map((c) => {
          const title = String((c.schema as {title?: string}).title ?? c.name);
          const head = h('button', {class: 'pr-feature-cmd', title: `${c.description}\n(${c.name})`}, icon('chevron', 12), h('span', {}, title));
          const wrap = h('div', {class: 'pr-feature-item'}, head);
          wrap.dataset.command = c.name;
          head.addEventListener('click', () => {
            const open = wrap.querySelector('.pr-feature-form');
            if (open) {open.remove(); wrap.classList.remove('open'); return;}
            wrap.classList.add('open');
            const schema = Object.fromEntries(Object.entries(c.schema).filter(([k]) => !k.startsWith('x-'))) as unknown as ObjectSchema;
            const form = buildForm({...schema, properties: schema.properties ?? {}});
            const run = h('button', {class: 'primary', textContent: c.schema['x-readonly'] ? '보기' : '실행'});
            const out = h('div', {class: 'pr-feature-out', hidden: true});
            run.addEventListener('click', () => {
              const r = ctx.engine()?.tryCall(c.name, form.value());
              if (!r) return;
              out.hidden = false;
              out.classList.toggle('error', !r.ok);
              const xr = (c.schema as {'x-result'?: Schemaish})['x-result'];
              if (r.ok) out.replaceChildren(r.result === null || r.result === undefined ? h('div', {class: 'pr-empty'}, '끝났습니다') : kvTable(r.result, xr));
              else out.replaceChildren(r.error);
              renderStatus();
            });
            wrap.append(h('div', {class: 'pr-feature-form'}, h('div', {class: 'pr-help'}, c.description), form.el, run, out));
          });
          return wrap;
        }));
      };
      const offs = [subscribe(ctx, def.refresh ?? ['nodes', 'history', 'selection'], renderStatus), subscribe(ctx, ['engine'], () => {renderStatus(); renderActions();})];
      renderStatus();
      renderActions();
      return {element: root, dispose: () => {offs.forEach((o) => o()); panel?.dispose();}};
    },
  };
}

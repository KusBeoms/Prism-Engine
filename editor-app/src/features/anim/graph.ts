// 상태 기계 창: 상태(상자)와 전환(화살표)을 그림으로 보고 고친다. anim.graph.* 명령만 부른다(MCP와 같은 명령, 같은 기록).
// 게임이 도는 동안에는 지금 상태가 밝아지고, 값 칸이 anim.graph.drive로 도는 게임에 바로 들어간다.
import {fit, h, subscribe, token, viewFrame, type PanelContext, type PanelView} from '@prism/editor';
import {arrow, BOX, clone, freeName, placeOf, removeState, renameParam, renameState, transitionText, typeOf, usesOf, type Cond, type Graph, type ParamType, type State, type Transition} from './graph-model.js';

interface Info {id: number; clips: string[]; joints: string[]; graph: Graph | null; error: string; now: string[]; live: Record<string, number>}
type Pick = {kind: 'state'; name: string} | {kind: 'edge'; index: number} | null;

export function graphPanel(ctx: PanelContext): PanelView {
  let info: Info | null = null;
  let layer = 0, pick: Pick = null, linking: string | null = null, side = '';
  const make = h('button', {textContent: '상태 기계 만들기', title: '고른 애니메이터에 상태 기계를 붙인다 (anim.graph.set)'});
  const layers = h('select', {class: 'pr-select', title: '층. 0번이 온몸, 그 위는 덮는 동작'});
  const addLayer = h('button', {textContent: '층 더하기'});
  const dropLayer = h('button', {textContent: '층 지우기'});
  const addState = h('button', {textContent: '상태 더하기'});
  const link = h('button', {textContent: '전환 잇기', title: '떠나는 상태를 고르고 누른 뒤 가는 상태를 누른다. 고르지 않으면 어디서나 가는 전환이 된다'});
  const note = h('span', {class: 'pr-badge'});
  const {root, canvas, tip, stage} = viewFrame([make, layers, addState, link, addLayer, dropLayer, h('span', {class: 'pr-vt-spacer'}), note]);
  const form = h('div', {class: 'pr-graph-side pr-controls'});
  stage.remove();
  root.append(h('div', {class: 'pr-graph-split'}, stage, form));

  const say = (why: string) => {tip.hidden = false; tip.textContent = why; setTimeout(() => {tip.hidden = true;}, 4000);};
  const call = (name: string, args: Record<string, unknown>) => {
    const r = ctx.engine()?.tryCall(name, args);
    if (r && !r.ok) say(r.error);
    return !!r?.ok;
  };
  /** 고친 상태 기계를 넣는다. 엔진이 틀렸다고 하면 아무것도 바뀌지 않고 칸도 앞의 값으로 돌아간다 */
  const put = (g: Graph): boolean => {
    const ok = !!info && call('anim.graph.set', {id: info.id, graph: g});
    side = '';
    load();
    return ok;
  };
  const edit = (fn: (g: Graph) => void) => {
    if (!info?.graph) return false;
    const g = clone(info.graph);
    fn(g);
    return put(g);
  };
  const here = () => info?.graph?.layers[layer];
  const running = () => !!info && info.now.length > 0;

  make.onclick = () => {if (info && call('anim.graph.set', {id: info.id})) load();};
  layers.onchange = () => {layer = Number(layers.value); pick = null; linking = null; side = ''; show();};
  addLayer.onclick = () => {
    if (!info?.graph) return;
    const at = info.graph.layers.length;
    // 새 층은 빈 상태로 시작해 아래층을 가리지 않는다
    if (edit((g) => g.layers.push({name: freeName('층', g.layers.map((l) => l.name ?? '')), states: [{name: '비움'}], transitions: []}))) {layer = at; pick = null; side = ''; show();}
  };
  dropLayer.onclick = () => {if (edit((g) => {g.layers.splice(layer, 1);})) {layer = 0; pick = null; side = ''; show();}};
  addState.onclick = () => {
    const l = here();
    if (!l) return;
    const name = freeName('상태', l.states.map((s) => s.name));
    const [x, y] = placeOf({name}, l.states.length);
    pick = {kind: 'state', name};
    edit((g) => g.layers[layer]!.states.push({name, ...(info!.clips[0] ? {clip: info!.clips[0]} : {}), x, y}));
  };
  link.onclick = () => {
    linking = linking === null ? (pick?.kind === 'state' ? pick.name : '*') : null;
    show();
  };

  const load = () => {
    const r = ctx.engine()?.tryCall('anim.graph.info', {});
    info = r?.ok ? r.result as Info : null;
    if (layer >= (info?.graph?.layers.length ?? 0)) layer = 0;
    const l = here();
    if (pick?.kind === 'state' && !l?.states.some((s) => s.name === (pick as {name: string}).name)) pick = null;
    if (pick?.kind === 'edge' && !l?.transitions?.[pick.index]) pick = null;
    show();
  };

  // ---- 오른쪽 칸 ----
  const row = (name: string, ...cells: (Node | string)[]) => h('div', {class: 'pr-field-row'}, h('span', {class: 'pr-label'}, name), h('div', {class: 'pr-cell'}, ...cells));
  const input = (label: string, value: string | number | undefined, set: (v: string) => void, type = 'text') => {
    const el = h('input', {className: 'pr-input', type, value: value === undefined ? '' : String(value)});
    if (type === 'number') el.step = 'any';
    el.setAttribute('aria-label', label);
    el.addEventListener('change', () => set(el.value));
    el.addEventListener('keydown', (e) => {if (e.key === 'Enter') el.blur(); e.stopPropagation();});
    return el;
  };
  const choose = (label: string, options: [string, string][], value: string, set: (v: string) => void) => {
    const el = h('select', {className: 'pr-input'}, ...options.map(([v, text]) => h('option', {value: v, textContent: text})));
    el.setAttribute('aria-label', label);
    el.value = value;
    el.addEventListener('change', () => set(el.value));
    return el;
  };
  const check = (label: string, on: boolean, set: (v: boolean) => void) => {
    const el = h('input', {type: 'checkbox', checked: on});
    el.setAttribute('aria-label', label);
    el.addEventListener('change', () => set(el.checked));
    return el;
  };
  const button = (text: string, fn: () => void, title = '') => h('button', {textContent: text, title, onclick: fn});
  const head = (text: string, ...more: Node[]) => h('div', {class: 'pr-component-header'}, h('span', {}, text), ...more);
  const same = (names: string[]): [string, string][] => names.map((n) => [n, n]);

  const paramRows = (g: Graph): Node[] => [
    head('값', button('더하기', () => {edit((x) => (x.params ??= []).push({name: freeName('값', (x.params ?? []).map((p) => p.name)), type: 'number', value: 0}));}, '스크립트가 넣는 값')),
    ...(g.params ?? []).flatMap((p, i) => {
      const type = p.type ?? 'number';
      const value = type === 'trigger' ? h('span', {class: 'pr-badge'}, '')
        : type === 'flag' ? check(`${p.name} 처음 값`, !!p.value, (v) => {edit((x) => {x.params![i]!.value = v;});})
          : input(`${p.name} 처음 값`, Number(p.value ?? 0), (v) => {edit((x) => {x.params![i]!.value = Number(v) || 0;});}, 'number');
      const line = h('div', {class: 'pr-graph-param'},
        input('값 이름', p.name, (v) => {if (v.trim() && v !== p.name) put(renameParam(info!.graph!, p.name, v.trim()));}),
        choose(`${p.name} 종류`, [['number', '숫자'], ['flag', '켜기'], ['trigger', '방아쇠']], type, (v) => {edit((x) => {const q = x.params![i]!; q.type = v as ParamType; delete q.value;});}),
        value,
        button('지우기', () => {
          const n = usesOf(info!.graph!, p.name);
          if (n) say(`${p.name}: 쓰는 곳이 ${n}군데 있어 지우지 않음`);
          else edit((x) => {x.params!.splice(i, 1);});
        }));
      return [line];
    }),
  ];
  /** 게임이 도는 동안: 값을 넣어 전환을 시험한다 */
  const driveRows = (g: Graph): Node[] => !(g.params ?? []).length ? [] : [
    head('도는 게임에 넣어 보기'),
    ...(g.params ?? []).map((p) => {
      const type = p.type ?? 'number', drive = (value: number) => call('anim.graph.drive', {id: info!.id, name: p.name, value});
      return row(p.name, type === 'trigger' ? button('당기기', () => drive(1))
        : type === 'flag' ? check(`${p.name} 지금`, !!info!.live[p.name], (v) => drive(v ? 1 : 0))
          : input(`${p.name} 지금`, Math.round((info!.live[p.name] ?? 0) * 1000) / 1000, (v) => drive(Number(v) || 0), 'number'));
    }),
  ];
  const stateRows = (g: Graph, s: State): Node[] => {
    const at = here()!.states.findIndex((x) => x.name === s.name);
    const set = (fn: (s: State) => void) => {edit((x) => fn(x.layers[layer]!.states[at]!));};
    const kind = s.blend ? 'blend' : s.clip ? 'clip' : 'none';
    const numbers = same((g.params ?? []).filter((p) => (p.type ?? 'number') === 'number').map((p) => p.name));
    const clips = same(info!.clips);
    return [
      head('상태', button('지우기', () => {put(removeState(info!.graph!, layer, s.name));})),
      row('이름', input('상태 이름', s.name, (v) => {
        const to = v.trim();
        if (!to || to === s.name) return;
        const g2 = renameState(info!.graph!, layer, s.name, to), was = pick;
        pick = {kind: 'state', name: to};
        if (!put(g2)) {pick = was; side = ''; show();}
      })),
      row('시작 상태', check('시작 상태', (here()!.start ?? here()!.states[0]!.name) === s.name, (v) => {if (v) edit((x) => {x.layers[layer]!.start = s.name;}); else {side = ''; show();}})),
      row('동작', choose('동작 종류', [['clip', '클립 하나'], ['blend', '값으로 섞기'], ['none', '비움 (아래층이 보인다)']], kind, (v) => set((x) => {
        delete x.clip; delete x.blend; delete x.by;
        const first = s.clip ?? s.blend?.[0]?.clip ?? info!.clips[0] ?? '';
        if (v === 'clip') x.clip = first;
        if (v === 'blend') {x.blend = [{at: 0, clip: first}, {at: 1, clip: info!.clips.find((c) => c !== first) ?? first}]; if (numbers[0]) x.by = numbers[0][0];}
      }))),
      ...(kind === 'clip' ? [row('클립', choose('클립', clips, s.clip!, (v) => set((x) => {x.clip = v;})))] : []),
      ...(kind === 'blend' ? [
        row('섞는 값', choose('섞는 값', numbers, s.by ?? '', (v) => set((x) => {x.by = v;}))),
        ...s.blend!.map((b, i) => row(`자리 ${i + 1}`,
          input(`자리 ${i + 1}`, b.at, (v) => set((x) => {x.blend![i]!.at = Number(v) || 0; x.blend!.sort((p, q) => p.at - q.at);}), 'number'),
          choose(`자리 ${i + 1} 클립`, clips, b.clip, (v) => set((x) => {x.blend![i]!.clip = v;})),
          ...(s.blend!.length > 1 ? [button('−', () => set((x) => {x.blend!.splice(i, 1);}), '이 자리 빼기')] : []))),
        row('', button('자리 더하기', () => set((x) => {x.blend!.push({at: x.blend!.at(-1)!.at + 1, clip: info!.clips[0]!});}))),
      ] : []),
      ...(kind === 'none' ? [] : [
        row('빠르기', input('빠르기', s.speed ?? 1, (v) => set((x) => {x.speed = v === '' ? 1 : Number(v);}), 'number')),
        row('빠르기에 곱할 값', choose('빠르기에 곱할 값', [['', '없음'], ...numbers], s.speed_by ?? '', (v) => set((x) => {if (v) x.speed_by = v; else delete x.speed_by;}))),
        row('되풀이', check('되풀이', s.loop !== false, (v) => set((x) => {x.loop = v;}))),
      ]),
    ];
  };
  const edgeRows = (g: Graph, t: Transition, index: number): Node[] => {
    const set = (fn: (t: Transition) => void) => {edit((x) => fn(x.layers[layer]!.transitions![index]!));};
    const names = same(here()!.states.map((s) => s.name)), params = g.params ?? [];
    const fresh = (name: string): Cond => typeOf(g, name) === 'number' ? {param: name, op: '>', value: 0} : typeOf(g, name) === 'flag' ? {param: name, is: true} : {param: name};
    const move = (by: number) => {
      const to = index + by;
      if (to < 0 || to >= here()!.transitions!.length) return;
      pick = {kind: 'edge', index: to};
      edit((x) => {const l = x.layers[layer]!.transitions!; l.splice(to, 0, l.splice(index, 1)[0]!);});
    };
    return [
      head('전환', button('먼저', () => move(-1), '여러 전환이 함께 맞으면 앞의 것이 이긴다'), button('나중', () => move(1)),
        button('지우기', () => {edit((x) => {x.layers[layer]!.transitions!.splice(index, 1);});})),
      row('떠나는 상태', choose('떠나는 상태', [['*', '어디서나'], ...names], t.from ?? '*', (v) => set((x) => {x.from = v;}))),
      row('가는 상태', choose('가는 상태', names, t.to, (v) => set((x) => {x.to = v;}))),
      row('스며드는 시간', input('스며드는 시간', t.fade ?? 0.2, (v) => set((x) => {x.fade = Math.max(0, Number(v) || 0);}), 'number'), '초'),
      row('클립이 지난 뒤', input('클립이 지난 뒤', t.exit === undefined ? undefined : Math.round(t.exit * 100), (v) => set((x) => {if (v === '') delete x.exit; else x.exit = Math.min(1, Math.max(0, Number(v) / 100));}), 'number'), '%'),
      head('조건 (모두 맞아야)', ...(params.length ? [button('더하기', () => set((x) => {(x.when ??= []).push(fresh(params[0]!.name));}))] : [])),
      ...(params.length ? [] : [h('div', {class: 'pr-empty'}, '아래에서 값을 먼저 만드세요.')]),
      ...(t.when ?? []).map((c, i) => {
        const type = typeOf(g, c.param);
        return h('div', {class: 'pr-graph-param'},
          choose(`조건 ${i + 1} 값`, same(params.map((p) => p.name)), c.param, (v) => set((x) => {x.when![i] = fresh(v);})),
          ...(type === 'number' ? [
            choose(`조건 ${i + 1} 견주기`, same(['>', '<', '>=', '<=', '==', '!=']), c.op ?? '>', (v) => set((x) => {x.when![i]!.op = v;})),
            input(`조건 ${i + 1} 수`, c.value ?? 0, (v) => set((x) => {x.when![i]!.value = Number(v) || 0;}), 'number'),
          ] : type === 'flag' ? [choose(`조건 ${i + 1} 켜짐`, [['1', '켜짐'], ['', '꺼짐']], c.is === false ? '' : '1', (v) => set((x) => {x.when![i]!.is = !!v;})), h('span')]
            : [h('span', {class: 'pr-badge'}, '당겨지면'), h('span')]),
          button('−', () => set((x) => {x.when!.splice(i, 1);}), '조건 빼기'));
      }),
    ];
  };
  const layerRows = (g: Graph): Node[] => {
    const l = g.layers[layer]!;
    return [
      head('층'),
      row('이름', input('층 이름', l.name ?? '', (v) => {edit((x) => {x.layers[layer]!.name = v.trim();});})),
      ...(layer ? [row('이 관절부터', choose('이 관절부터', [['', '온몸'], ...info!.joints.map((j): [string, string] => [j, j.split('/').at(-1)!])],
        info!.joints.find((j) => j === l.mask || j.split('/').at(-1) === l.mask) ?? '', (v) => {edit((x) => {if (v) x.layers[layer]!.mask = v; else delete x.layers[layer]!.mask;});}))] : []),
    ];
  };

  function show() {
    const g = info?.graph ?? null, l = here();
    make.hidden = !info || !!g;
    for (const el of [layers, addState, link, addLayer, dropLayer]) el.hidden = !g;
    form.hidden = !g;
    dropLayer.disabled = !layer;
    link.setAttribute('aria-pressed', String(linking !== null));
    note.textContent = !info ? '' : info.error ? `쓸 수 없음: ${info.error}` : linking !== null ? `${linking === '*' ? '어디서나' : linking}에서 갈 상태를 누르세요`
      : running() ? `도는 중: ${info.now[layer] || '없음'}` : g ? `상태 ${l!.states.length} · 전환 ${(l!.transitions ?? []).length}` : '';
    // 칸은 자료나 고른 것이 바뀔 때만 다시 만든다 (쓰는 중인 칸이 사라지지 않게)
    const key = JSON.stringify([info?.id, g, layer, pick, running(), info?.clips]);
    if (g && l && key !== side) {
      side = key;
      layers.replaceChildren(...g.layers.map((x, i) => h('option', {value: String(i), textContent: `${i} · ${x.name || (i ? '층' : '온몸')}`})));
      layers.value = String(layer);
      const s = pick?.kind === 'state' ? l.states.find((x) => x.name === (pick as {name: string}).name) : undefined;
      const t = pick?.kind === 'edge' ? l.transitions?.[pick.index] : undefined;
      form.replaceChildren(...(running() ? driveRows(g) : []), ...(s ? stateRows(g, s) : t ? edgeRows(g, t, (pick as {index: number}).index) : layerRows(g)), ...paramRows(g));
    }
    draw();
  }

  // ---- 그림 ----
  let pan: [number, number] = [0, 0];
  let drag: {name: string; dx: number; dy: number; x: number; y: number; moved: boolean} | {pan: true; x: number; y: number} | null = null;
  const boxes = (): {s: State; at: [number, number]}[] => (here()?.states ?? []).map((s, i) => {
    const p = placeOf(s, i);
    return {s, at: drag && 'name' in drag && drag.name === s.name && drag.moved ? [drag.x, drag.y] : p};
  });
  /** '어디서나'에서 오는 전환은 가는 상자 위의 짧은 화살표로 그린다. 여럿이면 옆으로 늘어선다 */
  const lines = () => {
    const at = new Map(boxes().map((b) => [b.s.name, b.at])), any = new Map<string, number>();
    return (here()?.transitions ?? []).flatMap((t, index) => {
      const to = at.get(t.to), from = at.get(t.from ?? '*');
      if (!to) return [];
      if (from && t.from !== t.to) return [{t, index, p: arrow(from, to)}];
      const n = any.get(t.to) ?? 0;
      any.set(t.to, n + 1);
      const x = to[0] + 16 + n * 22;
      return [{t, index, p: [x, to[1] - 30, x, to[1] - 3] as [number, number, number, number]}];
    });
  };
  function draw() {
    const {w, h: hh, g} = fit(canvas);
    const say2 = (text: string) => {g.fillStyle = token('--pr-fg-3'); g.textAlign = 'center'; g.fillText(text, w / 2, hh / 2);};
    if (!info) return say2('애니메이터가 있는 노드를 고르세요.');
    if (!info.graph) return say2('"상태 기계 만들기"를 누르면 지금 클립으로 첫 상태가 생깁니다.');
    const l = here()!, start = l.start ?? l.states[0]?.name, now = info.now[layer];
    const accent = token('--pr-accent'), fg = token('--pr-fg'), fg3 = token('--pr-fg-3'), warn = token('--pr-warn');
    g.save();
    g.translate(pan[0], pan[1]);
    for (const {t, index, p: [x0, y0, x1, y1]} of lines()) {
      const on = pick?.kind === 'edge' && pick.index === index, a = Math.atan2(y1 - y0, x1 - x0);
      g.strokeStyle = g.fillStyle = on ? accent : fg3;
      g.lineWidth = on ? 2 : 1.25;
      g.beginPath(); g.moveTo(x0, y0); g.lineTo(x1, y1); g.stroke();
      g.beginPath(); g.moveTo(x1, y1); g.lineTo(x1 - 8 * Math.cos(a - 0.4), y1 - 8 * Math.sin(a - 0.4)); g.lineTo(x1 - 8 * Math.cos(a + 0.4), y1 - 8 * Math.sin(a + 0.4)); g.closePath(); g.fill();
      if (on || !(t.from && t.from !== '*')) {
        g.textAlign = 'left';
        g.fillText(transitionText(info.graph, t).slice(0, 40), (x0 + x1) / 2 + 6, (y0 + y1) / 2 - (on ? 8 : 6));
      }
    }
    g.lineWidth = 1;
    for (const {s, at: [x, y]} of boxes()) {
      const on = pick?.kind === 'state' && pick.name === s.name, live = s.name === now;
      g.fillStyle = live ? token('--pr-accent-soft') : token('--pr-bg-4');
      g.strokeStyle = on || live ? accent : token('--pr-line-strong');
      g.lineWidth = on ? 2 : 1;
      g.beginPath(); g.roundRect(x, y, BOX.w, BOX.h, 6); g.fill(); g.stroke();
      if (s.name === start) {g.fillStyle = warn; g.beginPath(); g.arc(x + 10, y + 13, 3, 0, 7); g.fill();}
      g.save(); g.beginPath(); g.rect(x, y, BOX.w - 6, BOX.h); g.clip();
      g.textAlign = 'left';
      g.fillStyle = fg; g.fillText(s.name, x + 20, y + 13);
      g.fillStyle = fg3; g.fillText(s.blend ? s.blend.map((b) => b.clip).join(' ↔ ') : s.clip ?? '비움', x + 20, y + 28);
      g.restore();
    }
    g.lineWidth = 1;
    g.restore();
  }
  const point = (e: PointerEvent): [number, number] => {
    const r = canvas.getBoundingClientRect();
    return [e.clientX - r.left - pan[0], e.clientY - r.top - pan[1]];
  };
  canvas.addEventListener('pointerdown', (e) => {
    if (!here()) return;
    const [x, y] = point(e);
    canvas.setPointerCapture(e.pointerId);
    const hit = boxes().reverse().find(({at}) => x >= at[0] && x <= at[0] + BOX.w && y >= at[1] && y <= at[1] + BOX.h);
    if (linking !== null) {
      const from = linking;
      linking = null;
      if (hit) {
        pick = {kind: 'edge', index: here()!.transitions?.length ?? 0};
        const always = from === '*' ? undefined : 1;  // 조건을 고르기 전에는 클립이 끝난 뒤에 간다
        const first = info!.graph!.params?.[0];
        if (from === '*' && !first) {pick = null; say('어디서나 가는 전환에는 조건이 있어야 합니다. 값을 먼저 만드세요.');}
        else {
          edit((g) => (g.layers[layer]!.transitions ??= []).push({from, to: hit.s.name, fade: 0.2, ...(always ? {exit: always}
            : {when: [typeOf(g, first!.name) === 'number' ? {param: first!.name, op: '>', value: 0} : {param: first!.name}]})}));
        }
      }
      show();
      return;
    }
    if (hit) {
      pick = {kind: 'state', name: hit.s.name};
      drag = {name: hit.s.name, dx: x - hit.at[0], dy: y - hit.at[1], x: hit.at[0], y: hit.at[1], moved: false};
    } else {
      let best = 8, found = -1;
      for (const {index, p: [x0, y0, x1, y1]} of lines()) {
        const dx = x1 - x0, dy = y1 - y0, k = Math.min(1, Math.max(0, ((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy || 1)));
        const d = Math.hypot(x - x0 - k * dx, y - y0 - k * dy);
        if (d < best) {best = d; found = index;}
      }
      pick = found < 0 ? null : {kind: 'edge', index: found};
      if (found < 0) drag = {pan: true, x: e.clientX, y: e.clientY};
    }
    show();
  });
  canvas.addEventListener('pointermove', (e) => {
    if (!drag) return;
    if ('pan' in drag) {
      pan = [pan[0] + e.clientX - drag.x, pan[1] + e.clientY - drag.y];
      drag.x = e.clientX; drag.y = e.clientY;
    } else {
      const [x, y] = point(e), nx = Math.round(x - drag.dx), ny = Math.round(y - drag.dy);
      if (!drag.moved && Math.hypot(nx - drag.x, ny - drag.y) < 3) return;
      drag.moved = true; drag.x = nx; drag.y = ny;
    }
    draw();
  });
  const drop = () => {
    const d = drag;
    drag = null;
    if (d && 'name' in d && d.moved) edit((g) => {const s = g.layers[layer]!.states.find((x) => x.name === d.name)!; s.x = d.x; s.y = d.y;});
  };
  canvas.addEventListener('pointerup', drop);
  canvas.addEventListener('pointercancel', () => {drag = null; draw();});
  canvas.tabIndex = 0;
  canvas.addEventListener('keydown', (e) => {
    if ((e.key !== 'Delete' && e.key !== 'Backspace') || !pick || !info?.graph) return;
    e.preventDefault();
    e.stopPropagation();
    if (pick.kind === 'state') put(removeState(info.graph, layer, pick.name));
    else {const i = pick.index; edit((g) => {g.layers[layer]!.transitions!.splice(i, 1);});}
  });

  const ro = new ResizeObserver(draw);
  ro.observe(canvas);
  const off = subscribe(ctx, ['selection', 'history', 'engine'], load);
  // 도는 게임의 상태는 기록에 남지 않는다: 창이 보이고 상태 기계가 있을 때만 읽는다
  const timer = setInterval(() => {
    if (!info?.graph || drag || !root.offsetParent) return;
    const play = ctx.engine()?.tryCall('play.state', {});
    if (running() || (play?.ok && (play.result as {active?: boolean}).active)) load();
  }, 250);
  load();
  return {element: root, dispose: () => {off(); ro.disconnect(); clearInterval(timer);}};
}

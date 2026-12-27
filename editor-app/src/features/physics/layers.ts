// 충돌 층 표: 층을 더하고 없애고, 어느 층끼리 부딪힐지 칸으로 고른다(physics.layer.*)
import {caller, h, section, type CustomPanel, type PanelContext} from '@prism/editor';

interface Layers {layers: string[]; off: [string, string][]}

export function layerPanel(ctx: PanelContext): CustomPanel {
  const call = caller(ctx);
  const table = h('table', {class: 'pr-layer-table'});
  const name = h('input', {type: 'text', placeholder: '층 이름', maxLength: 40});
  const add = h('button', {textContent: '층 더하기'});
  const el = section('충돌 층', true, table, h('div', {class: 'pr-row'}, name, add),
    h('div', {class: 'pr-empty'}, '노드의 층은 인스펙터의 충돌체에서 고른다. 칸을 끄면 두 층은 서로 지나간다'));
  let shown = '';
  const run = (command: string, args: unknown) => {call(command, args); refresh();};
  const refresh = () => {
    const v = call<Layers>('physics.layer.list');
    const next = JSON.stringify(v);
    if (!v || next === shown) return;
    shown = next;
    const off = (a: string, b: string) => v.off.some(([x, y]) => (x === a && y === b) || (x === b && y === a));
    const head = h('tr', {}, h('th'), ...v.layers.map((l) => h('th', {}, l)), h('th'));
    table.replaceChildren(head, ...v.layers.map((a, i) => {
      const row = h('tr', {}, h('th', {}, a), ...v.layers.map((b, k) => {
        if (k > i) return h('td');  // 짝은 한 번만
        const box = h('input', {type: 'checkbox', checked: !off(a, b), title: `${a} · ${b}`});
        box.addEventListener('change', () => run('physics.layer.pair', {a, b, collide: box.checked}));
        return h('td', {}, box);
      }));
      const remove = h('button', {textContent: '없애기', title: `${a} 층 없애기`});
      remove.addEventListener('click', () => run('physics.layer.remove', {name: a}));
      row.append(h('td', {}, ...(i ? [remove] : [])));  // 기본 층은 늘 있다
      return row;
    }));
  };
  add.addEventListener('click', () => {
    if (!name.value.trim()) return;
    run('physics.layer.add', {name: name.value.trim()});
    name.value = '';
  });
  return {el, refresh, dispose: () => {}};
}

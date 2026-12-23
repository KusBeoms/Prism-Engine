import {h, type PanelContext} from '@prism/editor';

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

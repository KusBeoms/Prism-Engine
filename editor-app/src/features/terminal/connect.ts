// AI 연결 창: AI 도구마다 에디터의 MCP 서버를 단추 하나로 더한다. 도구 목록과 설정 자리는 main의 src/main/ai-tools.ts에 있다
import {h, type AiTool, type EditorApp, type PanelView} from '@prism/editor';
import {shellsOf} from './terminal.js';

const STATE: Record<AiTool['state'], string> = {added: '추가됨', old: '다른 경로로 추가됨', none: '추가 안 됨', missing: '설치되지 않음'};

/** 누르면 글을 복사하는 단추 */
export function copyButton(app: EditorApp, text: string): HTMLButtonElement {
  const b = h('button', {textContent: '복사', onclick: async () => {
    try {
      await navigator.clipboard.writeText(text);
      b.textContent = '복사함';
      setTimeout(() => {b.textContent = '복사';}, 1500);
    } catch (e) {
      app.notify('warn', `복사하지 못함: ${(e as Error).message}`);
    }
  }});
  return b;
}

export function connectPanel(app: EditorApp): PanelView {
  const api = app.aiTools;
  if (!api) return {element: h('div', {class: 'pr-empty'}, 'AI 연결은 설치해서 쓰는 에디터에만 있습니다.')};
  const list = h('div', {class: 'pr-ai-list'});
  const other = h('div', {class: 'pr-help-panel'});
  let gone = false;
  const draw = async (): Promise<AiTool[]> => {
    const {tools, snippet} = await api.list();
    if (gone) return tools;
    const rows = [...tools].sort((a, b) => Number(a.state === 'missing') - Number(b.state === 'missing'));
    list.replaceChildren(...rows.map(row));
    other.replaceChildren(h('div', {class: 'pr-help-cmd'},
      h('div', {}, h('span', {}, '다른 도구: MCP 설정에 이 글을 넣기'), copyButton(app, snippet)), h('code', {}, snippet)));
    return tools;
  };
  const failed = (e: unknown) => app.notify('error', (e as Error).message.replace(/^Error invoking remote method '[^']+': (Error: )?/, ''));
  /** 터미널에서 그 도구의 명령을 돌리고, 설정에 적힐 때까지 본다 */
  const inTerminal = async (t: AiTool, command: string) => {
    void shellsOf(app)!.open(t.name, command);
    app.showPanel('terminal');
    for (let i = 0; i < 20 && !gone; ++i) {
      await new Promise((r) => setTimeout(r, 1500));
      if ((await draw()).find((x) => x.id === t.id)?.state !== t.state) return;
    }
  };
  const set = async (t: AiTool, on: boolean) => {
    try {
      if (t.command) return await inTerminal(t, on ? t.command : t.removeCommand!);
      await api.set(t.id, on);
      app.notify('info', on ? `${t.name}에 추가함. ${t.name}을(를) 다시 켜면 이어진다` : `${t.name}에서 뺌`);
      await draw();
    } catch (e) {
      failed(e);
    }
  };
  const row = (t: AiTool) => {
    const button = (text: string, on: boolean) => {
      const b = h('button', {textContent: text, onclick: () => void set(t, on)});
      b.setAttribute('aria-label', `${t.name} ${text}`);
      return b;
    };
    const el = h('div', {class: 'pr-ai-row', title: t.config},
      h('span', {class: 'pr-dot'}), h('span', {class: 'pr-ai-name'}, t.name), h('span', {class: 'pr-ai-state'}, STATE[t.state]),
      ...(t.state === 'missing' ? [] : t.state === 'added' ? [button('빼기', false)] : [button(t.state === 'old' ? '다시 추가' : '추가', true)]));
    el.dataset.tool = t.id;
    el.dataset.state = t.state;
    return el;
  };
  const again = () => void draw().catch(failed);
  window.addEventListener('focus', again);
  again();
  return {
    element: h('div', {class: 'pr-panel'}, h('div', {class: 'pr-panel-body pr-ai'},
      h('p', {}, '추가를 누르면 그 AI가 이 에디터의 명령을 쓸 수 있게 됩니다. 도구를 다시 켜야 이어지고, Node.js가 필요합니다. 에디터에는 한 번에 하나만 이어집니다.'),
      list, other)),
    dispose() {
      gone = true;
      window.removeEventListener('focus', again);
    },
  };
}

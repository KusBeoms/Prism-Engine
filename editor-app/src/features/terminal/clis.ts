// 터미널에서 띄울 AI CLI 목록: 들어 있는 것과 사람이 더한 것(이 컴퓨터에 남는다)
export interface Cli {name: string; run: string; own?: boolean}

const KEY = 'prism.terminal.clis';
export const BUILTIN: Cli[] = [
  {name: 'Claude Code', run: 'claude'}, {name: 'Codex', run: 'codex'}, {name: 'Gemini', run: 'gemini'}, {name: 'Copilot', run: 'copilot'},
  {name: 'opencode', run: 'opencode'}, {name: 'Antigravity', run: 'agy'}, {name: 'Qwen Code', run: 'qwen'}, {name: 'Aider', run: 'aider'},
];

function own(): Cli[] {
  try {
    const v: unknown = JSON.parse(localStorage.getItem(KEY) ?? '[]');
    return Array.isArray(v) ? v.filter((c) => typeof c?.name === 'string' && typeof c?.run === 'string').map((c) => ({name: c.name, run: c.run, own: true})) : [];
  } catch {
    return [];
  }
}
const save = (list: Cli[]) => localStorage.setItem(KEY, JSON.stringify(list.map(({name, run}) => ({name, run}))));

export const clis = (): Cli[] => [...BUILTIN, ...own()];
/** 명령 한 줄. 이름을 비우면 명령의 첫 낱말. 같은 이름은 바꾼다 */
export function addCli(name: string, run: string): Cli | null {
  const line = run.replace(/[\r\n]+/g, ' ').trim();
  if (!line) return null;
  const c = {name: name.trim() || line.split(/\s+/)[0], run: line};
  save([...own().filter((x) => x.name !== c.name), c]);
  return c;
}
export const removeCli = (name: string) => save(own().filter((c) => c.name !== name));

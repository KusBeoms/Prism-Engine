// main 프로세스의 경로 규칙(Electron 없이 시험할 수 있게 따로 둔다).
import * as path from 'node:path';
import {fileURLToPath} from 'node:url';

/** child가 root 안(같거나 아래)에 있는가 */
export function isInside(root: string, child: string): boolean {
  const rel = path.relative(path.resolve(root), path.resolve(child));
  return rel === '' || (!rel.startsWith('..') && !path.isAbsolute(rel));
}

/** 운영체제가 넘긴 인자(두 번 누른 파일) 중 에디터가 여는 것 */
export function openableArgs(argv: string[], cwd: string): string[] {
  return argv.slice(1).filter((a) => !a.startsWith('-') && /\.(prism|pscene)$/i.test(a)).flatMap((a) => {
    if (!a.startsWith('file:')) return [path.resolve(cwd, a)];
    try {return [fileURLToPath(a)];} catch {return [];}  // 리눅스 파일 관리자는 file:// 주소로 넘기기도 한다
  });
}

/** 저장 때 쓸 수 있는 곳: 고른 파일 자신과, 씬(.pscene)이면 옆 <이름>.assets/ 폴더뿐 */
export function sceneWriteTargets(scenePath: string, rel: string): string | null {
  const dir = path.dirname(scenePath);
  const name = path.basename(scenePath);
  const assets = `${name.replace(/\.pscene$/, '')}.assets`;
  const parts = rel.split('/');
  if (parts.some((p) => p === '' || p === '.' || p === '..' || p.includes('\\'))) return null;
  if (parts.length === 1) return parts[0] === name ? scenePath : null;
  if (parts[0] !== assets || /\.prism$/i.test(name)) return null;
  const out = path.join(dir, ...parts);
  return isInside(path.join(dir, assets), out) ? out : null;
}

/** prism://app/<경로> 요청을 실제 파일로. 밖으로 나가는 경로는 null */
export function resolveAppUrl(url: string, appDir: string, engineDir: string): string | null {
  const u = new URL(url);
  if (u.host !== 'app') return null;
  let p = decodeURIComponent(u.pathname).replace(/^\/+/, '');
  if (!p) p = 'index.html';
  const [root, rest] = p.startsWith('engine/') ? [engineDir, p.slice('engine/'.length)] : [appDir, p];
  const file = path.join(root, rest);
  return isInside(root, file) ? file : null;
}

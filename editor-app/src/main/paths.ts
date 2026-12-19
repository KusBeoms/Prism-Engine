// main 프로세스의 경로 규칙(Electron 없이 시험할 수 있게 따로 둔다).
import * as path from 'node:path';

/** child가 root 안(같거나 아래)에 있는가 */
export function isInside(root: string, child: string): boolean {
  const rel = path.relative(path.resolve(root), path.resolve(child));
  return rel === '' || (!rel.startsWith('..') && !path.isAbsolute(rel));
}

/** 씬 파일 저장 때 쓸 수 있는 곳: 씬 파일 자신과 옆 <이름>.assets/ 폴더뿐 */
export function sceneWriteTargets(scenePath: string, rel: string): string | null {
  const dir = path.dirname(scenePath);
  const name = path.basename(scenePath);
  const assets = `${name.replace(/\.pscene$/, '')}.assets`;
  const parts = rel.split('/');
  if (parts.some((p) => p === '' || p === '.' || p === '..' || p.includes('\\'))) return null;
  if (parts.length === 1) return parts[0] === name ? scenePath : null;
  if (parts[0] !== assets) return null;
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

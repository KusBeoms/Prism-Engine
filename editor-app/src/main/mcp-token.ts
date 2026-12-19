// MCP 토큰 파일: mcp/server.mjs --token-file과 같은 파일을 읽어 에디터 페이지가 서버에 붙게 한다.
// 없으면 만들고 나만 읽게(0600) 둔다. 서버가 먼저 만들었으면 그 토큰을 쓴다.
import {randomBytes} from 'node:crypto';
import {chmodSync, mkdirSync, readFileSync, writeFileSync} from 'node:fs';
import {homedir} from 'node:os';
import * as path from 'node:path';

export const defaultTokenFile = () => process.env.PRISM_MCP_TOKEN_FILE || path.join(homedir(), '.prism', 'mcp-token');

export function readOrCreateToken(file: string): string {
  try {
    const t = readFileSync(file, 'utf8').trim();
    if (t) return t;
  } catch { /* 없으면 만든다 */ }
  const t = randomBytes(18).toString('base64url');
  mkdirSync(path.dirname(file), {recursive: true});
  writeFileSync(file, `${t}\n`, {mode: 0o600});
  try {chmodSync(file, 0o600);} catch { /* 윈도 */ }
  return t;
}

// AI CLI에 MCP 서버를 더하는 명령. 도움말 창이 이 컴퓨터의 실제 경로로 보여 준다.
import {copyFileSync, mkdirSync} from 'node:fs';
import * as path from 'node:path';

export interface McpPlace {
  packaged: boolean;
  /** 설치판의 resources 폴더 */
  resources: string;
  /** 개발판의 editor-app/ */
  appRoot: string;
  home: string;
  /** AppImage로 켰으면 그 파일 */
  appImage?: string;
}

/** 이 앱의 mcp/server.mjs. 켤 때마다 바뀌는 자리는 바뀌지 않는 자리로 돌린다 */
export function mcpServerFile(p: McpPlace): string {
  if (!p.packaged) return path.resolve(p.appRoot, '..', 'mcp', 'server.mjs');
  // AppImage는 켤 때마다 다른 임시 폴더에 풀린다: 홈에 둔 사본을 쓴다(placeMcpServer)
  if (p.appImage) return path.join(p.home, '.prism', 'mcp', 'server.mjs');
  // 맥: 응용 프로그램 폴더로 옮기지 않고 켜면 운영체제가 임시 자리에서 돌린다. 설치하고 쓸 기본 경로를 알린다
  if (p.resources.includes('/AppTranslocation/')) return '/Applications/Prism Engine.app/Contents/Resources/mcp/server.mjs';
  return path.join(p.resources, 'mcp', 'server.mjs');
}

/** AppImage: 안에 든 서버를 홈으로 복사한다. 새 버전으로 켜면 덮어쓴다 */
export function placeMcpServer(p: McpPlace): void {
  if (!p.packaged || !p.appImage) return;
  const to = mcpServerFile(p);
  mkdirSync(path.dirname(to), {recursive: true});
  copyFileSync(path.join(p.resources, 'mcp', 'server.mjs'), to);
}

/** 큰따옴표는 sh, cmd, PowerShell에서 모두 빈칸 있는 경로를 하나로 묶는다 */
export function mcpAddCommands(server: string, tokenFile: string): {name: string; command: string}[] {
  const run = `node "${server}" --token-file "${tokenFile}"`;
  return [
    {name: 'Claude Code', command: `claude mcp add --scope user prism -- ${run}`},
    {name: 'Codex', command: `codex mcp add prism -- ${run}`},
  ];
}

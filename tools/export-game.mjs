#!/usr/bin/env node
// 명령줄 내보내기. 에디터의 파일 > 앱으로 내보내기와 같은 코드(editor-app/src/export)를 부른다.
//   (cd editor-app && npm install && npm run build)  한 번 묶은 뒤
//   node tools/export-game.mjs 게임.prism --out 폴더 [--target mac-arm64,mac-x64,win-x64,linux-x64,web]
import {existsSync} from 'node:fs';
import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';

const cli = fileURLToPath(new URL('../editor-app/dist/main/export-game.cjs', import.meta.url));
if (!existsSync(cli)) {
  console.error('먼저 묶으세요: cd editor-app && npm install && npm run build');
  process.exit(1);
}
createRequire(import.meta.url)(cli);

// 엔진 저장소만 따로 타입 검사한다.
// 게임 저장소가 전역 THREE를 선언하므로, 여기서는 검사할 때만 같은 선언을 .typecheck/ 에 만든다.
import {mkdirSync, writeFileSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import {dirname, join} from 'node:path';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
mkdirSync(join(root, '.typecheck'), {recursive: true});
writeFileSync(join(root, '.typecheck', 'globals.d.ts'),
  '// tools/typecheck.mjs가 만든 파일. 저장소에 올리지 않는다.\ndeclare const THREE: any;\ndeclare module \'three\';\ndeclare module \'three-r128\';\n');
const tsc = join(root, 'node_modules', 'typescript', 'bin', 'tsc');
const r = spawnSync(process.execPath, [tsc, '-p', join(root, 'tsconfig.json')], {stdio: 'inherit'});
process.exit(r.status ?? 1);

// 플러그인 TS 매니페스트에서 plugins/<이름>/plugin.json을 만든다. 매니페스트가 원본이다.
// 실행: npm run plugins:json   (확인만: npm run plugins:json -- --check)
import {readFileSync, writeFileSync, existsSync} from 'node:fs';
import {join, dirname} from 'node:path';
import {fileURLToPath} from 'node:url';
import {builtinPlugins} from '../plugins/index.ts';
import {plugin as template} from '../plugins/_template/index.ts';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const check = process.argv.includes('--check');
const entries = [...builtinPlugins.map(p => [p.manifest.name, p]), ['_template', template]];
let stale = 0;
for (const [dir, p] of entries) {
  const file = join(root, 'plugins', dir, 'plugin.json');
  const text = JSON.stringify(p.manifest, null, 2) + '\n';
  const old = existsSync(file) ? readFileSync(file, 'utf8') : null;
  if (old === text) continue;
  stale++;
  if (check) console.error(`다름: plugins/${dir}/plugin.json`);
  else {writeFileSync(file, text); console.log(`썼음: plugins/${dir}/plugin.json`);}
}
if (check && stale) {console.error('npm run plugins:json 으로 다시 만드세요.'); process.exit(1);}

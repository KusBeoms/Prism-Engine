// 기능 찾기: 폴더만 두면 붙는다. build.mjs와 vitest가 같이 쓴다.
//   editor-app/src/features/<이름>/index.ts     에디터의 기능
//   engine/plugins/<이름>/editor/index.ts       C++ 플러그인의 화면 (_로 시작하는 틀은 뺀다)
import {existsSync, readdirSync} from 'node:fs';
import * as path from 'node:path';

const here = import.meta.dirname;
const scan = (dir, sub) => readdirSync(dir).sort().filter((n) => !/^[._]/.test(n)).map((n) => path.join(dir, n, sub)).filter((f) => existsSync(f));

export const featureFiles = () => [...scan(path.join(here, 'src/features'), 'index.ts'), ...scan(path.resolve(here, '../engine/plugins'), 'editor/index.ts')];
export const editorApi = path.join(here, 'src/api/index.ts');

export const featuresModule = () => {
  const files = featureFiles();
  return `${files.map((f, i) => `import f${i} from ${JSON.stringify(f)};`).join('\n')}\nexport default [${files.map((_, i) => `f${i}`)}];`;
};

/** esbuild 플러그인 */
export const featuresPlugin = {
  name: 'features',
  setup(build) {
    build.onResolve({filter: /^virtual:features$/}, (a) => ({path: a.path, namespace: 'features'}));
    build.onLoad({filter: /.*/, namespace: 'features'}, () => ({contents: featuresModule(), resolveDir: here}));
  },
};

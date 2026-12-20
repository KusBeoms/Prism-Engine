// 묶기: 페이지(src/app → dist/app), main·preload(src/main → dist/main, CommonJS)
import * as esbuild from 'esbuild';
import {cpSync, mkdirSync} from 'node:fs';

mkdirSync('dist/app', {recursive: true});
cpSync('src/app/index.html', 'dist/app/index.html');
cpSync('src/app/ui-preview.html', 'dist/app/ui-preview.html');
const common = {bundle: true, sourcemap: true, logLevel: 'warning', target: 'es2022'};
await esbuild.build({...common, entryPoints: {app: 'src/app/main.ts'}, outdir: 'dist/app', platform: 'browser', format: 'iife'});
await esbuild.build({...common, entryPoints: {main: 'src/main/main.ts', preload: 'src/main/preload.ts'}, outdir: 'dist/main',
  platform: 'node', format: 'cjs', outExtension: {'.js': '.cjs'}, external: ['electron']});
console.log('editor-app: dist/ 묶음 완료');

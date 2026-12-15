// 시험장(demo/) 빌드 설정. 테스트가 ?three=r128로 옛 three를 불러 비교하므로 동적 import와 top-level await를 쓴다.
import {fileURLToPath} from 'node:url';
import {defineConfig} from 'vite';

export default defineConfig({
  root: fileURLToPath(new URL('.', import.meta.url)),
  build: {outDir: '../dist-demo', emptyOutDir: true, target: 'es2022', chunkSizeWarningLimit: 2000},
  preview: {port: 5199, strictPort: true, host: '127.0.0.1'},
  server: {port: 5199, strictPort: true, host: '127.0.0.1'},
});

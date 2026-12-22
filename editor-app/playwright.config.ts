import {defineConfig} from '@playwright/test';

// 창 검사: Playwright의 Electron 지원으로 실제 에디터 창을 띄운다(리눅스 CI는 xvfb-run 아래에서).
export default defineConfig({
  testDir: 'e2e',
  timeout: 300_000,
  expect: {timeout: 30_000},
  workers: 1,
  reporter: [['list']],
});

// 브라우저 테스트(tests/browser). GPU가 없는 CI에서도 SwiftShader로 WebGL2를 그린다.
// 프레임 시간은 소프트웨어 렌더라 실제 성능이 아니다. 화면 비교와 오류 확인용이다.
import {defineConfig} from '@playwright/test';

export default defineConfig({
  testDir: 'tests/browser',
  testMatch: '**/*.spec.mjs',
  timeout: 120_000,
  fullyParallel: false,
  workers: 1,
  reporter: [['list'], ['html', {open: 'never', outputFolder: 'playwright-report'}]],
  outputDir: 'test-results',
  use: {
    baseURL: 'http://127.0.0.1:5199',
    viewport: {width: 960, height: 540},
    launchOptions: {args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist']},
  },
  webServer: {
    command: 'npm run build:demo && npm run preview:demo',
    url: 'http://127.0.0.1:5199',
    reuseExistingServer: !process.env.CI,
    timeout: 120_000,
  },
});

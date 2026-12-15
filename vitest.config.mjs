// 테스트는 .test.mjs로 쓴다. 게임 저장소의 tsc가 이 폴더를 컴파일해도 vitest를 찾지 않게 하기 위해서다.
import {defineConfig} from 'vitest/config';
export default defineConfig({
  test: {include: ['tests/**/*.test.mjs'], environment: 'node'},
});

import {defineConfig} from 'vitest/config';
import {editorApi, featuresModule} from './features.mjs';
export default defineConfig({
  resolve: {alias: {'@prism/editor': editorApi}},
  plugins: [{name: 'features', resolveId: (id: string) => id === 'virtual:features' ? '\0features' : null, load: (id: string) => id === '\0features' ? featuresModule() : null}],
  test: {include: ['tests/**/*.test.ts'], environment: 'happy-dom'},
});

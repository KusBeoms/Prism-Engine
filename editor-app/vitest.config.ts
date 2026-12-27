import {defineConfig} from 'vitest/config';
import {editorApi, featuresModule, textModule} from './features.mjs';
export default defineConfig({
  resolve: {alias: {'@prism/editor': editorApi}},
  plugins: [{name: 'features', resolveId: (id: string) => id === 'virtual:features' ? '\0features' : id.startsWith('virtual:text/') ? `\0${id}` : null, load: (id: string) => id === '\0features' ? featuresModule() : id.startsWith('\0virtual:text/') ? textModule(id.slice(1)) : null}],
  test: {include: ['tests/**/*.test.ts'], environment: 'happy-dom'},
});

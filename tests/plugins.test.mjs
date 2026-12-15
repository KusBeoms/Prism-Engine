import {readFileSync} from 'node:fs';
import {describe, expect, it} from 'vitest';
import {checkManifest, createEngine, toolName} from '../kernel/index.ts';
import {builtinPlugins} from '../plugins/index.ts';
import {plugin as template} from '../plugins/_template/index.ts';
import {effects} from '../gfx/graphics-effects.ts';

const all = [...builtinPlugins, template];
const boot = () => createEngine({plugins: all, host: {}, manifestCheck: 'error', log() {}});

describe('내장 플러그인', () => {
  it('plugin.json이 TS 매니페스트와 같다', () => {
    for (const p of all) {
      const dir = p === template ? '_template' : p.manifest.name;
      const json = JSON.parse(readFileSync(new URL(`../plugins/${dir}/plugin.json`, import.meta.url), 'utf8'));
      expect(json, dir).toEqual(p.manifest);
    }
  });

  it('매니페스트가 스스로 맞고, 명령마다 MCP 도구가 있다', () => {
    for (const p of all) {
      expect(checkManifest(p.manifest), p.manifest.name).toEqual([]);
      expect(p.manifest.mcpTools.sort()).toEqual(p.manifest.commands.map(toolName).sort());
    }
  });

  it('모두 함께 올라가고, 등록한 것이 매니페스트와 같다', () => {
    const engine = boot();
    const names = engine.commands.list().map(c => c.name);
    for (const p of all) for (const c of p.manifest.commands) expect(names).toContain(c);
    const panels = engine.panels.map(p => p.id);
    for (const p of all) for (const id of p.manifest.editorPanels) expect(panels).toContain(id);
    expect(() => engine.frame(0)).not.toThrow();
    expect(() => engine.frame(16)).not.toThrow();
    engine.dispose();
  });

  it('읽기 명령은 JSON으로 바꿀 수 있는 값을 돌려준다', () => {
    const engine = boot();
    for (const name of ['engine.info', 'collision.stats', 'palette.list', 'gfx.getEffects', 'gfx.metrics']) {
      const r = engine.commands.execute(name, {});
      expect(r.ok, name).toBe(true);
      expect(() => JSON.stringify(r.result), name).not.toThrow();
    }
    engine.dispose();
  });

  it('gfx.setEffects는 되돌릴 수 있다', () => {
    const engine = boot();
    const before = {...effects};
    expect(engine.commands.execute('gfx.setEffects', {bloom: !before.bloom}).ok).toBe(true);
    expect(effects.bloom).toBe(!before.bloom);
    expect(engine.commands.execute('history.undo', {}).ok).toBe(true);
    expect(effects).toEqual(before);
    expect(engine.commands.execute('gfx.setEffects', {nope: true}).ok).toBe(false);
    engine.dispose();
  });
});

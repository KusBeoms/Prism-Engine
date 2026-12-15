// 엔진에 들어 있는 플러그인 목록. 새 플러그인은 여기에 한 줄 더하고 `npm run plugins:json`을 돌린다.
// 게임은 필요한 것만 골라 createEngine({plugins: [...]})에 넘겨도 된다.
import type {PluginDef} from '../kernel/index.js';
import {plugin as kit} from './prism.kit/index.js';
import {plugin as collision} from './prism.collision/index.js';
import {plugin as city} from './prism.city/index.js';
import {plugin as gfx} from './prism.gfx/index.js';
import {plugin as world} from './prism.world/index.js';
import {plugin as bench} from './prism.bench/index.js';
import {plugin as scene} from './prism.scene/index.js';
import {plugin as material} from './prism.material/index.js';
import {plugin as env} from './prism.env/index.js';
import {plugin as render} from './prism.render/index.js';
import {plugin as lights} from './prism.lights/index.js';
import {plugin as shadows} from './prism.shadows/index.js';

export const builtinPlugins: PluginDef[] = [kit, collision, city, gfx, world, bench, scene, material, env, lights, shadows, render];

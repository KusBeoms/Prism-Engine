// prism.scene: three 장면을 명령으로 읽고 바꾼다. 에디터의 장면 트리·인스펙터와 MCP의 scene/object/camera/render 도구가 이것을 쓴다.
// 게임은 host.scene, host.camera(), host.renderer를 넘긴다. 물체는 three의 정수 id로 가리킨다.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {buildForm, h} from '../../editor/forms.js';
import {box, cyl, gable, prism as prismGeo} from '../../kit/prim.js';
import {PAL, type PalName} from '../../kit/palette.js';
import {lowMat} from '../../kit/merge.js';
import {three} from '../../gfx/three-compat.js';

export const manifest: PluginManifest = {
  name: 'prism.scene',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '장면 트리 읽기, 물체 만들기·옮기기·지우기, 카메라 두기, 화면 캡처',
  dependsOn: {},
  components: [],
  systems: [],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['scene.list', 'scene.get', 'object.create', 'object.transform', 'object.setVisible', 'object.delete', 'camera.get', 'camera.set', 'render.screenshot'],
  editorPanels: ['scene.tree'],
  mcpTools: ['scene_list', 'scene_get', 'object_create', 'object_transform', 'object_setVisible', 'object_delete', 'camera_get', 'camera_set', 'render_screenshot'],
};

type V3 = {x: number; y: number; z: number};
const vec3 = {type: 'array' as const, items: {type: 'number' as const}, minItems: 3, maxItems: 3};
const r3 = (n: number) => Math.round(n * 1000) / 1000;
const arr = (v: V3) => [r3(v.x), r3(v.y), r3(v.z)];

function brief(o: any) {
  return {id: o.id, name: o.name || '', type: o.type, visible: o.visible, children: o.children.length};
}

function detail(o: any) {
  const geo = o.geometry, mat = o.material;
  const tris = geo ? (geo.index ? geo.index.count : geo.attributes?.position?.count ?? 0) / 3 : 0;
  const mats = (Array.isArray(mat) ? mat : mat ? [mat] : []).map((m: any) => ({type: m.type, name: m.name || '', color: m.color?.getHexString?.() ?? null}));
  return {...brief(o), parent: o.parent?.id ?? null, position: arr(o.position), rotation: arr(o.rotation), scale: arr(o.scale),
    triangles: Math.round(tris), instances: o.isInstancedMesh ? o.count : undefined, materials: mats,
    userData: Object.keys(o.userData ?? {})};
}

const SHAPES = {
  box: (c: number) => box(1, 1, 1, c, 0, 0, 0),
  cylinder: (c: number) => cyl(0.5, 1, c, 0, 0, 0),
  hexPrism: (c: number) => prismGeo(6, 0.5, 1, c, 0, 0, 0),
  gable: (c: number) => gable(1, 0.6, 1, c, 0, 0, 0),
} as const;

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const scene = ctx.host.scene as any;
    const cameraOf = ctx.host.camera as (() => any) | undefined;
    const renderer = ctx.host.renderer as any;
    const need = <T>(v: T | undefined, what: string): T => {if (!v) throw new Error(`게임이 host.${what}를 넘기지 않았다`); return v;};
    const find = (id: number) => {
      const o = need(scene, 'scene').getObjectById(id);
      if (!o) throw new Error(`id ${id}인 물체가 없다`);
      return o;
    };
    let made = 0;

    ctx.addCommand({
      name: 'scene.list', title: '장면 트리', readonly: true,
      description: '장면 트리를 깊이 우선으로 돌려준다. root를 주면 그 물체 아래만. 이름이나 종류로 거를 수 있다.',
      schema: {type: 'object', additionalProperties: false, properties: {
        root: {type: 'integer', title: '시작 물체 id'},
        depth: {type: 'integer', minimum: 0, maximum: 12, default: 2, title: '깊이'},
        match: {type: 'string', title: '이름에 들어간 글자'},
        limit: {type: 'integer', minimum: 1, maximum: 2000, default: 300, title: '최대 개수'},
      }},
      run({root, depth = 2, match, limit = 300}: {root?: number; depth?: number; match?: string; limit?: number}) {
        const start = root === undefined ? need(scene, 'scene') : find(root);
        const out: (ReturnType<typeof brief> & {depth: number})[] = [];
        let truncated = false;
        const walk = (o: any, d: number) => {
          if (out.length >= limit) {truncated = true; return;}
          if (!match || (o.name || '').includes(match)) out.push({...brief(o), depth: d});
          if (d < depth) for (const c of o.children) walk(c, d + 1);
        };
        walk(start, 0);
        return {result: {objects: out, truncated}};
      },
    });
    ctx.addCommand({
      name: 'scene.get', title: '물체 보기', readonly: true,
      description: 'id로 물체 하나의 위치·회전(라디안)·크기, 삼각형 수, 재질, 부모를 본다.',
      schema: {type: 'object', additionalProperties: false, required: ['id'], properties: {id: {type: 'integer'}}},
      run: ({id}: {id: number}) => ({result: detail(find(id))}),
    });
    ctx.addCommand({
      name: 'object.create', title: '물체 만들기',
      description: 'kit 프리미티브(1m 크기)를 팔레트 색으로 만들어 장면(또는 parent) 아래에 놓는다. 되돌리면 지운다.',
      schema: {type: 'object', additionalProperties: false, required: ['shape'], properties: {
        shape: {type: 'string', enum: Object.keys(SHAPES), title: '모양'},
        color: {type: 'string', enum: Object.keys(PAL), title: '팔레트 색'},
        position: {...vec3, title: '위치'}, scale: {...vec3, title: '크기'},
        name: {type: 'string', maxLength: 80, title: '이름'},
        parent: {type: 'integer', title: '부모 id'},
      }},
      run(input: {shape: keyof typeof SHAPES; color?: PalName; position?: number[]; scale?: number[]; name?: string; parent?: number}) {
        const T = three();
        const parent = input.parent === undefined ? need(scene, 'scene') : find(input.parent);
        const color = PAL[input.color ?? (Object.keys(PAL)[0] as PalName)];
        const mesh = new T.Mesh(SHAPES[input.shape](color), lowMat());
        mesh.name = input.name ?? `prism:${input.shape}:${++made}`;
        if (input.position) mesh.position.fromArray(input.position);
        if (input.scale) mesh.scale.fromArray(input.scale);
        mesh.userData.prismCreated = true;
        parent.add(mesh);
        return {result: {id: mesh.id, name: mesh.name}, label: `${mesh.name} 만들기`,
          undo: () => {parent.remove(mesh); mesh.geometry.dispose();}};
      },
    });
    ctx.addCommand({
      name: 'object.transform', title: '물체 옮기기',
      description: '물체의 위치, 회전(라디안, XYZ 오일러), 크기를 바꾼다. 준 값만 바꾼다. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['id'], properties: {
        id: {type: 'integer'}, position: {...vec3, title: '위치'}, rotation: {...vec3, title: '회전'}, scale: {...vec3, title: '크기'},
      }},
      coalesce: (i: {id: number}) => `xf:${i.id}`,
      run({id, position, rotation, scale}: {id: number; position?: number[]; rotation?: number[]; scale?: number[]}) {
        const o = find(id);
        const prev = {p: o.position.toArray(), r: o.rotation.toArray(), s: o.scale.toArray()};
        if (position) o.position.fromArray(position);
        if (rotation) o.rotation.set(rotation[0], rotation[1], rotation[2]);
        if (scale) o.scale.fromArray(scale);
        o.updateMatrixWorld?.(true);
        return {result: detail(o), label: `${o.name || id} 옮기기`, undo: () => {
          o.position.fromArray(prev.p); o.rotation.set(prev.r[0], prev.r[1], prev.r[2]); o.scale.fromArray(prev.s); o.updateMatrixWorld?.(true);
        }};
      },
    });
    ctx.addCommand({
      name: 'object.setVisible', title: '보이기·숨기기',
      description: '물체를 보이거나 숨긴다. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['id', 'visible'], properties: {id: {type: 'integer'}, visible: {type: 'boolean'}}},
      run({id, visible}: {id: number; visible: boolean}) {
        const o = find(id), prev = o.visible;
        o.visible = visible;
        return {result: {id, visible}, undo: () => {o.visible = prev;}};
      },
    });
    ctx.addCommand({
      name: 'object.delete', title: '물체 지우기',
      description: 'object.create로 만든 물체만 장면에서 뺀다(게임이 만든 물체는 숨기기를 쓴다). 되돌리면 같은 부모에 다시 붙인다.',
      schema: {type: 'object', additionalProperties: false, required: ['id'], properties: {id: {type: 'integer'}}},
      run({id}: {id: number}) {
        const o = find(id), parent = o.parent;
        if (!o.userData.prismCreated) throw new Error('게임이 만든 물체는 지우지 않는다. object.setVisible로 숨긴다');
        parent.remove(o);
        return {result: {id}, label: `${o.name} 지우기`, undo: () => parent.add(o)};
      },
    });
    ctx.addCommand({
      name: 'camera.get', title: '카메라 보기', readonly: true, schema: emptyObject,
      description: '활성 카메라의 위치, 회전, 시야각, near·far.',
      run() {
        const c = need(cameraOf, 'camera')();
        return {result: {position: arr(c.position), rotation: arr(c.rotation), fov: c.fov, near: c.near, far: c.far}};
      },
    });
    ctx.addCommand({
      name: 'camera.set', title: '카메라 두기',
      description: '활성 카메라를 position에 두고 lookAt을 바라보게 한다. 게임의 카메라 조작이 다음 프레임에 덮어쓸 수 있다. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['position'], properties: {
        position: {...vec3, title: '위치'}, lookAt: {...vec3, title: '바라볼 점'},
        fov: {type: 'number', minimum: 10, maximum: 120, title: '시야각'},
      }},
      run({position, lookAt, fov}: {position: number[]; lookAt?: number[]; fov?: number}) {
        const c = need(cameraOf, 'camera')();
        const prev = {p: c.position.toArray(), q: c.quaternion.toArray(), fov: c.fov};
        c.position.fromArray(position);
        if (lookAt) c.lookAt(lookAt[0], lookAt[1], lookAt[2]);
        if (fov) {c.fov = fov; c.updateProjectionMatrix?.();}
        c.updateMatrixWorld?.(true);
        return {result: {position: arr(c.position), rotation: arr(c.rotation)}, undo: () => {
          c.position.fromArray(prev.p); c.quaternion.fromArray(prev.q);
          if (c.fov !== prev.fov) {c.fov = prev.fov; c.updateProjectionMatrix?.();}
          c.updateMatrixWorld?.(true);
        }};
      },
    });
    ctx.addCommand({
      name: 'render.screenshot', title: '화면 캡처', readonly: true,
      description: '지금 장면을 한 번 그리고 PNG(base64)로 돌려준다. maxWidth보다 크면 줄인다. 후처리(블룸)는 빠진 본 장면이다.',
      schema: {type: 'object', additionalProperties: false, properties: {
        maxWidth: {type: 'integer', minimum: 64, maximum: 4096, default: 1024, title: '최대 너비'},
      }},
      run({maxWidth = 1024}: {maxWidth?: number}) {
        const r = need(renderer, 'renderer'), c = need(cameraOf, 'camera')();
        r.render(need(scene, 'scene'), c);
        const src: HTMLCanvasElement = r.domElement;
        let canvas = src;
        if (src.width > maxWidth && typeof document !== 'undefined') {
          canvas = document.createElement('canvas');
          canvas.width = maxWidth; canvas.height = Math.round(src.height * maxWidth / src.width);
          canvas.getContext('2d')!.drawImage(src, 0, 0, canvas.width, canvas.height);
        }
        const url = canvas.toDataURL('image/png');
        return {result: {mimeType: 'image/png', width: canvas.width, height: canvas.height, data: url.slice(url.indexOf(',') + 1)}};
      },
    });

    ctx.addPanel({id: 'scene.tree', title: '장면', mount(el, api) {
      const list = h('div', {class: 'prism-tree'});
      const info = h('pre', {class: 'prism-out'});
      const filter = h('input', {placeholder: '이름 거르기'}) as HTMLInputElement;
      let selected: number | null = null, form: ReturnType<typeof buildForm> | null = null;
      const xfSchema = api.commands.list().find(c => c.name === 'object.transform')!.schema;
      const inspector = h('div', {});
      const select = (id: number) => {
        selected = id;
        const r = api.execute('scene.get', {id});
        info.textContent = JSON.stringify(r.result, null, 1);
        const d = r.result as {position: number[]; rotation: number[]; scale: number[]} | undefined;
        inspector.replaceChildren();
        if (!d) return;
        form = buildForm(xfSchema, {id, position: d.position, rotation: d.rotation, scale: d.scale},
          v => api.execute('object.transform', {...v, id: selected}));
        inspector.append(form.el);
      };
      const refresh = () => {
        const r = api.execute('scene.list', {depth: 3, match: filter.value || undefined});
        const objs = (r.result as {objects: {id: number; name: string; type: string; depth: number}[]} | undefined)?.objects ?? [];
        list.replaceChildren(...objs.map(o => {
          const row = h('div', {class: 'prism-row', style: `padding-left:${o.depth * 12}px`}, `${o.name || '(이름 없음)'} · ${o.type}`);
          row.onclick = () => select(o.id);
          return row;
        }));
      };
      filter.oninput = refresh;
      const btn = h('button', {}, '새로 읽기');
      btn.onclick = refresh;
      el.append(filter, btn, list, inspector, info);
      refresh();
    }});
  },
});

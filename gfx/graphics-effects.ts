// Runtime switches also make each graphics stage independently comparable.
// hdr: 장면을 half float 타깃에 그리고 엔진 후처리(블룸·노출·톤매핑·FXAA, gfx/post/)로 낸다. 기본은 꺼짐(지금 화면 유지).
import {defaultPostSettings, POST_VIEWS, type PostSettings} from './post/hdr-post.js';
import {TONEMAPS} from './post/tonemap.js';

export interface GraphicsEffects {tone: boolean; shadows: boolean; bloom: boolean; reflection: boolean; hdr: boolean}
const params = new URLSearchParams(typeof location === 'undefined' ? '' : location.search);
export const effects: GraphicsEffects = {
  tone: params.get('tone') !== '0', shadows: params.get('shadows') !== '0',
  bloom: params.get('bloom') !== '0', reflection: params.get('reflection') !== '0',
  hdr: params.get('hdr') === '1',
};
export function setGraphicsEffects(next: Partial<GraphicsEffects>) {Object.assign(effects, next);}

/** HDR 후처리 설정. 주소 옵션: ?tonemap=agx ?ev=0.5 ?autoexp=1 ?fxaa=0 ?taa=1 ?postview=bloom */
export const post: PostSettings = defaultPostSettings();
{
  const tm = params.get('tonemap');
  if (tm && (TONEMAPS as readonly string[]).includes(tm)) post.toneMap = tm as PostSettings['toneMap'];
  const ev = Number(params.get('ev'));
  if (params.has('ev') && Number.isFinite(ev)) post.exposureEV = ev;
  if (params.get('autoexp') === '1') post.autoExposure = true;
  if (params.get('fxaa') === '0') post.fxaa = false;
  if (params.get('taa') === '1') post.taa = true;
  const v = params.get('postview');
  if (v && (POST_VIEWS as readonly string[]).includes(v)) post.view = v as PostSettings['view'];
}
export function setPostSettings(next: Partial<PostSettings>) {Object.assign(post, next);}

// 플레이 단추: 게임(스크립트)으로 시작하고, 게임이 도는 동안 입력과 2D 화면을 붙인다(player/runtime.ts).
// 누가 시작했든(사람, AI) 엔진이 game 방식으로 돌고 있으면 붙고, 끝나면 뗀다.
import {h} from '../api/dom.js';
import {startGame, type GameError, type GameHandle} from '../player/runtime.js';
import type {Engine} from './engine.js';

/** 받은 스크립트를 켤지 묻는다 */
export function askTrust(): Promise<boolean> {
  return new Promise((resolve) => {
    const yes = h('button', {class: 'primary', textContent: '켜고 시작'});
    const no = h('button', {textContent: '취소'});
    const box = h('dialog', {class: 'pr-ask'},
      h('p', {}, '이 파일에는 스크립트가 들어 있습니다. 스크립트는 파일이나 인터넷에 닿지 못하지만 게임 안의 것은 무엇이든 바꿀 수 있습니다. 믿는 사람이 보낸 파일만 켜세요.'),
      h('div', {class: 'pr-ask-row'}, no, yes));
    const done = (v: boolean) => {
      box.remove();
      resolve(v);
    };
    yes.onclick = () => done(true);
    no.onclick = () => done(false);
    box.addEventListener('cancel', () => done(false));
    box.addEventListener('keydown', (e) => e.stopPropagation());
    document.body.append(box);
    box.showModal();
  });
}

export class GamePlay {
  private handle: GameHandle | null = null;
  constructor(private engine: Engine, private canvas: HTMLCanvasElement, private overlay: HTMLElement, private showView: () => void,
    private onError: (e: GameError) => void) {}

  /** 게임이 도는가 (마우스와 키는 게임 것이다) */
  get running(): boolean {return !!this.handle;}

  /** 플레이 단추. mode auto는 스크립트가 붙은 노드가 있으면 게임, 없으면 걷기 */
  async start(mode: string): Promise<void> {
    const r = mode === 'game' ? this.engine.tryCall('script.list') : null;
    if (mode === 'game' && !this.hasScripts()) mode = 'walk';
    if (mode === 'game' && r?.ok && (r.result as {blocked: boolean}).blocked) {
      if (!await askTrust()) return;
      this.engine.allowScripts();
    }
    this.showView();
    this.engine.call('play.start', {mode});
  }

  stop(): void {
    this.engine.call('play.stop', this.handle ? {keep: 'none'} : {});
  }

  /** 스크립트가 붙은 노드가 있는가 */
  private hasScripts(): boolean {
    const r = this.engine.tryCall('scene.find', {query: 'comp:script', limit: 1});
    return r.ok && ((r.result as {count?: number}).count ?? 0) > 0;
  }

  /** play.state가 바뀔 때마다 */
  sync(state: {active?: boolean; mode?: string}): void {
    const on = !!state.active && state.mode === 'game';
    if (on && !this.handle)
      this.handle = startGame({engine: this.engine, canvas: this.canvas, uiRoot: this.overlay, onError: this.onError, onEscape: () => this.stop()});
    else if (!on && this.handle) {
      const h = this.handle;
      this.handle = null;
      h.stop();
    }
  }
}

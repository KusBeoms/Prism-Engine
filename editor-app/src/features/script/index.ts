// 게임 스크립트: 스크립트 창과 '게임' 작업 공간, 예제 게임. 명령·입력 표 창은 엔진 플러그인 쪽에 있다(engine/plugins/script/editor)
import {defineFeature, EDITOR_API} from '@prism/editor';
import {scriptBench} from './bench.js';
import {buildHunt, buildTeam} from './example-ai.js';
import {buildDrive} from './example-drive.js';
import {buildOnline} from './example-online.js';
import {buildSoccer} from './example-soccer.js';
import {buildExample} from './example.js';
import {ScriptService} from './service.js';

export default defineFeature({
  id: 'script', api: EDITOR_API,
  workspaces: [{id: 'game', title: '게임', order: 55, hide: ['project', 'history'], centerRatio: 0.42}],
  panels: [{id: 'script-bench', title: '스크립트', order: 105, places: [{workspace: 'game', side: 'center', order: 10}], create: scriptBench}],
  menus: ([['하늘섬 별 모으기', buildExample], ['2인 미니 축구', buildSoccer], ['5대5 축구', buildTeam], ['쫓아오는 적', buildHunt], ['도시 운전', buildDrive], ['온라인 공놀이', buildOnline]] as const).map(([name, build], i) => (
    {menu: '만들기', label: `예제 게임: ${name}`, order: 990 + i, needs: 'engine' as const, action(app) {
      try {
        app.notify('info', `예제 게임을 만들었습니다: ${build(app.engine()!)}. 플레이를 누르세요`);
      } catch (e) {
        app.notify('error', `예제 게임: ${(e as Error).message}`);
      }
    }})),
  activate(app) {
    const service = new ScriptService(app.engine()!, () => app.syncFiles(), app.notify);
    service.start();
    app.topics.on('history', () => service.onHistory());
    // 인스펙터의 열기 단추, 오류 알림
    window.addEventListener('prism:open-script', () => app.showWorkspace('game', 'script-bench'));
  },
});

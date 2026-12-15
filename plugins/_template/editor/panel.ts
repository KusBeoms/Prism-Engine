// 에디터 패널. 명령 스키마로 칸을 만들고, 값을 바꾸면 명령을 부른다(엔진 로직을 여기 쓰지 않는다).
import type {EditorApi} from '../../../kernel/index.js';
import {buildForm} from '../../../editor/forms.js';

export function mountTemplatePanel(el: HTMLElement, api: EditorApi) {
  const cmd = api.commands.list().find(c => c.name === 'template.setSpeed')!;
  const form = buildForm(cmd.schema, {}, v => api.execute('template.setSpeed', v));
  el.append(form.el);
}

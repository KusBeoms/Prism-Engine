// JSON 파일 저장: 한 번에 하나씩, 임시 파일에 다 쓴 뒤 바꿔 넣는다.
// 그냥 덮어쓰면 쓰는 도중에 앱이 꺼지거나 두 저장이 겹칠 때 반쪽 파일이 남아, 다음에 켤 때 읽지 못한다.
import {promises as fsp} from 'node:fs';
import * as path from 'node:path';

const last = new Map<string, Promise<void>>();

export function saveJson(file: string, value: unknown): Promise<void> {
  const text = JSON.stringify(value);
  const run = async () => {
    await fsp.mkdir(path.dirname(file), {recursive: true});
    await fsp.writeFile(`${file}.tmp`, text);
    await fsp.rename(`${file}.tmp`, file);
  };
  const p = (last.get(file) ?? Promise.resolve()).then(run, run);
  last.set(file, p);
  return p;
}

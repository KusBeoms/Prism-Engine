// 파일 저장: 임시 파일에 다 쓴 뒤 바꿔 넣는다. JSON 설정은 한 번에 하나씩.
// 그냥 덮어쓰면 쓰는 도중에 앱이 꺼지거나 두 저장이 겹칠 때 반쪽 파일이 남아, 다음에 켤 때 읽지 못한다.
import {constants, promises as fsp} from 'node:fs';
import * as path from 'node:path';

/** 바이트를 쓰거나 다른 파일을 옮겨 쓴다. 쓰는 도중에 실패하거나 꺼져도 있던 파일은 그대로다 */
export async function replaceFile(file: string, data: Uint8Array | {from: string}): Promise<void> {
  await fsp.mkdir(path.dirname(file), {recursive: true});
  const tmp = path.join(path.dirname(file), `.${path.basename(file)}.prism-tmp`);
  try {
    if (data instanceof Uint8Array) await fsp.writeFile(tmp, data);
    else await fsp.copyFile(data.from, tmp, constants.COPYFILE_FICLONE);
    const h = await fsp.open(tmp, 'r+');
    try {await h.sync();} finally {await h.close();}
    await fsp.rename(tmp, file);
  } catch (e) {
    await fsp.rm(tmp, {force: true}).catch(() => {});
    throw e;
  }
}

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

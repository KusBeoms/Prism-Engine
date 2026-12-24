// TS를 JS로: 타입만 지우고 줄은 그대로 둔다(오류 줄 번호가 맞는다). 2D 화면과 게임 스크립트가 같이 쓴다.
import {transform} from 'sucrase';

/** TS → JS (타입만 지운다. import·export와 최신 문법은 그대로 둔다). 틀리면 줄 번호가 든 오류를 던진다 */
export function tsToJs(code: string, file = 'app.ts'): string {
  try {
    return transform(code, {transforms: ['typescript'], disableESTransforms: true, filePath: file}).code;
  } catch (e) {
    throw new Error(`${file}: ${(e as Error).message}`);
  }
}

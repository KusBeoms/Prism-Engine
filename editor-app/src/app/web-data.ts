// 웹 엔진이 IndexedDB(Emscripten IDBFS, /prism)에 둔 설정·내 에셋·복구 파일을 읽는다. 네이티브 엔진으로 처음 켤 때 한 번 옮긴다.
const DB = '/prism', STORE = 'FILE_DATA';

export interface WebFile {rel: string; bytes: Uint8Array}

export async function readWebData(idb: IDBFactory = indexedDB): Promise<WebFile[]> {
  // 없는 데이터베이스를 열면 빈 것이 생긴다: 있는지 먼저 본다
  if (!(await idb.databases()).some((d) => d.name === DB)) return [];
  const db = await new Promise<IDBDatabase>((ok, bad) => {
    const r = idb.open(DB);
    r.onsuccess = () => ok(r.result);
    r.onerror = () => bad(r.error);
  });
  try {
    if (!db.objectStoreNames.contains(STORE)) return [];
    const out: WebFile[] = [];
    await new Promise<void>((ok, bad) => {
      const r = db.transaction(STORE, 'readonly').objectStore(STORE).openCursor();
      r.onerror = () => bad(r.error);
      r.onsuccess = () => {
        const c = r.result;
        if (!c) return ok();
        const bytes = (c.value as {contents?: Uint8Array}).contents;
        const key = String(c.key);
        if (bytes && key.startsWith(`${DB}/`)) out.push({rel: key.slice(DB.length + 1), bytes: new Uint8Array(bytes)});
        c.continue();
      };
    });
    return out;
  } finally {
    db.close();
  }
}

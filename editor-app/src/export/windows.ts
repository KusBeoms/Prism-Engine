// 윈도우 플레이어(prism_app.exe)에 게임의 이름·버전·아이콘을 입힌다. 윈도우가 아닌 곳에서도 된다.
import * as ResEdit from 'resedit';
import type {GameSettings} from './project.js';

export function brandExe(exe: Uint8Array, s: Pick<GameSettings, 'name' | 'version'>, ico: Uint8Array): Buffer {
  const pe = ResEdit.NtExecutable.from(exe);
  const res = ResEdit.NtExecutableResource.from(pe);
  const icon = ResEdit.Data.IconFile.from(ico);
  ResEdit.Resource.IconGroupEntry.replaceIconsForResource(res.entries, 1, 1033, icon.icons.map((i) => i.data));
  const info = ResEdit.Resource.VersionInfo.fromEntries(res.entries)[0] ?? ResEdit.Resource.VersionInfo.createEmpty();
  const [a, b, c] = s.version.split('.').map(Number);
  info.setFileVersion(a, b, c, 0, 1033);
  info.setProductVersion(a, b, c, 0, 1033);
  info.setStringValues({lang: 1033, codepage: 1200}, {ProductName: s.name, FileDescription: s.name, FileVersion: s.version, ProductVersion: s.version});
  info.outputToResourceEntries(res.entries);
  res.outputResource(pe);
  return Buffer.from(pe.generate());
}

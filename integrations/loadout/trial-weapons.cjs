'use strict';

const fs = require('node:fs');
const path = require('node:path');
// 原版 Release_Launch 的三组试用装备。TP82 对应副武器，PTRD 对应主武器。
const trials = [
  ['PEACE', 2, 'PEACE_RU-TP82'], ['SNIPER', 2, 'SNIPER_RU-TP82'], ['SNIPER', 1, 'SNIPER_RU-PTRD'],
];

function extend(files) {
  const root = 'game/definitions/';
  const read = name => JSON.parse(files.get(root + name).toString('utf8'));
  const roleName = 'DT_CharacterDefinition.json';
  const roles = read(roleName), weapons = read('DT_WeaponDefinition.json')[0].Rows;
  for (const [role, , scoped] of trials) {
    const scope = roles[0].Rows[role]?.CustomScope?.WeaponScope;
    const gun = weapons[scoped.slice(role.length + 1)];
    if (!Array.isArray(scope) || !gun?.WeaponClass || !gun?.DefaultConfig)
      throw Error('Unexpected retail data for ' + scoped);
    if (!scope.includes(scoped)) scope.push(scoped);
  }
  files.set(root + roleName, Buffer.from(JSON.stringify(roles)));
}

// 标记只由工具箱 UI 写入。一次登录只消费本机当前档案帐号的三个固定文件，不新增网络入口。
// 先用原有档案写入器保存，后删除标记；重复遇到同一份请求，装备结果相同。
function consume(socket, store, loadoutDir) {
  const owner = socket.playerId;
  if (!socket.joinAuthenticated || !/^76561[0-9]{12}$/.test(owner || '') || BigInt(owner) <= 76561197960265728n || BigInt(owner) > 76561202255233023n) return;
  const dir = path.join(path.dirname(loadoutDir), 'brt-trial-weapons');
  try {
    if (!fs.lstatSync(dir, {throwIfNoEntry:false})?.isDirectory()) return;
    for (const [role, op, scoped] of trials) {
      const file = path.join(dir, owner + '-' + scoped);
      const info = fs.lstatSync(file, {throwIfNoEntry:false});
      if (!info?.isFile() || info.size !== 0) continue;
      if (store.commitNativeEdit(owner, role, (row, definition) =>
        store.updateNativeEquipment(role, row, definition, op, scoped, null))) fs.unlinkSync(file);
    }
  } catch(err) {
    // 试用失败不能破坏玩家正常登录。未成功消费的请求保留供下次重试。
    console.warn('[BRT-TRIAL] Unable to apply requested loadout:', err.code || err.message);
  }
}
// 大厅进入后通常缓存角色档案；已经登录的人点工具箱时可能整场都不再读取档案。
// 只为本机已认证的会话检查该账号的固定请求；断开或重新绑定时取消旧检查。
const active = new WeakMap();
function follow(socket, getStore, loadoutDir) {
  active.get(socket)?.();
  const owner = socket.playerId;
  const local = ip => ip === '127.0.0.1' || ip === '::ffff:127.0.0.1' || ip === '::1';
  if (!socket.joinAuthenticated || !local(socket.localAddress) || !local(socket.remoteAddress) ||
      !/^76561[0-9]{12}$/.test(owner || '')) return;
  const timer = setInterval(() => {
    if (socket.destroyed || !socket.joinAuthenticated || socket.playerId !== owner) return stop();
    try {
      consume(socket, getStore(), loadoutDir);
    } catch (err) {
      // 后台检查不能令档案服务退出；保留请求，留待下一次登录处理。
      stop();
      console.warn('[BRT-TRIAL] Unable to check active lobby request:', err.code || err.name);
    }
  }, 2000).unref();
  function stop() {
    clearInterval(timer);
    socket.removeListener('close', stop);
    active.delete(socket);
  }
  active.set(socket, stop);
  socket.once('close', stop);
}
module.exports = {extend, consume, follow};

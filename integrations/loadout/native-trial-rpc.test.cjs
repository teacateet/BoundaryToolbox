'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { randomBytes } = require('node:crypto');
const { fixture } = require('./fixture.cjs');
const { managed } = require('./fixture-kit.cjs');
const { createRoomSpawnClient } = require('./room-spawn-client.cjs');

// 直接走游戏档案协议；不要用工具箱设置页的待执行文件代替玩家的选择。
// 参数：已知协议 fixture 来源、QA 输出目录、可选的实际档案服务来源。
const source = fs.realpathSync(process.argv[2]);
const scratch = path.resolve(process.argv[3]);
const serviceSource = fs.realpathSync(process.argv[4] || source);
fs.mkdirSync(scratch, { recursive: true });
const key = randomBytes(32).toString('hex');
process.env.BRT_SPAWN_ROOMS = JSON.stringify({ arsenal: key });
const owner = '76561198012345671', peer = '76561198012345672';
const slots = rows => rows.map(r => [r.PrimaryWeapon, r.SecondWeapon]);
fixture(source, async f => {
    // fixture 提供协议客户端；生产 prepare 独立验证被测服务。只复制代码，不接触原目录中的玩家档案。
    const service = path.join(f.root, 'profile-source');
    fs.mkdirSync(service);
    for (const item of ['index.js', 'game', 'node_modules']) {
        fs.cpSync(fs.realpathSync(path.join(serviceSource, item)), path.join(service, item), { recursive: true });
    }
    const { appDir, loadoutDir, sourceEntrySha256, sourceStoreSha256 } = managed(f.root, service);
    const queue = path.join(path.dirname(loadoutDir), 'brt-trial-weapons');
    await f.start(appDir);
    let client = await f.login(owner);
    const other = await f.login(peer);
    const previous = slots(await client.archive('PEACE', 'SNIPER'));
    const otherBefore = slots(await other.archive('PEACE', 'SNIPER'));
    const expected = [[previous[0][0], 'PEACE_RU-TP82'], ['SNIPER_RU-PTRD', 'SNIPER_RU-TP82']];
    // 原版军械库还读取拥有物清单；成功写入档案不能代替该回包。
    const pb = require(path.join(service, 'node_modules/protobufjs'));
    const queryAssets = pb.loadSync(path.join(appDir, 'game/proto/Response/QueryAssetsResponse.proto'))
        .lookupType('ProjectBoundary.QueryAssetsResponse');
    const catalog = queryAssets.decode(await client.exchange('/assets.Assets/QueryAssets', Buffer.alloc(0)));
    const assetIds = [expected[0][1], ...expected[1]];
    for (const id of assetIds)
        assert.equal(catalog.ItemDatas.filter(item => item.ItemId === id).length, 1, id);
    await client.equip('PEACE', 2, expected[0][1]);
    await client.equip('SNIPER', 2, expected[1][1]);
    await client.equip('SNIPER', 1, expected[1][0]);
    assert.deepEqual(slots(await client.archive('PEACE', 'SNIPER')), expected);
    assert.deepEqual(slots(await other.archive('PEACE', 'SNIPER')), otherBefore);
    await f.stop();
    await f.start(appDir);
    client = await f.login(owner);
    const saved = await client.archive('PEACE', 'SNIPER');
    assert.deepEqual(slots(saved), expected);
    const room = createRoomSpawnClient({ origin: f.origin(), roomId: 'arsenal', credential: key });
    const admitted = await room.admit(owner);
    const spawned = [];
    for (const [idx, row] of saved.entries()) {
        const role = row.RoleID.toUpperCase();
        const config = await admitted.prepare(idx + 1, { role, primary: row.PrimaryWeapon, secondary: row.SecondWeapon });
        assert.equal(config.CharacterID, role);
        spawned.push([config.FirstWeaponPartData.WeaponID, config.SecondWeaponPartData.WeaponID]);
    }
    assert.deepEqual(spawned, expected);
    await client.equip('PEACE', 2, previous[0][1]);
    await client.equip('SNIPER', 1, previous[1][0]);
    await client.equip('SNIPER', 2, previous[1][1]);
    assert.deepEqual(slots(await client.archive('PEACE', 'SNIPER')), previous);
    assert.ok(!fs.existsSync(queue));
    fs.writeFileSync(path.join(scratch, 'native-rpc.json'), JSON.stringify({
        sourceEntrySha256, sourceStoreSha256, nodeVersion: process.version,
        assetIds,
        savedAfterRestart: expected, spawnConfig: spawned, secondAccountUnchanged: true,
        restoredOrdinaryWeapons: true, toolboxRequestUsed: false, inGameMenuObserved: false,
    }, null, 2));
    console.log('PASS: direct role RPC, restart, two spawn configurations and restore; no toolbox requests');
}, { roleSuccess: 200, scratch }).catch(err => { console.error(err); process.exitCode = 1; });

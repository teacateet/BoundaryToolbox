'use strict';

const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const { Worker } = require('node:worker_threads');
const { installRoomSpawn } = require('../loadout/room-spawn.cjs');
const {
    createProgressStore,
    progressOwner,
    createArmoryProtocol,
    createMissionProtocol,
    createAssetsProtocol,
    selectQueryAssets,
    chunkUnlockAssets,
    MAX_RETAIL_TCP_FRAME_BYTES,
    MAX_ASSETS_RESPONSE_BYTES,
} = require('./profile-progress.cjs');
const { normalizeRules } = require('./progression-rules.cjs');

let protobuf;
try { protobuf = require('protobufjs'); } catch (error) {
    if (error.code !== 'MODULE_NOT_FOUND') throw error;
}

const owner = '76561197960265730';
const guest = '76561197960265731';

const richRules = () => normalizeRules({
    schemaVersion: 1,
    buildId: 14530908,
    source: 'native-datatable',
    nativeAccountExp: { 1: 100, 2: 250, 3: 500 },
    nativeOperatorExp: {
        PEACE: { firstLevel: 1, maxLevel: 3, nativeExp: [80, 160, 160] },
        Sniper: { firstLevel: 1, maxLevel: 3, nativeExp: [90, 180, 180] },
    },
    unlocks: [
        {
            id: 'Player_Level2',
            kind: 'account-level',
            questId: 'Player-LevelUp2',
            prerequisites: [],
            inherit: false,
            rewards: [{ itemId: 'ABG_LVL2', amount: 1 }, { itemId: 'SpaceCoin', amount: 600 }],
            logic: 'none',
            conditions: [{ eventId: 'Player_LevelUp', requirement: 1, nativeEvent: { nativeType: 1 } }],
        },
        {
            id: 'SNIPER_Level2',
            kind: 'operator-level',
            questId: 'SNIPER-LevelUp2',
            prerequisites: [],
            inherit: false,
            rewards: [{ itemId: 'SNIPER_GSW-PSR-C', amount: 1 }],
            logic: 'none',
            conditions: [{ eventId: 'SNIPER_LevelUp', requirement: 1, nativeEvent: { nativeType: 1 } }],
        },
        {
            id: 'PEACE_Level2',
            kind: 'operator-level',
            questId: 'PEACE-LevelUp2',
            prerequisites: [],
            inherit: false,
            rewards: [{ itemId: 'PEACE_RU-AKM', amount: 1 }],
            logic: 'none',
            conditions: [{ eventId: 'PEACE_LevelUp', requirement: 1, nativeEvent: { nativeType: 1 } }],
        },
        {
            id: 'GSW-PSR-C_KILL10',
            kind: 'weapon-master',
            questId: 'PSRC-KILL10',
            prerequisites: [],
            inherit: false,
            rewards: [{ itemId: 'GSW-PSR-C_MAG-EXT', amount: 1 }],
            logic: 'none',
            conditions: [{ eventId: 'PSRC-Kill', requirement: 10, nativeEvent: { stateMachine: 'SMEvent_Kill_PSRC_C' } }],
        },
    ],
    nativeStoreProducts: {
        SkinPack01: {
            display: true,
            items: ['PEACE_Suit_VIP'],
            prices: [{ currencyType: 0, amount: 500, discount: 0 }, { currencyType: 1, amount: 50, discount: 0 }],
        },
    },
});

const fixtureRules = () => ({ account: { firstLevel: 1, levelCosts: [100, 250] } });
const match = { score: 242, xp: 105, kills: 3, deaths: 2, assists: 1, outcome: 'won' };

function setup(t) {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'brt-progress-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    return path.join(root, 'loadouts');
}

test('career readback preserves previous counters, takes personal bests and leaves both stores unchanged', t => {
    const { combinedStats } = require('./career.cjs');
    const progress = createProgressStore(setup(t), fixtureRules);
    progress.settle(owner, crypto.randomUUID(), { ...match, maxKillDistanceCm:500, maxKillStreak:3 });
    const prior = {Games_Career:'2', Wins_Career:'1', Kill_Career:'9007199254740993', Death_Career:'5',
        KillDistance_Career:'1200', KillStreak_Career:'2', Level_Player:'1', Exp_Player:'70'};
    const copy = { ...prior };
    for (let i = 0; i < 2; i++) {
        const rows = combinedStats(prior, progress.datapoints(owner));
        const totals = Object.fromEntries(rows.map(({Key, Value}) => [Key, Value]));
        assert.equal(rows.length, Object.keys(totals).length);
        assert.equal(totals.Games_Career, '3');
        assert.equal(totals.Wins_Career, '2');
        assert.equal(totals.Kill_Career, '9007199254740996');
        assert.equal(totals.Death_Career, '7');
        assert.equal(totals.KillDistance_Career, '1200');
        assert.equal(totals.KillStreak_Career, '3');
        assert.equal(totals.Level_Player, '2');
        assert.equal(totals.Exp_Player, '5');
    }
    assert.deepEqual(prior, copy);
    assert.equal(progress.snapshot(owner).completed, 1);
});

test('first settlement, rank change, reopen, retry, conflict, and account isolation preserve existing kit', t => {
    const dir = setup(t);
    fs.mkdirSync(dir);
    const kit = path.join(dir, owner + '.json');
    const savedBytes = Buffer.from(JSON.stringify({ playerId: owner, roles: { pEaCe: { primaryWeapon: 'PEACE_GSW-AR' } } }));
    fs.writeFileSync(kit, savedBytes);
    const progress = createProgressStore(dir, fixtureRules);
    const initial = progress.snapshot(owner);
    assert.equal(initial.level, 1);
    assert.equal(initial.completed, 0);
    assert.deepEqual(fs.readdirSync(dir), [owner + '.json']);

    const matchId = crypto.randomUUID();
    const settled = progress.settle(owner, matchId, match);
    assert.deepEqual(settled, {
        matchId, previousLevel: 1, level: 2, previousXp: 0, totalXp: 105,
        earnedXp: 105, experienceInLevel: 5, previousExperienceInLevel: 0,
        curveAvailable: true, nextLevelXp: 250,
    });
    assert.deepEqual(progress.settle(owner, matchId, match), settled);
    const reopened = createProgressStore(dir, fixtureRules);
    assert.deepEqual(reopened.settle(owner, matchId, match), settled);
    assert.throws(() => reopened.settle(owner, matchId, { ...match, xp: 400 }), { status: 409 });
    assert.deepEqual(reopened.snapshot(owner), {
        level: 2, xp: 5, totalXp: 105, score: 242, kills: 3, deaths: 2,
        assists: 1, completed: 1, wins: 1, losses: 0,
    });
    assert.deepEqual(reopened.snapshot(guest), initial);
    assert.equal(reopened.settle(guest, matchId, { ...match, xp: 5 }).level, 1);
    assert.equal(reopened.snapshot(owner).totalXp, 105);
    assert.deepEqual(fs.readFileSync(kit), savedBytes);
});

test('simultaneous writers preserve distinct matches and deduplicate a repeated match', async t => {
    const dir = setup(t);
    const matchId = crypto.randomUUID();
    const worker = id => new Promise((resolve, reject) => {
        const w = new Worker(`
            const {workerData, parentPort} = require('node:worker_threads');
            const {createProgressStore} = require(workerData.module);
            const progress = createProgressStore(workerData.dir, () => null);
            parentPort.postMessage(progress.settle(workerData.owner, workerData.id, workerData.match));
        `, { eval: true, workerData: { module: require.resolve('./profile-progress.cjs'), dir, owner, id, match } });
        w.once('error', reject);
        w.once('message', resolve);
    });
    const results = await Promise.all([worker(matchId), worker(matchId), worker(crypto.randomUUID())]);
    assert.deepEqual(results[0], results[1]);
    assert.equal(createProgressStore(dir, fixtureRules).snapshot(owner).totalXp, 210);
});

test('operator levels, weapon kill unlocks, armory purchase, mission query, datapoints, and live settlement push', t => {
    const dir = setup(t);
    const progress = createProgressStore(dir, richRules);
    const missionProto = protobuf ? createMissionProtocol(protobuf) : null;
    const armoryProto = protobuf ? createArmoryProtocol(protobuf) : null;
    if (protobuf) {
        assert.ok(armoryProto);
        const assetId = 'GSW-PSR_MZL-FLASHHIDER';
        const assetReply = protobuf.Reader.create(createAssetsProtocol(protobuf).encode([assetId]));
        assert.equal(assetReply.uint32(), 8);
        assert.equal(assetReply.int32(), 0);
        assert.equal(assetReply.uint32(), 18);
        const assetEntry = protobuf.Reader.create(assetReply.bytes());
        assert.equal(assetEntry.uint32(), 10);
        assert.equal(assetEntry.string(), assetId);
    }

    const calls = [];
    const fakeSocket = {
        destroyed: false,
        joinAuthenticated: true,
        playerId: owner,
        localAddress: '127.0.0.1',
        remoteAddress: '127.0.0.1',
        once() {},
    };
    progress.attachSocket(fakeSocket, (name, body) => calls.push({ name, body }));

    // Before first match: locked controlled items, 0 coins.
    let inv = progress.inventory(owner);
    assert.equal(inv.coins, 0);
    assert.equal(inv.unlocked.has('abg_lvl2'), false);
    assert.equal(inv.unlocked.has('sniper_gsw-psr-c'), false);
    assert.equal(inv.unlocked.has('gsw-psr-c_mag-ext'), false);
    assert.equal(inv.unlocked.has('peace_suit_vip'), false);

    // Match with Sniper XP (100 -> level 2), GSW-PSR-C 10 kills, headshots, medals, scoreboard teams.
    const room = crypto.randomUUID(), run = crypto.randomUUID(), connectionId = crypto.randomUUID();
    const signer = crypto.randomBytes(32), secret = crypto.randomBytes(32);
    const verifier = crypto.createHash('sha256').update(secret).digest('hex');
    const signature = crypto.createHmac('sha256', signer)
        .update(['brt-local-room-v1', run, room, owner, verifier].join('\n')).digest('hex');
    let route;
    const register = installRoomSpawn({ post(_path, handler) { route = handler; } }, null, null, undefined, signer.toString('hex'), progress);
    assert.equal(register(room, owner, { owner, verifier, signature }, run, () => true), true);

    const secretHex = secret.toString('hex');
    function post(op, body) {
        const result = { status: 200 };
        const res = { set() {}, status(s) { result.status = s; return res; }, json(v) { result.body = v; }, end() {} };
        route({ headers: { authorization: 'Bearer ' + secretHex }, socket: { remoteAddress: '127.0.0.1' }, params: { room: 'pve-' + room, op }, body }, res);
        return result;
    }
    assert.equal(post('admit', { authenticatedSteamId: owner, connectionId }).status, 204);
    const reply = post('match-result', {
        connectionId,
        authenticatedSteamId: owner,
        score: 850,
        xp: 120,
        kills: 10,
        deaths: 1,
        assists: 2,
        outcome: 'won',
        headshots: 4,
        maxKillDistance: 137,
        maxKillStreak: 6,
        shotsFired: 80,
        shotsHit: 24,
        mapName: 'MiniFarm',
        modeName: 'Rush_PVE_Hard',
        operators: {
            SNIPER: { xp: 100, score: 850, kills: 10, deaths: 1, maxKillStreak: 6, usageTime: 320 },
        },
        weapons: {
            'SNIPER_GSW-PSR-C': { kills: 10, headshots: 4, fires: 40, hits: 16, damage: 1200 },
        },
        medals: { headshot: 4, DoubleKill: 1 },
        teams: [
            {
                id: '0',
                score: 100,
                result: 'Win',
                players: [
                    { userId: owner, nickName: 'Ace,Operator:Zero', score: 850, kills: 10, assists: 2, deaths: 1 },
                ],
            },
            { id: '1', score: 42, result: 'Lose', players: [] },
        ],
    });
    assert.equal(reply.status, 200);
    assert.equal(reply.body.level, 2);

    // Check pushed ServerCalls on the client socket.
    assert.deepEqual(calls.map(c => c.name), [
        'UnlockAssetsServerCall',
        'UpdateCurrencyServerCall',
        'GameEndSettlementServerCall',
    ]);
    assert.deepEqual(calls[0].body.items.sort(), ['ABG_LVL2', 'GSW-PSR-C_MAG-EXT', 'SNIPER_GSW-PSR-C']);
    assert.equal(calls[1].body.coin, 600);
    const endCall = calls[2].body;
    assert.equal(endCall.spaceCoin, 600);
    assert.equal(endCall.medalSettlement, 'headshot:4,DoubleKill:1');
    assert.equal(endCall.resultSettlement.mapName, 'MiniFarm');
    assert.equal(endCall.resultSettlement.modeName, 'Rush_PVE_Hard');
    assert.equal(endCall.resultSettlement.teamData[0].result, 'Win');
    assert.equal(endCall.resultSettlement.teamData[0].playerData[0],
        `UserID:${owner},NickName:Ace Operator Zero,Score:850,Kill:10,Assist:2,Death:1`);
    assert.deepEqual(endCall.expSettlement, [
        { originId: 'Exp_Player', level: { pre: 1, post: 2 }, exp: { pre: 0, post: 20 } },
        { originId: 'Exp_SNIPER', level: { pre: 1, post: 2 }, exp: { pre: 0, post: 10 } },
    ]);
    const before = (progressionID, questID, eventId) => ({
        progressionID, questID, events: [{ eventId, count: 0 }], done: false, completionTime: 0,
    });
    const oldItem = [
        before('Player_Level2', 'Player-LevelUp2', 'Player_LevelUp'),
        before('SNIPER_Level2', 'SNIPER-LevelUp2', 'SNIPER_LevelUp'),
        before('GSW-PSR-C_KILL10', 'PSRC-KILL10', 'PSRC-Kill'),
    ];
    const newItem = oldItem.map((item, i) => ({
        ...item, events: [{ ...item.events[0], count: i === 2 ? 10 : 1 }], done: true, completionTime: 1,
    }));
    assert.deepEqual(endCall.missionSettlement, [{
        progressions: { oldItem, newItem }, activities: { updatedActivities: [] },
    }]);

    // QueryProgress & mission proto encoding check.
    const progs = progress.progressions(owner);
    if (missionProto) {
        const encoded = missionProto.encode(progs);
        assert.ok(encoded.length > 0);
    }
    const pSrc = progs.find(p => p.progressionID === 'GSW-PSR-C_KILL10');
    assert.equal(pSrc.done, true);
    assert.equal(pSrc.events[0].count, 10);
    assert.equal(progs.find(p => p.progressionID === 'PEACE_Level2').done, false);

    // Purchase SkinPack01 for 500 coins (600 -> 100 remaining), then insufficient funds on another / re-purchase is idempotent.
    const buy = progress.purchase(owner, 'SkinPack01', 0);
    assert.equal(buy.code, 0);
    assert.equal(buy.coins, 100);
    assert.equal(progress.inventory(owner).unlocked.has('peace_suit_vip'), true);

    // Check datapoints include career, operators, scoped weapon, and medals.
    const dpMap = Object.fromEntries(progress.datapoints(owner).map(d => [d.Key, d.Value]));
    assert.equal(dpMap.Level_Player, 2);
    assert.equal(dpMap.Exp_Player, 20);
    assert.equal(dpMap.Fire_Career, 80);
    assert.equal(dpMap.Hit_Career, 24);
    assert.equal(dpMap.Headshot_Career, 4);
    assert.equal(dpMap.KillDistance_Career, 13700);
    assert.equal(dpMap.KillStreak_Career, 6);
    assert.equal(dpMap.KdMultiple1000_Career, 10000);
    assert.equal(dpMap.Level_SNIPER, 2);
    assert.equal(dpMap.UsageCount_SNIPER, 1);
    assert.equal(dpMap.UsageTime_SNIPER, 320);
    assert.equal(dpMap['Fire_SNIPER_GSW-PSR-C'], 40);
    assert.equal(dpMap['Hit_SNIPER_GSW-PSR-C'], 16);
    assert.equal(dpMap['Damage_SNIPER_GSW-PSR-C'], 1200);
    assert.equal(dpMap['Kill_SNIPER_GSW-PSR-C'], 10);
    assert.equal(dpMap['Headshot_SNIPER_GSW-PSR-C'], 4);
    assert.equal(dpMap.Medal_headshot, 4);

    const nextMatch = crypto.randomUUID();
    const nextResult = { ...match, medals: { HeadShot: 1, OneShot: 1 } };
    progress.settle(owner, nextMatch, nextResult);
    const reopened = createProgressStore(dir, richRules);
    reopened.settle(owner, nextMatch, nextResult);
    const careerMedals = reopened.datapoints(owner).filter(p => p.Key.startsWith('Medal_'));
    assert.deepEqual(Object.fromEntries(careerMedals.map(p => [p.Key, p.Value])), {
        Medal_headshot: 5, Medal_DoubleKill: 1, Medal_OneShot: 1,
    });
});

test('legacy match row compatibility reconciles operator kills, cm distance, best KD, and weapon Fire key', t => {
    const dir = setup(t);
    const rules = normalizeRules({
        schemaVersion: 1,
        buildId: 14530908,
        source: 'native-datatable',
        nativeAccountExp: { 1: 1125, 2: 1625, 3: 3900 },
        nativeOperatorExp: {
            PEACE: { firstLevel: 1, maxLevel: 4, nativeExp: [840, 1260, 1260, 1890] },
            SNIPER: { firstLevel: 1, maxLevel: 4, nativeExp: [840, 1260, 1260, 1890] },
        },
        unlocks: [],
    });
    const store = createProgressStore(dir, () => rules);
    const legacyDir = path.join(dir, '.pve-progress', owner);
    fs.mkdirSync(legacyDir, { recursive: true });
    fs.writeFileSync(path.join(legacyDir, '1.json'), JSON.stringify({
        version: 1,
        player: owner,
        matchId: crypto.randomUUID(),
        endedAt: Date.now() - 10000,
        score: 5720,
        xp: 6295,
        kills: 36,
        deaths: 10,
        assists: 8,
        outcome: 'won',
        headshots: 7,
        maxKillDistance: 99,
        maxKillStreak: 2,
        operators: {
            PEACE: { xp: 3378, score: 3070, kills: 19, deaths: 6, maxKillStreak: 3 },
            SNIPER: { xp: 2916, score: 2650, kills: 5, deaths: 4, maxKillStreak: 2 },
        },
        weapons: {
            'PEACE_RU-AKM': { kills: 19, headshots: 2 },
            'SNIPER_GSW-PSR': { kills: 16, headshots: 5, killsAt50m: 7 },
            'SNIPER_GSW-CDP': { kills: 1, headshots: 0 },
        },
    }) + '\n');

    // Add a second match with lower K/D (2/4 = 0.5) to verify KdMultiple1000_Career keeps single-match max (3600).
    store.settle(owner, crypto.randomUUID(), {
        score: 300, xp: 100, kills: 2, deaths: 4, assists: 0, outcome: 'lost',
        operators: { PEACE: { xp: 100, score: 300, kills: 2, deaths: 4, usageTime: 90 } },
    });

    const dp = Object.fromEntries(store.datapoints(owner).map(d => [d.Key, d.Value]));
    assert.equal(dp.Level_Player, 3);
    assert.equal(dp.Level_PEACE, 4);
    assert.equal(dp.Level_SNIPER, 3);
    assert.equal(dp.Kill_SNIPER, 17);
    assert.equal(dp.Kill_PEACE, 21);
    assert.equal(dp.UsageTime_PEACE, 90);
    assert.equal(dp.UsageCount_SNIPER, 1);
    assert.equal(dp.KillDistance_Career, 9900);
    assert.equal(dp.KillStreak_Career, 3);
    assert.equal(dp.KillInOneLife_Career, 3);
    assert.equal(dp.KdMultiple1000_Career, 3600);
    assert.equal(dp['Fire_PEACE_RU-AKM'], 0);
    assert.equal(dp['Kill_PEACE_RU-AKM'], 19);
    assert.equal(dp['Fire_SNIPER_GSW-PSR'], 0);
    assert.equal(dp['Kill_SNIPER_GSW-PSR'], 16);
});

test('room requires the signed live local owner, dedicated bearer and an authenticated match member', t => {
    const dir = setup(t);
    const progress = createProgressStore(dir, fixtureRules);
    const room = crypto.randomUUID(), run = crypto.randomUUID(), connectionId = crypto.randomUUID();
    const signer = crypto.randomBytes(32), secret = crypto.randomBytes(32);
    const verifier = crypto.createHash('sha256').update(secret).digest('hex');
    const signature = crypto.createHmac('sha256', signer)
        .update(['brt-local-room-v1', run, room, owner, verifier].join('\n')).digest('hex');
    const external = crypto.randomBytes(32).toString('hex');
    let route, live = true;
    const register = installRoomSpawn({ post(_path, handler) { route = handler; } }, null, null,
        JSON.stringify({ external }), signer.toString('hex'), progress);
    assert.equal(register(room, owner, { owner, verifier, signature }, run, () => live), true);
    const secretHex = secret.toString('hex');
    function post(op, body, key = secretHex, id = 'pve-' + room, ip = '127.0.0.1') {
        const result = { status: 200 };
        const res = {
            set() {}, status(status) { result.status = status; return res; },
            json(value) { result.body = value; }, end() {},
        };
        route({ headers: { authorization: 'Bearer ' + key }, socket: { remoteAddress: ip }, params: { room: id, op }, body }, res);
        return result;
    }
    const submit = { ...match, authenticatedSteamId: owner, connectionId };
    assert.equal(post('match-result', submit).status, 403);
    assert.equal(post('admit', { authenticatedSteamId: owner, connectionId }).status, 204);
    assert.equal(post('match-result', { ...submit, authenticatedSteamId: guest }).status, 403);
    assert.equal(post('match-result', submit, external).status, 403);
    assert.equal(post('match-result', submit, external, 'external').status, 403);
    assert.equal(post('match-result', submit, secretHex, 'pve-' + room, '192.0.2.1').status, 403);
    assert.equal(post('match-result', { ...submit, xp: -1 }).status, 400);
    assert.equal(post('match-result', { ...submit, totalXp: 123456 }).status, 400);
    assert.equal(post('match-result', submit).body.level, 2);
    assert.equal(post('match-result', submit).body.totalXp, 105);
    const legacy = {player:owner, kills:match.kills, deaths:match.deaths, outcome:'win'};
    assert.equal(post('career-settle', legacy).status, 409);
    assert.equal(progress.snapshot(owner).completed, 1);
    assert.equal(post('match-result', { ...submit, xp: 106 }).status, 409);
    live = false;
    assert.equal(post('match-result', submit).status, 403);
    assert.equal(progress.snapshot(guest).completed, 0);
});

test('a shared room cannot submit local progress even with a proven owner connection', t => {
    const progress = createProgressStore(setup(t), fixtureRules);
    const room = 'pve-' + crypto.randomUUID(), key = crypto.randomBytes(32).toString('hex');
    const connectionId = crypto.randomUUID();
    let route;
    const register = installRoomSpawn({ post(path, handler) {
        if (path.endsWith('/spawn/:op')) route = handler;
    } }, null, null, JSON.stringify({ [room]: key }), undefined, progress);
    register.reserveStatic(room);
    register.startStatic(room, owner, [owner], 'local', new AbortController().signal);
    function post(op, body) {
        let status = 200;
        const res = { set() {}, status(code) { status = code; return res; }, json() {}, end() {} };
        route({ headers:{ authorization:'Bearer ' + key }, socket:{ remoteAddress:'127.0.0.1' },
            params:{ room, op }, body }, res);
        return status;
    }
    const identity = { authenticatedSteamId: owner, connectionId };
    assert.equal(post('challenge', identity), 200);
    assert.equal(register.prove(owner, room, connectionId), true);
    assert.equal(post('admit', identity), 204);
    assert.equal(post('match-result', { ...identity, ...match }), 403);
    assert.equal(progress.snapshot(owner).completed, 0);
});

test('native readback uses only an authenticated local Steam account', () => {
    const address = { localAddress: '127.0.0.1', remoteAddress: '::ffff:127.0.0.1' };
    const socket = { ...address, playerId: owner, joinAuthenticated: true };
    assert.equal(progressOwner(socket), owner);
    assert.equal(progressOwner({ ...socket, joinAuthenticated: false }), null);
    assert.equal(progressOwner({ ...socket, remoteAddress: '192.0.2.1' }), null);
    assert.equal(progressOwner({ ...socket, playerId: 'ordinary-fixture' }), null);
});

test('a recent finish survives a missing socket and is replayed only to its owner', t => {
    const dir = setup(t), id = crypto.randomUUID();
    const initial = createProgressStore(dir, fixtureRules);
    initial.settle(owner, id, { ...match, modeName: 'Rush_PVE_Normal', mapName: 'Warehouse',
        teams: [{ id: '0', score: 1, result: 'Win', players: [
            { userId: owner, nickName: '边境🚀', score: 242, kills: 3, assists: 1, deaths: 2 },
        ] }],
    }, { push: true });

    const reopened = createProgressStore(dir, fixtureRules);
    const player = { localAddress: '127.0.0.1', remoteAddress: '::ffff:127.0.0.1', playerId: owner };
    const other = { ...player, playerId: guest, joinAuthenticated: true };
    const calls = [];
    reopened.attachSocket(player, (name, body) => calls.push({ name, body }));
    reopened.attachSocket(other, () => assert.fail('another account received the settlement'));
    assert.equal(reopened.replaySettlement(player), false);
    assert.equal(reopened.replaySettlement(other), false);
    player.joinAuthenticated = true;
    assert.equal(reopened.replaySettlement(player), true);
    assert.equal(reopened.replaySettlement(player), false);
    assert.deepEqual(calls.map(c => c.name), ['UpdateCurrencyServerCall', 'GameEndSettlementServerCall']);
    const result = calls.at(-1).body.resultSettlement;
    assert.equal(result.id, id);
    assert.match(result.teamData[0].playerData[0], /NickName:边境🚀,Score:242/);
    assert.equal(reopened.snapshot(owner).totalXp, 105);

    const later = { ...player };
    const detach = reopened.attachSocket(later, () => assert.fail('old settlement was replayed'));
    assert.equal(reopened.replaySettlement(later, Date.now() + 180000), false);
    detach();

    reopened.settle(owner, crypto.randomUUID(), match, { push: true });
    assert.equal(reopened.replaySettlement(player), true, 'returning to the lobby can refresh an already pushed result');
    assert.equal(reopened.replaySettlement(player), false);
    assert.equal(reopened.snapshot(owner).completed, 2);
});

test('native login admits match settlement before optional preorder and filters locked weapons', t => {
    const progress = createProgressStore(setup(t), richRules);
    const room = crypto.randomUUID(), run = crypto.randomUUID(), connectionId = crypto.randomUUID();
    const signer = crypto.randomBytes(32), key = crypto.randomBytes(32);
    const verifier = crypto.createHash('sha256').update(key).digest('hex');
    const signature = crypto.createHmac('sha256', signer).update(['brt-local-room-v1', run, room, owner, verifier].join('\n')).digest('hex');
    const starter = 'PEACE_GSW-AR', locked = 'PEACE_RU-AKM';
    const store = {
        load: () => ({ playerId: owner, roles: {} }),
        getNormalizedRoleData: () => ({ primaryWeapon: starter, secondaryWeapon: 'None', leftPylon: 'None',
            rightPylon: 'None', meleeWeapon: 'None', mobilityModule: 'None' }),
        getRoleDefinition: () => ({ role: { podScope: [], mobilityScope: [], meleeWeaponScope: [], weaponScope: [starter, locked] } }),
        toFlatItemId: (id, fallback) => id ?? fallback,
        getRoleArchive: () => [{ PrimaryWeapon: starter }], getSavedRoleKey: () => null,
        getNativeRoleWeaponConfig: () => ({}),
    };
    let route;
    const register = installRoomSpawn({ post(_path, handler) { route = handler; } }, () => store, null,
        undefined, signer.toString('hex'), progress);
    assert.ok(register(room, owner, { owner, verifier, signature }, run, () => true));

    const post = (op, body) => {
        const result = { status: 200 };
        const res = { set() {}, status(status) { result.status = status; return this; },
            json(value) { result.body = value; }, end() {} };
        route({ headers: { authorization: 'Bearer ' + key.toString('hex') }, socket: { remoteAddress: '127.0.0.1' },
            params: { room: 'pve-' + room, op }, body }, res);
        return result;
    };
    const socket = { playerId: owner, joinAuthenticated: true, localAddress: '127.0.0.1', remoteAddress: '127.0.0.1' };
    const protobuf = { parse: () => ({ root: { lookupType: name => name === 'MatchCatalogRequest'
        ? { decode: () => ({ userId: owner }) }
        : { encode: payload => ({ finish: () => Buffer.from(JSON.stringify(payload)) }) },
    } }) };
    const equipment = () => JSON.parse(register.matchCatalog(socket, Buffer.from([1]), protobuf)).equipment[0].weapons;
    assert.deepEqual(equipment(), [starter]);
    const identity = { connectionId, authenticatedSteamId: owner };
    assert.equal(post('session-menu', { ...identity, previousConnectionId: null }).status, 200);
    const body = { ...match, ...identity, operators: { PEACE: { xp: 105, score: 242, kills: 3, deaths: 2 } } };
    assert.equal(post('match-result', { ...body, connectionId:crypto.randomUUID() }).status, 403);
    assert.equal(post('match-result', body).body.level, 2);
    assert.equal(post('match-result', body).body.totalXp, 105);
    assert.deepEqual(equipment(), [starter, locked]);
});

const retailPath = process.env.BRT_TEST_RETAIL_RULES;
test('retail rules integration unlocks real account, operator, and weapon items', { skip: !retailPath }, t => {
    const dir = setup(t);
    const rules = normalizeRules(JSON.parse(fs.readFileSync(retailPath, 'utf8')));
    const store = createProgressStore(dir, () => rules);
    const fakeLoadoutStore = {
        load: () => ({ roles: {} }),
        getRoleArchive: () => ({}),
        getSavedRoleKey: () => null,
        getNativeRoleWeaponConfig: () => ({}),
    };
    const visibleBefore = store.assets(owner, fakeLoadoutStore);
    assert.equal(visibleBefore('FIXER_GSW-SG'), false);
    assert.equal(visibleBefore('ABGNSFW01'), false);

    store.settle(owner, crypto.randomUUID(), {
        score: 5000, xp: 7000, kills: 30, deaths: 1, assists: 2, outcome: 'won',
        operators: { FIXER: { xp: 40000, score: 5000, kills: 30, deaths: 1 } },
        weapons: { 'FIXER_GSW-AR': { kills: 30, headshots: 5 } },
    });
    const inv = store.inventory(owner);
    assert.ok(inv.coins >= 600);
    const visibleAfter = store.assets(owner, fakeLoadoutStore);
    assert.equal(visibleAfter('ABGNSFW01'), true);
    assert.equal(visibleAfter('FIXER_GSW-SG'), true);
    const progs = store.progressions(owner);
    assert.ok(progs.some(p => p.progressionID === 'GSW-AR_KILL20' && p.done));
    assert.equal(visibleAfter('GSW-AR_SGT-REFLEX-3X'), false);
    const secondMatch = crypto.randomUUID();
    store.settle(owner, secondMatch, {
        ...match, weapons: { 'PEACE_GSW-AR': { kills: 30, headshots: 25, killsAt50m: 10 },
            'SNIPER_GSW-PSR': { kills: 140, ironSightKills: 30 } },
    });
    const visibleChallenge = store.assets(owner, fakeLoadoutStore);
    assert.equal(visibleChallenge('GSW-AR_SGT-REFLEX-3X'), true);
    assert.equal(visibleChallenge('GSW-AR_BRL-AR-LL'), true);
    assert.equal(visibleChallenge('GSW-PSR_SGT-REDDOT-L'), true);

    const { oldItem, newItem } = store.settlementPreview(owner, secondMatch).call.missionSettlement[0].progressions;
    const headshotChallenge = 'GSW-AR_CHG02';
    for (const [items, count, done] of [[oldItem, 5, false], [newItem, 30, true]]) {
        const saved = items.find(p => p.progressionID === headshotChallenge);
        assert.equal(saved.done, done);
        assert.deepEqual(saved.events, [{ eventId: 'AR-HeadShot', count }]);
        assert.equal(items.some(p => p.progressionID === 'GSW-AR_KILL20'), false);
    }
    const partial = newItem.find(p => p.progressionID === 'GSW-AR_KILL65');
    assert.equal(partial.done, false);
    assert.deepEqual(partial.events, [{ eventId: 'AR-Kill', count: 60 }]);
});

test('selectQueryAssets and chunkUnlockAssets stay under the retail 1 MiB TCP frame limit', () => {
    const catalog = new Map([
        ['GSW-PSR_MZL-FLASHHIDER', 'EPBItemType::WeaponPart'],
        ['SNIPER_GSW-PSR', 'EPBItemType::Weapon'],
        ['PEACE_ORIGINAL', 'EPBItemType::SpaceSuit'],
        ['GSW-PSR_Muzzle_PTMicro', 'EPBItemType::WeaponSlotPainting'],
        ['GSW-PSR_Muzzle_PTOriginal', 'EPBItemType::WeaponSlotPainting'],
        ['GSW-AR-HC_Muzzle_PTMicro', 'EPBItemType::WeaponSlotPainting'],
        ['PEACE_GSW-AR-HC', 'EPBItemType::Weapon'],
    ]);
    for (let i = 0; i < 18000; i++) {
        catalog.set(`GSW-AR-HC_Part${i}_PTMicro`, 'EPBItemType::WeaponSlotPainting');
        catalog.set(`GSW-AR_Part${i}_PTMicro`, 'EPBItemType::WeaponSlotPainting');
    }
    const selected = selectQueryAssets(catalog, () => true);
    const set = new Set(selected);
    assert.ok(set.has('GSW-PSR_MZL-FLASHHIDER'));
    assert.ok(set.has('SNIPER_GSW-PSR'));
    assert.ok(set.has('PEACE_ORIGINAL'));
    assert.ok(set.has('GSW-PSR_Muzzle_PTOriginal'));
    assert.ok(set.has('PEACE_GSW-AR-HC'));
    assert.equal(set.has('GSW-AR-HC_Muzzle_PTMicro'), false);

    // Ensure _PTOriginal slot paints come before other slot paints.
    assert.ok(selected.indexOf('GSW-PSR_Muzzle_PTOriginal') < selected.indexOf('GSW-PSR_Muzzle_PTMicro'));

    if (protobuf) {
        const assetsProto = createAssetsProtocol(protobuf);
        const full = assetsProto.encodeCatalog(catalog, () => true);
        assert.ok(full.bytes.length <= MAX_ASSETS_RESPONSE_BYTES);
        assert.ok(full.bytes.length < MAX_RETAIL_TCP_FRAME_BYTES);
        const capped = assetsProto.encodeCatalog(catalog, () => true, 1200);
        assert.ok(capped.bytes.length <= 1200);
        assert.ok(capped.items.includes('GSW-PSR_MZL-FLASHHIDER'));
    }

    const ids = Array.from({ length: 120 }, (_, i) => `GSW-AR_PART_${String(i).padStart(4, '0')}_PTOriginal`);
    const chunks = chunkUnlockAssets(ids, 512);
    assert.ok(chunks.length > 1);
    for (const chunk of chunks) {
        assert.ok(Buffer.byteLength(JSON.stringify({ items: chunk }), 'utf8') <= 512);
    }
    assert.deepEqual(chunks.flat(), ids);
});

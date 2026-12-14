'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const { setTimeout: delay } = require('node:timers/promises');
const { normalizeRules } = require('./progression-rules.cjs');

const uuid = /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/;
const maxInt = 0x7fffffff;
const MAX_ENTRY_BYTES = 65536;
const REPLAY_WINDOW_MS = 2 * 60 * 1000;
const MAX_RETAIL_TCP_FRAME_BYTES = 0x100000;
const MAX_ASSETS_RESPONSE_BYTES = 900 * 1024;
const MAX_UNLOCK_CALL_JSON_BYTES = 256 * 1024;
const numericFields = ['score', 'xp', 'kills', 'deaths', 'assists'];
const optionalNumericFields = ['headshots', 'maxKillDistance', 'maxKillDistanceCm', 'maxKillStreak', 'shotsFired', 'shotsHit'];
const outcomes = new Set(['won', 'lost', 'draw']);
const teamResults = new Set(['Win', 'Lose', 'Draw', '']);
const operators = ['PEACE', 'PROBE', 'FIXER', 'SNIPER', 'FORT', 'SPIKE'];
const operatorSet = new Set(operators);
const weaponMetrics = new Map([
    ['weapon-kills', 'kills'], ['weapon-headshots', 'headshots'],
    ['weapon-distance-kills', 'killsAt50m'], ['weapon-iron-sight-kills', 'ironSightKills'],
]);
const weaponExtraFields = ['fires', 'hits', 'damage'];
const allowedWeaponFields = new Set([...weaponMetrics.values(), ...weaponExtraFields]);
const supportedConditions = new Set(['account-level', 'operator-level', ...weaponMetrics.keys()]);

const isCount = n => Number.isInteger(n) && n >= 0 && n <= maxInt;
const add = (a, b) => Math.min(a + b, maxInt);
const itemKey = id => id.toLowerCase();
const nativeId = id => typeof id === 'string' && /^[A-Za-z0-9_.-]{1,160}$/.test(id);
const safeLabel = (v, limit = 64) => typeof v === 'string' && /^[A-Za-z0-9_ .-]{1,64}$/.test(v) && v.length <= limit;
const isPlainObject = v => v !== null && typeof v === 'object' && !Array.isArray(v);
const sanitizeNick = nick => Array.from(nick.replace(/[,:\x00-\x20\x7f\u2028\u2029]+/g, ' ').trim())
    .slice(0, 64).join('') || 'Player';

function isSteamAccount(id) {
    if (typeof id !== 'string' || !/^76561\d{12}$/.test(id)) return false;
    const number = BigInt(id);
    return number > 76561197960265728n && number <= 76561202255233023n;
}

function bad(status, code) {
    const error = new Error(code);
    error.status = status;
    return error;
}

function isLoopback(ip) {
    return ip === '127.0.0.1' || ip === '::1' || ip === '::ffff:127.0.0.1';
}

function progressOwner(socket) {
    return socket?.joinAuthenticated === true && isSteamAccount(socket.playerId) &&
        isLoopback(socket.remoteAddress) && isLoopback(socket.localAddress) ? socket.playerId : null;
}

function normalizeOperatorsInput(raw) {
    if (raw === undefined) return undefined;
    if (!isPlainObject(raw)) throw bad(400, 'invalid-match-operators');
    const keys = Object.keys(raw);
    if (keys.length > operators.length) throw bad(400, 'invalid-match-operators');
    const out = {};
    for (const key of keys) {
        const op = key.toUpperCase();
        if (!operatorSet.has(op) || Object.hasOwn(out, op)) throw bad(400, 'invalid-match-operators');
        const value = raw[key];
        if (isCount(value)) {
            out[op] = { xp: value, score: 0, kills: 0, deaths: 0, maxKillStreak: 0 };
            continue;
        }
        if (!isPlainObject(value) || !isCount(value.xp)) throw bad(400, 'invalid-match-operators');
        const allowed = new Set(['xp', 'score', 'kills', 'deaths', 'maxKillStreak', 'usageTime']);
        for (const field of Object.keys(value)) {
            if (!allowed.has(field) || !isCount(value[field])) throw bad(400, 'invalid-match-operators');
        }
        out[op] = {
            xp: value.xp,
            score: value.score ?? 0,
            kills: value.kills ?? 0,
            deaths: value.deaths ?? 0,
            maxKillStreak: value.maxKillStreak ?? 0,
        };
        if (value.usageTime) out[op].usageTime = value.usageTime;
    }
    return out;
}

function normalizeWeaponsInput(raw) {
    if (raw === undefined) return undefined;
    if (!isPlainObject(raw)) throw bad(400, 'invalid-match-weapons');
    const keys = Object.keys(raw);
    if (keys.length > 128) throw bad(400, 'invalid-match-weapons');
    const out = {};
    for (const key of keys) {
        if (!nativeId(key)) throw bad(400, 'invalid-match-weapons');
        const value = raw[key];
        if (isCount(value)) {
            out[key] = { kills: value, headshots: 0 };
            continue;
        }
        if (!isPlainObject(value) || !isCount(value.kills)) throw bad(400, 'invalid-match-weapons');
        for (const field of Object.keys(value)) {
            if (!allowedWeaponFields.has(field) || !isCount(value[field]))
                throw bad(400, 'invalid-match-weapons');
        }
        out[key] = { kills: value.kills, headshots: value.headshots ?? 0 };
        for (const field of ['killsAt50m', 'ironSightKills', ...weaponExtraFields]) {
            if (value[field]) out[key][field] = value[field];
        }
    }
    return out;
}

function normalizeMedalsInput(raw) {
    if (raw === undefined) return undefined;
    if (!isPlainObject(raw)) throw bad(400, 'invalid-match-medals');
    const keys = Object.keys(raw);
    if (keys.length > 128) throw bad(400, 'invalid-match-medals');
    const out = {};
    for (const key of keys) {
        const count = raw[key];
        if (!nativeId(key) || !isCount(count) || count < 1) throw bad(400, 'invalid-match-medals');
        out[key] = count;
    }
    return out;
}

function normalizeTeamsInput(raw) {
    if (raw === undefined) return undefined;
    if (!Array.isArray(raw) || raw.length === 0 || raw.length > 4) throw bad(400, 'invalid-match-teams');
    return raw.map(team => {
        if (!isPlainObject(team) || typeof team.id !== 'string' || !/^[A-Za-z0-9_-]{1,16}$/.test(team.id) ||
            !isCount(team.score) || !teamResults.has(team.result) ||
            !Array.isArray(team.players) || team.players.length > 32) {
            throw bad(400, 'invalid-match-teams');
        }
        const players = team.players.map(p => {
            if (!isPlainObject(p) || !nativeId(p.userId) || typeof p.nickName !== 'string' ||
                p.nickName.length > 128 || !isCount(p.score) || !isCount(p.kills) ||
                !isCount(p.assists) || !isCount(p.deaths)) {
                throw bad(400, 'invalid-match-teams');
            }
            return {
                userId: p.userId,
                nickName: sanitizeNick(p.nickName),
                score: p.score,
                kills: p.kills,
                assists: p.assists,
                deaths: p.deaths,
            };
        });
        return { id: team.id, score: team.score, result: team.result, players };
    });
}

function trustedCounts(body) {
    if (!isPlainObject(body)) throw bad(400, 'invalid-match-result');
    if (!numericFields.every(field => isCount(body[field]))) throw bad(400, 'invalid-match-result');
    if (body.outcome !== undefined && !outcomes.has(body.outcome)) throw bad(400, 'invalid-match-outcome');
    for (const field of optionalNumericFields) {
        if (body[field] !== undefined && !isCount(body[field])) throw bad(400, 'invalid-match-result');
    }
    if (body.mapName !== undefined && !safeLabel(body.mapName)) throw bad(400, 'invalid-match-metadata');
    if (body.modeName !== undefined && !safeLabel(body.modeName)) throw bad(400, 'invalid-match-metadata');
    const normOperators = normalizeOperatorsInput(body.operators);
    const normWeapons = normalizeWeaponsInput(body.weapons);
    const normMedals = normalizeMedalsInput(body.medals);
    const normTeams = normalizeTeamsInput(body.teams);
    return {
        ...Object.fromEntries(numericFields.map(field => [field, body[field]])),
        ...(body.outcome === undefined ? {} : { outcome: body.outcome }),
        ...(body.headshots === undefined ? {} : { headshots: body.headshots }),
        ...(body.maxKillDistance === undefined ? {} : { maxKillDistance: body.maxKillDistance }),
        ...(body.maxKillDistanceCm === undefined ? {} : { maxKillDistanceCm: body.maxKillDistanceCm }),
        ...(body.maxKillStreak === undefined ? {} : { maxKillStreak: body.maxKillStreak }),
        ...(body.shotsFired === undefined ? {} : { shotsFired: body.shotsFired }),
        ...(body.shotsHit === undefined ? {} : { shotsHit: body.shotsHit }),
        ...(body.mapName === undefined ? {} : { mapName: body.mapName }),
        ...(body.modeName === undefined ? {} : { modeName: body.modeName }),
        ...(normOperators === undefined ? {} : { operators: normOperators }),
        ...(normWeapons === undefined ? {} : { weapons: normWeapons }),
        ...(normMedals === undefined ? {} : { medals: normMedals }),
        ...(normTeams === undefined ? {} : { teams: normTeams }),
    };
}

function stableEqual(a, b) {
    if (a === b) return true;
    if (typeof a !== typeof b || a === null || b === null) return false;
    if (Array.isArray(a)) {
        return Array.isArray(b) && a.length === b.length && a.every((v, i) => stableEqual(v, b[i]));
    }
    if (typeof a === 'object') {
        const ka = Object.keys(a).sort(), kb = Object.keys(b).sort();
        return ka.length === kb.length && ka.every((k, i) => k === kb[i] && stableEqual(a[k], b[k]));
    }
    return false;
}

function sameMatchPayload(savedRow, counts) {
    for (const k of numericFields) if (savedRow[k] !== counts[k]) return false;
    for (const k of ['outcome', ...optionalNumericFields, 'mapName', 'modeName']) {
        if ((savedRow[k] ?? undefined) !== (counts[k] ?? undefined)) return false;
    }
    for (const k of ['operators', 'weapons', 'medals', 'teams']) {
        if (!stableEqual(savedRow[k], counts[k])) return false;
    }
    return true;
}

function splitWeaponScope(id) {
    const underscore = id.indexOf('_');
    if (underscore > 0) {
        const prefix = id.slice(0, underscore).toUpperCase();
        if (operatorSet.has(prefix)) {
            return { operator: prefix, baseId: id.slice(underscore + 1), scopedId: prefix + '_' + id.slice(underscore + 1) };
        }
    }
    return { operator: null, baseId: id, scopedId: null };
}

function regularDirectory(dir) {
    const entry = fs.lstatSync(dir, { throwIfNoEntry: false });
    if (!entry) return false;
    if (!entry.isDirectory() || entry.isSymbolicLink()) throw Error('Invalid progression directory');
    return true;
}

function loadEntry(file) {
    const info = fs.lstatSync(file, { throwIfNoEntry: false });
    if (!info) return null;
    if (!info.isFile() || info.isSymbolicLink() || info.size > MAX_ENTRY_BYTES) throw Error('Invalid progression entry');
    return JSON.parse(fs.readFileSync(file, 'utf8'));
}

// Install one immutable entry at a time. A concurrent writer can claim the
// same sequence, in which case the loser reads that entry before trying again.
function publish(dir, target, body) {
    const bytes = Buffer.from(JSON.stringify(body) + '\n', 'utf8');
    if (bytes.length > MAX_ENTRY_BYTES) throw bad(400, 'oversize-progression-entry');
    const staged = path.join(dir, '.' + randomUUID() + '.tmp');
    const fd = fs.openSync(staged, 'wx', 0o600);
    try {
        try {
            fs.writeFileSync(fd, bytes);
            fs.fsyncSync(fd);
        } finally {
            fs.closeSync(fd);
        }
        try {
            fs.linkSync(staged, target);
            return true;
        } catch (error) {
            if (error.code === 'EEXIST') return false;
            throw error;
        }
    } finally {
        fs.unlinkSync(staged);
    }
}

function validCurve(curve) {
    return curve && isCount(curve.firstLevel) && Array.isArray(curve.levelCosts) && curve.levelCosts.length <= 10000 &&
        curve.levelCosts.every(cost => isCount(cost) && cost > 0);
}

function operatorCurve(data, role) {
    const map = data?.operators;
    if (!map) return undefined;
    if (Object.hasOwn(map, role)) return map[role];
    const target = role.toLowerCase();
    for (const [k, v] of Object.entries(map)) {
        if (k.toLowerCase() === target) return v;
    }
    return undefined;
}

function readRules(file) {
    if (!file) return () => null;
    let cached, modifiedAt = -1;
    return () => {
        try {
            const stat = fs.lstatSync(file);
            if (!stat.isFile() || stat.isSymbolicLink() || stat.size > 16 * 1024 * 1024) return null;
            if (stat.mtimeMs !== modifiedAt) {
                const rules = JSON.parse(fs.readFileSync(file, 'utf8'));
                if (rules.schemaVersion !== 1 || rules.buildId !== 14530908) return null;
                cached = normalizeRules(rules);
                modifiedAt = stat.mtimeMs;
            }
            return cached;
        } catch {
            return cached || null;
        }
    };
}

function cloneMetrics(state) {
    const opStats = {};
    for (const op of operators) opStats[op] = { ...state.operatorStats[op] };
    const scopedWeapons = new Map();
    for (const [k, v] of state.scopedWeapons) scopedWeapons.set(k, { ...v });
    return {
        spentCoins: state.spentCoins,
        soldItems: new Set(state.soldItems),
        score: state.score,
        xp: state.xp,
        kills: state.kills,
        deaths: state.deaths,
        assists: state.assists,
        wins: state.wins,
        losses: state.losses,
        headshots: state.headshots,
        maxKillDistance: state.maxKillDistance,
        maxKillDistanceCm: state.maxKillDistanceCm,
        maxKillStreak: state.maxKillStreak,
        shotsFired: state.shotsFired,
        shotsHit: state.shotsHit,
        bestKd1000: state.bestKd1000,
        operatorStats: opStats,
        baseWeapons: new Map(state.baseWeapons),
        scopedWeapons,
        medals: new Map(state.medals),
    };
}

function emptyState() {
    return {
        sequence: 1,
        matches: new Map(),
        latestMatch: null,
        purchases: new Map(),
        spentCoins: 0,
        soldItems: new Set(),
        score: 0,
        xp: 0,
        kills: 0,
        deaths: 0,
        assists: 0,
        wins: 0,
        losses: 0,
        headshots: 0,
        maxKillDistance: 0,
        maxKillDistanceCm: 0,
        maxKillStreak: 0,
        shotsFired: 0,
        shotsHit: 0,
        bestKd1000: 0,
        operatorStats: Object.fromEntries(operators.map(op => [op, { xp: 0, usageCount: 0, usageTime: 0, score: 0, kills: 0, deaths: 0, maxKillStreak: 0 }])),
        baseWeapons: new Map(),
        scopedWeapons: new Map(),
        medals: new Map(),
    };
}

function applyMatchToState(state, row) {
    for (const field of numericFields) state[field] = add(state[field], row[field]);
    if (row.outcome === 'won') state.wins = add(state.wins, 1);
    if (row.outcome === 'lost') state.losses = add(state.losses, 1);
    if (isCount(row.headshots)) state.headshots = add(state.headshots, row.headshots);
    if (isCount(row.maxKillDistance)) state.maxKillDistance = Math.max(state.maxKillDistance, row.maxKillDistance);
    const rowDistCm = isCount(row.maxKillDistanceCm)
        ? row.maxKillDistanceCm
        : (isCount(row.maxKillDistance) ? Math.min(maxInt, row.maxKillDistance * 100) : 0);
    state.maxKillDistanceCm = Math.max(state.maxKillDistanceCm, rowDistCm);
    if (isCount(row.maxKillStreak)) state.maxKillStreak = Math.max(state.maxKillStreak, row.maxKillStreak);
    const matchKd1000 = row.deaths > 0
        ? Math.min(maxInt, Math.round((row.kills * 1000) / row.deaths))
        : Math.min(maxInt, row.kills * 1000);
    state.bestKd1000 = Math.max(state.bestKd1000, matchKd1000);

    const activeOps = [];
    if (isPlainObject(row.operators)) {
        for (const key of Object.keys(row.operators)) {
            const op = key.toUpperCase();
            if (operatorSet.has(op) && !activeOps.includes(op)) activeOps.push(op);
        }
    }

    const scopedOpKills = {};
    let weaponFiresSum = 0;
    let weaponHitsSum = 0;
    if (isPlainObject(row.weapons)) {
        const defaultOp = activeOps.length === 1 ? activeOps[0] : null;
        for (const [id, entry] of Object.entries(row.weapons)) {
            const kills = isCount(entry) ? entry : entry.kills;
            const headshots = isCount(entry) ? 0 : (entry.headshots ?? 0);
            const fires = isCount(entry) ? 0 : (entry.fires ?? 0);
            const hits = isCount(entry) ? 0 : (entry.hits ?? 0);
            const damage = isCount(entry) ? 0 : (entry.damage ?? 0);
            weaponFiresSum = add(weaponFiresSum, fires);
            weaponHitsSum = add(weaponHitsSum, hits);
            const { operator, baseId, scopedId } = splitWeaponScope(id);
            const baseKey = baseId.toUpperCase();
            const base = state.baseWeapons.get(baseKey) || {};
            state.baseWeapons.set(baseKey, {
                kills: add(base.kills || 0, kills),
                headshots: add(base.headshots || 0, headshots),
                killsAt50m: add(base.killsAt50m || 0, entry?.killsAt50m || 0),
                ironSightKills: add(base.ironSightKills || 0, entry?.ironSightKills || 0),
            });
            const effectiveOp = operator || defaultOp;
            if (effectiveOp) scopedOpKills[effectiveOp] = add(scopedOpKills[effectiveOp] || 0, kills);
            const effectiveScoped = scopedId || (defaultOp ? defaultOp + '_' + baseId : null);
            if (effectiveScoped) {
                const prev = state.scopedWeapons.get(effectiveScoped) || { kills: 0, headshots: 0, fires: 0, hits: 0, damage: 0 };
                state.scopedWeapons.set(effectiveScoped, {
                    kills: add(prev.kills, kills),
                    headshots: add(prev.headshots, headshots),
                    fires: add(prev.fires, fires),
                    hits: add(prev.hits, hits),
                    damage: add(prev.damage, damage),
                });
            }
        }
    }

    const rowFires = isCount(row.shotsFired) ? row.shotsFired : weaponFiresSum;
    const rowHits = isCount(row.shotsHit) ? row.shotsHit : weaponHitsSum;
    state.shotsFired = add(state.shotsFired, Math.max(rowFires, rowHits));
    state.shotsHit = add(state.shotsHit, rowHits);

    const updatedOps = new Set();
    if (isPlainObject(row.operators)) {
        for (const [key, stats] of Object.entries(row.operators)) {
            const op = key.toUpperCase();
            if (!operatorSet.has(op)) continue;
            updatedOps.add(op);
            const target = state.operatorStats[op];
            const opXp = isCount(stats) ? stats : stats.xp;
            const opScore = isCount(stats) ? 0 : (stats.score ?? 0);
            const opKills = isCount(stats) ? 0 : (stats.kills ?? 0);
            const effectiveOpKills = Math.max(opKills, scopedOpKills[op] || 0);
            const opDeaths = isCount(stats) ? 0 : (stats.deaths ?? 0);
            const opStreak = isCount(stats) ? 0 : (stats.maxKillStreak ?? 0);
            const opUsageTime = isCount(stats) ? 0 : (stats.usageTime ?? 0);
            target.xp = add(target.xp, opXp);
            target.score = add(target.score, opScore);
            target.kills = add(target.kills, effectiveOpKills);
            target.deaths = add(target.deaths, opDeaths);
            target.usageTime = add(target.usageTime, opUsageTime);
            target.maxKillStreak = Math.max(target.maxKillStreak, opStreak);
            state.maxKillStreak = Math.max(state.maxKillStreak, opStreak);
            if (opXp > 0 || opScore > 0 || effectiveOpKills > 0 || opDeaths > 0 || opUsageTime > 0) {
                target.usageCount = add(target.usageCount, 1);
            }
        }
    }
    for (const [op, opKills] of Object.entries(scopedOpKills)) {
        if (!updatedOps.has(op) && opKills > 0) {
            state.operatorStats[op].kills = add(state.operatorStats[op].kills, opKills);
        }
    }

    if (isPlainObject(row.medals)) {
        for (const [medalId, count] of Object.entries(row.medals)) {
            // Retail looks up medal IDs as FNames, which compare case-insensitively.
            const key = medalId.toLowerCase();
            const previous = state.medals.get(key);
            state.medals.set(key, { id: previous?.id ?? medalId, count: add(previous?.count ?? 0, count) });
        }
    }
}

function createProgressStore(loadoutDir, rules = readRules(process.env.BRT_PROGRESSION_RULES), offlineLobby = () => false) {
    const root = path.join(loadoutDir, '.pve-progress');
    const caches = new Map();
    const sockets = new Map();
    const exportStarted = () => Boolean(process.env.BRT_PROGRESSION_RULES && fs.existsSync(process.env.BRT_PROGRESSION_RULES));
    const requiresRules = () => Boolean(process.env.BRT_PROGRESSION_RULES && offlineLobby());

    async function waitForRules(socket, timeout = 2500) {
        const deadline = Date.now() + timeout;
        let data = rules();
        while (!data && requiresRules() && !socket.destroyed && Date.now() < deadline) {
            await delay(150);
            data = rules();
        }
        return Boolean(data);
    }

    function attachSocket(socket, sendServerCall) {
        if (!socket || typeof sendServerCall !== 'function') return () => {};
        sockets.set(socket, { sendServerCall, liveMatch: null, replayedMatch: null });
        socket.once?.('close', () => sockets.delete(socket));
        return () => sockets.delete(socket);
    }

    function levelAt(totalXp, curve) {
        if (!validCurve(curve)) return { level: 1, xp: totalXp, totalXp };
        let level = curve.firstLevel, xp = totalXp;
        for (const cost of curve.levelCosts) {
            if (xp < cost) break;
            level++;
            xp -= cost;
        }
        return { level, xp, totalXp };
    }

    function folder(player, create = false) {
        if (!isSteamAccount(player)) throw bad(403, 'progress-account-required');
        const dir = path.join(root, player);
        if (create) {
            fs.mkdirSync(loadoutDir, { recursive: true });
            for (const location of [root, dir]) {
                try { fs.mkdirSync(location); } catch (error) { if (error.code !== 'EEXIST') throw error; }
                regularDirectory(location);
            }
        }
        return regularDirectory(root) && regularDirectory(dir) ? dir : null;
    }

    const nextPath = (dir, state) => path.join(dir, state.sequence + '.json');

    function validateStoredRow(player, row, state) {
        if (row.version !== 1 || row.player !== player || !uuid.test(row.matchId) ||
            state.matches.has(row.matchId) ||
            (row.endedAt !== undefined && (!Number.isSafeInteger(row.endedAt) || row.endedAt <= 0))) {
            throw Error('Invalid progression record');
        }
        try { trustedCounts(row); } catch { throw Error('Invalid progression record'); }
    }

    function read(player, dir) {
        if (!dir) return emptyState();
        let state = caches.get(player);
        if (!state) {
            state = emptyState();
            caches.set(player, state);
        }
        for (let row; (row = loadEntry(nextPath(dir, state))) !== null;) {
            if (row.version === 2 && row.op === 'purchase') {
                if (row.player !== player || !nativeId(row.productId) || state.purchases.has(row.productId) ||
                    !isCount(row.cost) || !Array.isArray(row.items) || !row.items.length || !row.items.every(nativeId))
                    throw Error('Invalid progression purchase');
                state.purchases.set(row.productId, row);
                state.spentCoins = add(state.spentCoins, row.cost);
                for (const item of row.items) state.soldItems.add(itemKey(item));
                state.sequence++;
                continue;
            }
            validateStoredRow(player, row, state);
            const pre = cloneMetrics(state);
            applyMatchToState(state, row);
            const post = cloneMetrics(state);
            const entry = { row, previousXp: pre.xp, totalXp: post.xp, pre, post };
            state.matches.set(row.matchId, entry);
            state.latestMatch = entry;
            state.sequence++;
        }
        return state;
    }

    function snapshot(player) {
        const state = read(player, folder(player));
        const { level, xp, totalXp } = levelAt(state.xp, rules()?.account);
        return {
            level, xp, totalXp, score: state.score, kills: state.kills, deaths: state.deaths,
            assists: state.assists, completed: state.matches.size, wins: state.wins, losses: state.losses,
        };
    }

    function summary(entry) {
        const curve = rules()?.account;
        const previous = levelAt(entry.previousXp, curve), current = levelAt(entry.totalXp, curve);
        return {
            matchId: entry.row.matchId, previousLevel: previous.level, level: current.level,
            previousXp: previous.totalXp, totalXp: current.totalXp, earnedXp: entry.row.xp,
            experienceInLevel: current.xp, previousExperienceInLevel: previous.xp,
            curveAvailable: validCurve(curve) === true, nextLevelXp: curve?.levelCosts?.[current.level - curve.firstLevel] || 0,
        };
    }

    function conditionProgress(metrics, data, condition, accountLevel) {
        if (condition.kind === 'account-level') {
            if (!validCurve(data?.account) || !isCount(condition.level)) return { satisfied: false, count: 0 };
            const count = Math.min(condition.requirement || 0, Math.max(0, accountLevel - data.account.firstLevel));
            return { satisfied: accountLevel >= condition.level, count };
        }
        if (condition.kind === 'operator-level' && typeof condition.subjectId === 'string') {
            const curve = operatorCurve(data, condition.subjectId);
            if (!validCurve(curve) || !isCount(condition.level)) return { satisfied: false, count: 0 };
            const opKey = condition.subjectId.toUpperCase();
            const opLevel = levelAt(metrics.operatorStats[opKey]?.xp || 0, curve).level;
            const count = Math.min(condition.requirement || 0, Math.max(0, opLevel - curve.firstLevel));
            return { satisfied: opLevel >= condition.level, count };
        }
        const field = weaponMetrics.get(condition.kind);
        if (field && typeof condition.subjectId === 'string' && isCount(condition.requirement)) {
            const kills = metrics.baseWeapons.get(condition.subjectId.toUpperCase())?.[field] || 0;
            return { satisfied: kills >= condition.requirement, count: Math.min(condition.requirement, kills) };
        }
        return { satisfied: false, count: 0 };
    }

    function evaluateRules(metrics, data) {
        const rows = new Map((data?.unlocks || []).map(rule => [rule.id, rule]));
        const accountLevel = levelAt(metrics.xp, data?.account).level;
        const eligible = new Map();

        function isSupported(row) {
            return Array.isArray(row?.conditions) && row.conditions.length > 0 &&
                row.conditions.every(c => supportedConditions.has(c.kind));
        }

        function checkRowLogic(row) {
            if (!isSupported(row)) return false;
            const check = c => conditionProgress(metrics, data, c, accountLevel).satisfied;
            if (row.logic === 'none') return row.conditions.length === 1 && check(row.conditions[0]);
            if (row.logic === 'and') return row.conditions.every(check);
            if (row.logic === 'or') return row.conditions.some(check);
            return false;
        }

        function reached(id) {
            if (eligible.has(id)) return eligible.get(id);
            eligible.set(id, false);
            const row = rows.get(id);
            if (!row || !checkRowLogic(row)) return false;
            const complete = (row.prerequisites || []).every(reached);
            eligible.set(id, complete);
            return complete;
        }

        for (const row of rows.values()) reached(row.id);
        return { rows, accountLevel, reached, isSupported };
    }

    function earned(state, data) {
        const unlocked = new Set(state.soldItems), unlockedRaw = new Map(), controlled = new Set();
        const { rows, reached, isSupported } = evaluateRules(state, data);
        let coins = 0;
        for (const row of rows.values()) {
            const complete = reached(row.id);
            const supported = isSupported(row);
            for (const reward of row.rewards || []) {
                if (!nativeId(reward.itemId) || !isCount(reward.amount) || reward.amount < 1) continue;
                const id = itemKey(reward.itemId);
                if (id === 'spacecoin') {
                    if (complete) coins = add(coins, reward.amount);
                } else if (id !== 'boundarycoin' && supported) {
                    controlled.add(id);
                    if (complete) {
                        unlocked.add(id);
                        if (!unlockedRaw.has(id)) unlockedRaw.set(id, reward.itemId);
                    }
                }
            }
        }
        const products = armoryProducts(data);
        for (const product of products.values()) for (const item of product.items) controlled.add(itemKey(item));
        return {
            controlled, unlocked, unlockedRaw, products,
            totalRewardCoins: coins, coins: Math.max(0, coins - state.spentCoins),
        };
    }

    function buildProgressions(metrics, data) {
        const { rows, accountLevel, reached, isSupported } = evaluateRules(metrics, data);
        const list = [];
        for (const row of rows.values()) {
            if (!isSupported(row)) continue;
            const done = reached(row.id);
            const events = row.conditions.map(c => ({
                eventId: c.eventId || '',
                count: conditionProgress(metrics, data, c, accountLevel).count,
            }));
            list.push({
                progressionID: row.id,
                questID: row.questId || '',
                events,
                done,
                completionTime: done ? 1 : 0,
            });
        }
        return list;
    }

    function progressions(player) {
        const state = read(player, folder(player));
        return buildProgressions(state, rules());
    }

    function buildSettlement(player, entry, data) {
        const preEarned = earned(entry.pre, data);
        const postEarned = earned(entry.post, data);
        const newlyUnlocked = [];
        for (const [k, rawId] of postEarned.unlockedRaw) {
            if (!preEarned.unlocked.has(k)) newlyUnlocked.push(rawId);
        }

        const preProgMap = new Map(buildProgressions(entry.pre, data).map(p => [p.progressionID, p]));
        const oldItems = [], newItems = [];
        for (const nextItem of buildProgressions(entry.post, data)) {
            const prevItem = preProgMap.get(nextItem.progressionID);
            if (prevItem?.done && nextItem.done) continue;
            const changed = !prevItem || prevItem.done !== nextItem.done ||
                nextItem.events.some((ev, i) => (prevItem.events[i]?.count ?? 0) !== ev.count);
            if (changed) {
                oldItems.push(prevItem || {
                    progressionID: nextItem.progressionID,
                    questID: nextItem.questID,
                    events: nextItem.events.map(ev => ({ eventId: ev.eventId, count: 0 })),
                    done: false,
                    completionTime: 0,
                });
                newItems.push(nextItem);
            }
        }

        const acctCurve = data?.account;
        const preAcct = levelAt(entry.pre.xp, acctCurve);
        const postAcct = levelAt(entry.post.xp, acctCurve);
        const expSettlement = [{
            originId: 'Exp_Player',
            level: { pre: preAcct.level, post: postAcct.level },
            exp: { pre: preAcct.xp, post: postAcct.xp },
        }];
        for (const op of Object.keys(entry.row.operators || {})) {
            const curve = operatorCurve(data, op);
            const preOp = levelAt(entry.pre.operatorStats[op]?.xp || 0, curve);
            const postOp = levelAt(entry.post.operatorStats[op]?.xp || 0, curve);
            expSettlement.push({
                originId: 'Exp_' + op,
                level: { pre: preOp.level, post: postOp.level },
                exp: { pre: preOp.xp, post: postOp.xp },
            });
        }

        const rowResult = { won: 'Win', lost: 'Lose', draw: 'Draw' }[entry.row.outcome] || '';
        const teamData = Array.isArray(entry.row.teams) && entry.row.teams.length
            ? entry.row.teams.map(t => ({
                id: t.id,
                score: t.score,
                result: t.result,
                playerData: t.players.map(p =>
                    `UserID:${p.userId},NickName:${sanitizeNick(p.nickName)},Score:${p.score},Kill:${p.kills},Assist:${p.assists},Death:${p.deaths}`),
            }))
            : [{
                id: '0',
                score: entry.row.score,
                result: rowResult,
                playerData: [
                    `UserID:${player},NickName:Player,Score:${entry.row.score},Kill:${entry.row.kills},Assist:${entry.row.assists},Death:${entry.row.deaths}`,
                ],
            }];

        const medalSettlement = Object.entries(entry.row.medals || {})
            .map(([id, count]) => `${id}:${count}`)
            .join(',');

        const spaceCoin = Math.max(0, postEarned.totalRewardCoins - preEarned.totalRewardCoins);
        return {
            newlyUnlocked,
            totalCoins: postEarned.coins,
            spaceCoin,
            call: {
                // The retail parser reads two sibling arrays from the progressions object.
                missionSettlement: newItems.length ? [{
                    progressions: { oldItem: oldItems, newItem: newItems },
                    activities: { updatedActivities: [] },
                }] : [],
                expSettlement,
                resultSettlement: {
                    id: entry.row.matchId,
                    modeName: entry.row.modeName || '',
                    mapName: entry.row.mapName || '',
                    teamData,
                },
                medalSettlement,
                spaceCoin,
            },
        };
    }

    function deliver(socket, player, entry, settlement, replay) {
        const state = sockets.get(socket);
        const key = replay ? 'replayedMatch' : 'liveMatch';
        if (!state || socket.destroyed || socket.writableEnded || progressOwner(socket) !== player ||
            state[key] === entry.row.matchId || state.replayedMatch === entry.row.matchId) return false;
        try {
            const { sendServerCall } = state;
            if (!replay && settlement.newlyUnlocked.length) {
                sendServerCall('UnlockAssetsServerCall', { items: settlement.newlyUnlocked });
            }
            const coins = replay ? inventory(player).coins : settlement.totalCoins;
            sendServerCall('UpdateCurrencyServerCall', { unlockPoint: 0, coin: coins });
            sendServerCall('GameEndSettlementServerCall', settlement.call, error => {
                if (error && state[key] === entry.row.matchId) state[key] = null;
            });
            state[key] = entry.row.matchId;
            return true;
        } catch (error) {
            console.error('[BRT-PVE] Settlement delivery failed:', error.code || error.name);
            return false;
        }
    }

    function pushSettlement(player, entry) {
        if (sockets.size) {
            const settlement = buildSettlement(player, entry, rules());
            for (const socket of sockets.keys()) deliver(socket, player, entry, settlement, false);
        }
    }

    function replaySettlement(socket, now = Date.now()) {
        const player = progressOwner(socket);
        if (!player || !sockets.has(socket)) return false;
        const state = read(player, folder(player));
        const entry = state.latestMatch;
        if (!entry?.row.endedAt || entry.row.endedAt > now || now - entry.row.endedAt > REPLAY_WINDOW_MS ||
            sockets.get(socket).replayedMatch === entry.row.matchId) return false;
        return deliver(socket, player, entry, buildSettlement(player, entry, rules()), true);
    }

    function settle(player, matchId, result, options = {}) {
        if (!uuid.test(matchId)) throw bad(400, 'invalid-match-id');
        const counts = trustedCounts(result);
        const dir = folder(player, true);
        const row = { version: 1, player, matchId, endedAt: Date.now(), ...counts };
        for (;;) {
            const state = read(player, dir);
            const prior = state.matches.get(matchId);
            if (prior) {
                if (!sameMatchPayload(prior.row, counts)) throw bad(409, 'conflicting-match-result');
                if (options.push && prior === state.latestMatch && Date.now() - prior.row.endedAt <= REPLAY_WINDOW_MS)
                    pushSettlement(player, prior);
                return summary(prior);
            }
            if (publish(dir, nextPath(dir, state), row)) {
                const updated = read(player, dir);
                const settled = updated.matches.get(matchId);
                if (options.push && settled) pushSettlement(player, settled);
                return summary(settled);
            }
        }
    }

    function datapoints(player) {
        const state = read(player, folder(player));
        const data = rules();
        const acct = levelAt(state.xp, data?.account);
        const map = {
            Level_Player: acct.level,
            Exp_Player: acct.xp,
            Games_Career: state.matches.size,
            Wins_Career: state.wins,
            Loses_Career: state.losses,
            Kill_Career: state.kills,
            Death_Career: state.deaths,
            Headshot_Career: state.headshots,
            Fire_Career: state.shotsFired,
            Hit_Career: state.shotsHit,
            KillStreak_Career: state.maxKillStreak,
            KillDistance_Career: state.maxKillDistanceCm,
            KillInOneLife_Career: state.maxKillStreak,
            KdMultiple1000_Career: state.bestKd1000,
        };
        for (const op of operators) {
            const opStats = state.operatorStats[op];
            const opLevel = levelAt(opStats.xp, operatorCurve(data, op));
            map[`Level_${op}`] = opLevel.level;
            map[`Exp_${op}`] = opLevel.xp;
            map[`UsageCount_${op}`] = opStats.usageCount;
            map[`UsageTime_${op}`] = opStats.usageTime;
            map[`Score_${op}`] = opStats.score;
            map[`Kill_${op}`] = opStats.kills;
            map[`Death_${op}`] = opStats.deaths;
            map[`KillInOneLife_${op}`] = opStats.maxKillStreak;
        }
        for (const [scopedId, w] of state.scopedWeapons) {
            if (w.kills <= 0 && w.fires <= 0 && w.hits <= 0 && w.damage <= 0) continue;
            map[`Fire_${scopedId}`] = w.fires > 0 ? Math.max(w.fires, w.hits) : 0;
            map[`Hit_${scopedId}`] = w.hits;
            map[`Damage_${scopedId}`] = w.damage;
            map[`Kill_${scopedId}`] = w.kills;
            map[`Headshot_${scopedId}`] = w.headshots;
        }
        for (const { id, count } of state.medals.values()) {
            map[`Medal_${id}`] = count;
        }
        return Object.entries(map).map(([Key, Value]) => ({ Key, Value }));
    }

    function lastMatch(player, since) {
        const state = read(player, folder(player));
        const entry = state.latestMatch;
        if (!entry || !entry.row.endedAt || entry.row.endedAt < since) return null;
        const { score, kills, deaths, assists, outcome, endedAt } = entry.row;
        return { version: 1, authenticatedSteamId: player, ...summary(entry), score, kills, deaths, assists, outcome, endedAt };
    }

    function inventory(player) {
        return earned(read(player, folder(player)), rules());
    }

    function purchase(player, productId, currency) {
        // 原版 EPBStorePurchaseResult 的错误码。
        if (!nativeId(productId)) return { code: 2 };
        if (currency !== 0) return { code: 5 };
        const data = rules(), product = armoryProducts(data).get(productId);
        if (!product) return { code: 2 };
        const items = product.items;
        const dir = folder(player, true);
        for (;;) {
            const state = read(player, dir), current = earned(state, data);
            if (state.purchases.has(productId) || items.every(item => current.unlocked.has(itemKey(item))))
                return { code: 0, items, coins: current.coins };
            if (product.cost > current.coins) return { code: 5 };
            const row = { version: 2, op: 'purchase', player, productId, items, cost: product.cost };
            publish(dir, nextPath(dir, state), row);
        }
    }

    function assets(player, store) {
        const data = rules();
        const loading = !data && requiresRules() && exportStarted();
        const { controlled, unlocked } = earned(read(player, folder(player)), data);
        if (!controlled.size && !loading) return () => true;
        // The old archive did not record ownership. Keep the actual equipment
        // and appearance from all its roles, and the original default kits.
        function retain(value) {
            if (typeof value === 'string') {
                if (nativeId(value)) unlocked.add(itemKey(value));
            } else if (value && typeof value === 'object') {
                for (const child of Object.values(value)) retain(child);
            }
        }
        const old = store.load(player)?.roles || {};
        retain(old);
        retain(store.getRoleArchive('', operators));
        retain(store.getRoleArchive(player, operators));
        for (const role of operators) {
            const key = store.getSavedRoleKey(old, role);
            retain(store.getNativeRoleWeaponConfig(role, key === null ? {} : old[key]));
            retain(store.getNativeRoleWeaponConfig(role));
            retain(store.getNativeRoleSkinConfig?.(role));
            if (key !== null) retain(store.getNativeRoleSkinConfig?.(role, old[key]));
        }
        return id => !id || id === 'None' || unlocked.has(itemKey(id)) || (!loading && !controlled.has(itemKey(id)));
    }

    function settlementPreview(player, matchId) {
        const state = read(player, folder(player));
        const entry = state.matches.get(matchId);
        return entry ? buildSettlement(player, entry, rules()) : null;
    }

    return {
        snapshot, settle, datapoints, lastMatch, inventory, purchase, assets,
        progressions, settlementPreview, attachSocket, replaySettlement, waitForRules, exportStarted,
    };
}

function armoryProducts(data) {
    const result = new Map();
    for (const [id, row] of Object.entries(data?.nativeStoreProducts || {})) {
        if (!nativeId(id) || row?.display !== true || !Array.isArray(row.items) ||
            !row.items.length || row.items.length > 16 || !row.items.every(nativeId) ||
            !Array.isArray(row.prices)) continue;
        const prices = row.prices.filter(price => price.currencyType === 0 && isCount(price.amount));
        if (prices.length !== 1 || prices[0].discount !== 0) continue;
        result.set(id, { id, items: row.items, cost: prices[0].amount });
    }
    return result;
}

function createArmoryProtocol(protobuf) {
    // Format consumed by the retail QueryArmory and PurchaseInArmory tasks.
    const root = protobuf.parse(`syntax = "proto3";
        message Payment { int32 currency = 1; int64 amount = 2; float discount = 3; }
        message Product { string id = 1; repeated Payment prices = 2; bool inArmory = 3; }
        message Armory { int32 code = 1; repeated Product products = 2; }
        message Purchase { string id = 1; int32 currency = 3; }
        message PurchaseReply { int32 code = 1; }`).root;
    const armory = root.lookupType('Armory'), purchase = root.lookupType('Purchase');
    const purchaseReply = root.lookupType('PurchaseReply');
    return {
        catalog(products) {
            return armory.encode({
                products: [...products.values()].map(product => ({
                    id: product.id, prices: [{ currency: 0, amount: product.cost, discount: 0 }], inArmory: true,
                })),
            }).finish();
        },
        purchase(input) {
            if (input.length > 200) return null;
            try { return purchase.decode(input); } catch { return null; }
        },
        reply(code) { return purchaseReply.encode({ code }).finish(); },
    };
}

function createMissionProtocol(protobuf) {
    // Matches the retail FOnlineAsyncTaskQueryProgress / QueryProgressResp wire layout.
    const root = protobuf.parse(`syntax = "proto3";
        message EventProgress { string eventId = 1; int64 count = 2; }
        message Progression {
            string progressionID = 1;
            string questID = 2;
            repeated EventProgress events = 3;
            bool done = 4;
            int64 completionTime = 5;
        }
        message QueryProgressResp {
            int32 code = 1;
            repeated Progression progressions = 2;
        }`).root;
    const reply = root.lookupType('QueryProgressResp');
    return {
        encode(progressions, code = 0) {
            return reply.encode({ code, progressions }).finish();
        },
    };
}

function varintSize(value) {
    let n = value >>> 0;
    let bytes = 1;
    while (n >= 0x80) {
        n >>>= 7;
        bytes++;
    }
    return bytes;
}

function userAssetEntryBytes(id) {
    const strBytes = Buffer.byteLength(id, 'utf8');
    const inner = 1 + varintSize(strBytes) + strBytes;
    return 1 + varintSize(inner) + inner;
}

function isHardcoreVariant(id) {
    return typeof id === 'string' && (id.includes('-HC_') || id.endsWith('-HC'));
}

function selectQueryAssets(itemTypes, visible = () => true, maxBytes = MAX_ASSETS_RESPONSE_BYTES) {
    const tier1 = [];
    const tier2Original = [];
    const tier2Other = [];
    const tier3 = [];
    const entries = itemTypes instanceof Map ? itemTypes.entries() : itemTypes;
    for (const [id, type] of entries) {
        if (!visible(id)) continue;
        const hc = isHardcoreVariant(id);
        if (type === 'EPBItemType::WeaponSlotPainting') {
            if (hc) continue;
            if (id.endsWith('_PTOriginal')) tier2Original.push(id);
            else tier2Other.push(id);
        } else if (hc) {
            tier3.push(id);
        } else {
            tier1.push(id);
        }
    }
    const selected = [];
    let usedBytes = 0;
    for (const list of [tier1, tier2Original, tier2Other, tier3]) {
        for (const id of list) {
            const entryBytes = userAssetEntryBytes(id);
            if (usedBytes + entryBytes > maxBytes) return selected;
            selected.push(id);
            usedBytes += entryBytes;
        }
    }
    return selected;
}

function chunkUnlockAssets(itemIds, maxBytes = MAX_UNLOCK_CALL_JSON_BYTES) {
    const chunks = [];
    const prefixBytes = Buffer.byteLength('{"items":[]}', 'utf8');
    let current = [];
    let currentBytes = prefixBytes;
    for (const id of itemIds || []) {
        const serializedBytes = Buffer.byteLength(JSON.stringify(id), 'utf8');
        const nextBytes = currentBytes + (current.length ? 1 : 0) + serializedBytes;
        if (current.length && nextBytes > maxBytes) {
            chunks.push(current);
            current = [id];
            currentBytes = prefixBytes + serializedBytes;
        } else {
            current.push(id);
            currentBytes = nextBytes;
        }
    }
    if (current.length) chunks.push(current);
    return chunks;
}

function createAssetsProtocol(protobuf) {
    // The retail QueryAssets task reads field 1 as the result code and uses the asset IDs from field 2.
    // Retail RingBuffer::PopPacket drops frames larger than 0x100000 (1 MiB) bytes.
    const root = protobuf.parse(`syntax = "proto3";
        message UserAsset { string itemId = 1; }
        message QueryAssetsRes { int32 code = 1; repeated UserAsset assets = 2; }`).root;
    const reply = root.lookupType('QueryAssetsRes');
    const encode = itemIds => reply.encode({ code: 0, assets: itemIds.map(itemId => ({ itemId })) }).finish();
    return {
        encode,
        encodeCatalog(itemTypes, visible = () => true, maxBytes = MAX_ASSETS_RESPONSE_BYTES) {
            const items = selectQueryAssets(itemTypes, visible, maxBytes);
            let bytes = encode(items);
            while (items.length && bytes.length > maxBytes) {
                items.pop();
                bytes = encode(items);
            }
            return { items, bytes };
        },
        chunkUnlock(itemIds, maxBytes = MAX_UNLOCK_CALL_JSON_BYTES) {
            return chunkUnlockAssets(itemIds, maxBytes);
        },
    };
}

module.exports = {
    createProgressStore,
    progressOwner,
    createArmoryProtocol,
    createMissionProtocol,
    createAssetsProtocol,
    selectQueryAssets,
    chunkUnlockAssets,
    MAX_RETAIL_TCP_FRAME_BYTES,
    MAX_ASSETS_RESPONSE_BYTES,
};

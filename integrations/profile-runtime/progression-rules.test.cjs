'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const test = require('node:test');
const { normalizeRules } = require('./progression-rules.cjs');

function rule(id, kind, questId, eventId, requirement, nativeEvent) {
    return { id, kind, questId, prerequisites:[], inherit:false, rewards:[{ itemId:'test-item', amount:1 }],
        logic:'none', conditions:[{ eventId, requirement, nativeEvent }] };
}

function sample() {
    const levelEvent = { nativeType:1 };
    return { schemaVersion:1, buildId:14530908, source:'native-datatable', nativeAccountExp:{ 3:3900, 1:100, 2:2650 },
        nativeOperatorExp:{ Sniper:{ firstLevel:1, maxLevel:3, nativeExp:[840, 1260, 1260] } },
        unlocks:[
            rule('Player_Level2', 'account-level', 'Player-LevelUp2', 'Player_LevelUp', 1, levelEvent),
            rule('SNIPER_Level3', 'operator-level', 'SNIPER-LevelUp3', 'SNIPER_LevelUp', 2, levelEvent),
            rule('GSW-PSR-C_KILL250', 'weapon-master', 'PSRC-KILL250', 'PSRC-Kill', 250),
            rule('RU-SAIGA12_KILL350', 'weapon-master', 'SAIGA-KILL350', 'SAIGA-Kill', 350),
            rule('GSW-AR_CHG02', 'weapon-challenge', 'AR-30HEADSHOT', 'AR-HeadShot', 30)
        ] };
}

test('reads per-level costs up to the native caps and preserves exact native subject IDs', () => {
    const rules = normalizeRules(sample());
    assert.deepEqual(rules.account, { firstLevel:1, levelCosts:[100, 2650] });
    assert.deepEqual(rules.operators, { Sniper:{ firstLevel:1, levelCosts:[840, 1260] } });
    assert.deepEqual(rules.unlocks.map(r => r.conditions.map(({ kind, level, subjectId, requirement }) =>
        [kind, level, subjectId, requirement])), [
        [['account-level', 2, undefined, 1]],
        [['operator-level', 3, 'Sniper', 2]],
        [['weapon-kills', undefined, 'GSW-PSR-C', 250]],
        [['weapon-kills', undefined, 'RU-SAIGA12', 350]],
        [['unknown', undefined, undefined, 30]]
    ]);
    assert.equal(rules.unlocks.at(-1).conditions[0].eventId, 'AR-HeadShot');
    assert.deepEqual(rules.unlocks[0].rewards, [{ itemId:'test-item', amount:1 }]);
});

test('incomplete curves, mismatched event IDs and other builds cannot yield inferred gates', () => {
    const raw = sample();
    delete raw.nativeAccountExp[2];
    raw.nativeOperatorExp.Sniper.nativeExp.pop();
    raw.unlocks[2].conditions[0].eventId = 'PSR-Kill';
    const rules = normalizeRules(raw);
    assert.equal(rules.account, undefined);
    assert.deepEqual(rules.operators, {});
    assert.deepEqual(rules.unlocks.map(r => r.conditions[0].kind),
        ['unknown', 'unknown', 'unknown', 'weapon-kills', 'unknown']);
    assert.equal(normalizeRules({ ...raw, buildId:14530909 }), null);
});

const retailPath = process.env.BRT_TEST_RETAIL_RULES;
test('classifies the Steam Build 14530908 lobby export', { skip:!retailPath }, () => {
    const raw = JSON.parse(fs.readFileSync(retailPath, 'utf8'));
    const rules = normalizeRules(raw);
    assert.equal(raw.tables.account.rows, 70);
    assert.equal(rules.account.firstLevel, 1);
    assert.equal(rules.account.levelCosts.length, 69);
    assert.deepEqual(rules.account.levelCosts.slice(0, 3), [100, 2650, 3900]);
    assert.deepEqual(Object.keys(rules.operators).sort(), ['FIXER', 'FORT', 'PEACE', 'PROBE', 'SPIKE', 'Sniper']);
    assert.ok(Object.values(rules.operators).every(curve => curve.firstLevel === 1 && curve.levelCosts.length === 29));
    const tallies = {};
    for (const rule of rules.unlocks) {
        assert.equal(rule.conditions.length, 1);
        const kind = rule.conditions[0].kind;
        tallies[kind] = (tallies[kind] || 0) + 1;
    }
    assert.deepEqual(tallies, { 'account-level':69, 'operator-level':174, 'weapon-kills':513,
        'weapon-distance-kills':2, 'weapon-headshots':1, 'weapon-iron-sight-kills':3 });
    assert.equal(raw.tables.progressionEvents.rows, 50);
    assert.equal(raw.tables.storeProducts.rows, 190);
    assert.deepEqual(raw.nativeEvents['AR-50MKILL'], { stateMachine:'SMEvent_Kill_AR_50M_C' });
    assert.deepEqual(raw.nativeStoreProducts.CharacterSkin0001.prices, [
        { amount:11999, currencyType:0, discount:0 }, { amount:800, currencyType:1, discount:0 }
    ]);
});

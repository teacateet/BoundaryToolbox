// 读取同一份零售包的 CUE4Parse 导出，防止行为树、黑板键或角色槽与实现脱节。
const assert = require('node:assert/strict');
const fs = require('node:fs');
const [audit, characters] = process.argv.slice(2);
if (!audit || !characters) throw Error('usage: node retail-actions.cjs gameplay.json DT_CharacterDefinition.json');
const assets = JSON.parse(fs.readFileSync(audit, 'utf8'));
const rows = JSON.parse(fs.readFileSync(characters, 'utf8'))[0].Rows;
const exportsOf = name => {
    const asset = assets.find(x => x.asset.endsWith('/' + name + '.uasset'));
    assert.ok(asset, name);
    return asset.exports;
};
const controller = name => exportsOf(name).find(x => x.name === 'Default__' + name + '_C').props;
const easy = controller('BP_PBAIController_Easy');
assert.equal(easy.bIsRandomRoleBehaviorConfigEachTimes, true);
assert.deepEqual(easy.RoleBehaviorConfigs.map(x => x.Character.RowName), ['AI_PEACE']);
const normal = controller('BP_PBAIController_Normal');
const hard = controller('BP_PBAIController_Hard');
assert.equal(normal.bIsRandomRoleBehaviorConfigEachTimes, true);
assert.deepEqual(normal.RoleBehaviorConfigs.map(x => x.Character.RowName).sort(), ['AI_FIXER','AI_FORT','AI_PEACE']);
assert.deepEqual(easy.RoleBehaviorConfigs[0], normal.RoleBehaviorConfigs.find(x => x.Character.RowName === 'AI_PEACE'));
assert.equal(easy.RoleBehaviorConfigs[0].BTAsset.ObjectName, "BehaviorTree'BT_PBAIController_Easy_Peace'");
for (const [name, pod] of [['PROBE','MISSILE-HIVE'],['FIXER','TAC-MED'],['FORT','TAC-ADS']]) {
    assert.equal(rows['AI_' + name].bIsBot, true);
    assert.ok(rows['AI_'+ name].CustomScope.PodScope.includes(name + '_' + pod));
}
const probe = hard.RoleBehaviorConfigs.find(x => x.Character.RowName === 'AI_PROBE');
assert.ok(probe);
assert.equal(probe.BTAsset.ObjectName, "BehaviorTree'BT_PBAIController_Hard_Probe'");
assert.equal(probe.Character.DataTable.ObjectPath, normal.RoleBehaviorConfigs[0].Character.DataTable.ObjectPath);
assert.ok(rows.AI_PROBE.CustomScope.PodScope.includes('PROBE_MISSILE-HIVE'));
assert.ok(rows.AI_PROBE.DefaultConfig.AssetPathName.includes('PROBE_EA_AI'));
const parts = controller('BP_PBAIController').TargetAttackableParts;
assert.equal(parts.length, 7);
assert.deepEqual(parts.slice(3, 5), ['foot_l', 'foot_r']);
assert.equal(hard.RotateAngularVelocity, 200);
for(const path of new Set([easy,normal,hard].flatMap(c=>c.RoleBehaviorConfigs.map(x=>x.BTAsset.ObjectName.split("'")[1])))){
    const entries=exportsOf(path);
    assert.ok(entries.some(x=>x.class==='PBBTService_Move' && x.props.MoveTargetKey.SelectedKeyName==='MoveTarget'
        && x.props.OutIsAlreadyAtLocationKey.SelectedKeyName==='bHasReachedGoal'),path);
}
const bb = exportsOf('BB_PBAIController').find(x => x.class === 'BlackboardData');
for(const key of ['TargetActor','AimLocation','bIsNearlyAimed','MoveTarget','bHasReachedGoal'])
    assert.ok(bb.props.Keys.some(x => x.EntryName === key),key);
for(const path of hard.RoleBehaviorConfigs.map(x => x.BTAsset.ObjectName.split("'")[1])){
    const entries = exportsOf(path);
    assert.ok(entries.some(x => x.class === 'PBBTService_AimAtTarget' && x.props.TargetActorKey.SelectedKeyName === 'TargetActor'), path);
    assert.ok(entries.some(x => x.class === 'PBBTService_ChoosePartToAttack' && x.props.AimLocationKey.SelectedKeyName === 'AimLocation'), path);
}
console.log('retail actions OK: Easy/Normal shared native tree, 3 role pods, every difficulty move goal, hard aim trees and foot names');

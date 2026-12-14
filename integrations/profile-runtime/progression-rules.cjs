'use strict';

const maxInt = 0x7fffffff;
const positiveInteger = value => Number.isInteger(value) && value > 0 && value <= maxInt;
const dataObject = value => value !== null && typeof value === 'object' && !Array.isArray(value);
const weaponChallenges = new Map([
    ['GSW-AR_CHG01', ['GSW-AR', 'AR-50MKILL', 'AR-50MKILL', 'SMEvent_Kill_AR_50M_C', 'weapon-distance-kills']],
    ['GSW-AR_CHG02', ['GSW-AR', 'AR-HeadShot', 'AR-30HEADSHOT', 'SMEvent_Kill_AR_HEADSHOT_C', 'weapon-headshots']],
    ['RU-AKM_CHG01', ['RU-AKM', 'AKM-50MKILL', 'AKM-50MKILL', 'SMEvent_Kill_AKM_50M_C', 'weapon-distance-kills']],
    ['GSW-PSR_IRONKILL', ['GSW-PSR', 'PSR-IRONKILL', 'PSR-IRONKILL', 'SMEvent_Kill_PSR_Iron_C', 'weapon-iron-sight-kills']],
    ['RU-MOSIN_CHG1', ['RU-MOSIN', 'MOSIN-IRONKILL', 'MOSIN-IRONKILL', 'SMEvent_Kill_MOSIN_Iron_C', 'weapon-iron-sight-kills']],
    ['RU-SVD_CHG1', ['RU-SVD', 'SVD-IRONKILL', 'SVD-IRONKILL', 'SMEvent_Kill_SVD_Iron_C', 'weapon-iron-sight-kills']],
]);

function accountCurve(rows) {
    if (!dataObject(rows)) return;
    const keys = Object.keys(rows);
    const levels = keys.map(Number).sort((a, b) => a - b);
    if (levels.length < 2 || !positiveInteger(levels[0]) ||
        !levels.every((level, i) => level === levels[0] + i && positiveInteger(rows[level]))) return;

    // The final row is the level cap. Each earlier row provides the cost to leave that level.
    return { firstLevel:levels[0], levelCosts:levels.slice(0, -1).map(level => rows[level]) };
}

function operatorCurves(rows) {
    if (!dataObject(rows)) return {};
    const curves = [];
    for (const [id, row] of Object.entries(rows)) {
        if (!dataObject(row)) continue;
        const { firstLevel, maxLevel, nativeExp } = row;
        if (!positiveInteger(firstLevel) || !positiveInteger(maxLevel) || maxLevel < firstLevel ||
            !Array.isArray(nativeExp) || nativeExp.length !== maxLevel - firstLevel + 1 ||
            !nativeExp.every(positiveInteger)) continue;
        curves.push([id, { firstLevel, levelCosts:nativeExp.slice(0, -1) }]);
    }
    return Object.fromEntries(curves);
}

function levelCondition(rule, condition, curve, prefix, kind, subjectId) {
    if (!curve || condition.nativeEvent?.nativeType !== 1) return;
    const level = curve.firstLevel + condition.requirement;
    if (level > curve.firstLevel + curve.levelCosts.length ||
        condition.eventId !== `${prefix}_LevelUp` || rule.id !== `${prefix}_Level${level}` ||
        rule.questId !== `${prefix}-LevelUp${level}`) return;
    return { ...condition, kind, subjectId, level };
}

function weaponCondition(rule, condition) {
    const match = /^(GSW|RU)-([A-Z0-9-]+)_KILL([1-9]\d*)$/.exec(rule.id);
    if (!match || Number(match[3]) !== condition.requirement) return;

    const [, manufacturer, family, threshold] = match;
    // These native event families use a shorter spelling than the weapon ID.
    const eventFamily = family === 'PSR-C' ? 'PSRC' : family === 'SAIGA12' ? 'SAIGA' : family;
    if (condition.eventId !== `${eventFamily}-Kill` || rule.questId !== `${eventFamily}-KILL${threshold}`) return;
    if (condition.nativeEvent && condition.nativeEvent.stateMachine !== `SMEvent_Kill_${eventFamily}_C`) return;
    return { ...condition, kind:'weapon-kills', subjectId:`${manufacturer}-${family}` };
}

function weaponChallenge(rule, condition) {
    const challenge = weaponChallenges.get(rule.id);
    if (!challenge) return;
    const [subjectId, event, quest, stateMachine, kind] = challenge;
    if (condition.eventId === event && rule.questId === quest && condition.nativeEvent?.stateMachine === stateMachine)
        return { ...condition, kind, subjectId };
}

function normalizeRule(rule, account, operators) {
    if (!dataObject(rule) || typeof rule.id !== 'string' || !Array.isArray(rule.conditions)) return;
    const conditions = rule.conditions.map(condition => {
        if (!dataObject(condition) || !positiveInteger(condition.requirement))
            return { ...condition, kind:'unknown' };
        let known;
        if (rule.kind === 'account-level') {
            known = levelCondition(rule, condition, account, 'Player', 'account-level');
        } else if (rule.kind === 'operator-level') {
            const subjectId = Object.keys(operators).find(id => condition.eventId === `${id.toUpperCase()}_LevelUp`);
            if (subjectId) known = levelCondition(rule, condition, operators[subjectId], subjectId.toUpperCase(),
                'operator-level', subjectId);
        } else if (rule.kind === 'weapon-main' || rule.kind === 'weapon-master') {
            known = weaponCondition(rule, condition);
        } else if (rule.kind === 'weapon-challenge') {
            known = weaponChallenge(rule, condition);
        }
        return known || { ...condition, kind:'unknown' };
    });
    return { ...rule, conditions };
}

function normalizeRules(rules) {
    if (rules?.schemaVersion !== 1 || rules.buildId !== 14530908) return null;
    if (rules.source !== 'native-datatable') return rules;

    const account = accountCurve(rules.nativeAccountExp);
    const operators = operatorCurves(rules.nativeOperatorExp);
    const unlocks = Array.isArray(rules.unlocks) ?
        rules.unlocks.map(rule => normalizeRule(rule, account, operators)).filter(Boolean) : [];
    return { ...rules, account, operators, unlocks };
}

module.exports = { normalizeRules };

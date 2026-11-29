'use strict';
const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {offlineRoom, roomJournal} = require('./local-pve-host.cjs');
const local = 'http://127.0.0.1:8000';
test('every local named mode/map grants only the selected class to the child, never an inherited flag', () => {
  const {gameEnvironment} = require('./local-pve-host.cjs');
  const rules=require('../native-menu/bot-mode-catalog.json');
  const parent={brt_pve_experimental_mode:'foreign',BRT_PVE_EXPERIMENTAL_MODE:'foreign2',KEEP:'1'};
  assert.deepEqual(gameEnvironment(parent, offlineRoom(['OSS','normal','22000',local]).experimentalClass), {KEEP:'1'});
  for(const rule of rules) for(const map of rule.maps){
    const job=offlineRoom([map,rule.id,'22000',local]), flag=rule.class.split('/').at(-1)+'_C';
    assert.deepEqual(gameEnvironment(parent,job.experimentalClass),{KEEP:'1',BRT_PVE_EXPERIMENTAL_MODE:flag});
    assert.ok(job.args.includes('-mode='+rule.class+'.'+flag));
    assert.ok(job.args.includes('-MULTIHOME=127.0.0.1'));
  }
  assert.throws(()=>offlineRoom(['OSS','GoldenGun','22000',local]));
});

test('automatic rooms select the local archive and the chosen retail game mode', () => {
  for (const [level, suffix, supported] of [
    ['easy', 'Easy', ['Warehouse', 'DataCenter', 'CircularX', 'MiniFarm', 'OSS']],
    ['normal', 'Normal', ['MiniFarm', 'CircularX', 'OSS', 'Warehouse', 'DataCenter']],
    ['hard', 'Hard', ['OSS', 'CircularX', 'Warehouse', 'MiniFarm']]
  ]) {
    for (const map of supported) {
      const {args} = offlineRoom([map, level, '19786', local]);
      assert.deepEqual(args.filter(s => s.startsWith('-LogicServerURL=')), ['-LogicServerURL=' + local]);
      assert.ok(args.includes('-map=' + map));
      assert.deepEqual(args.filter(s => s.toUpperCase().startsWith('-MULTIHOME=')), ['-MULTIHOME=127.0.0.1']);
      assert.ok(args.find(s => s.startsWith('-mode=')).endsWith('_' + suffix + '_C'));
      assert.ok(args.includes('-server') && args.includes('-pve') && !args.some(s => s.startsWith('-online')));
    }
  }
  for (const [map, level] of [['Oriolus','normal'], ['Dusty','easy'], ['DataCenter','hard']])
    assert.throws(() => offlineRoom([map, level, '19786', local]), /Map not supported at this difficulty/);
  for (const invalid of [['MiniFarm','normal','19786','http://192.0.2.1:8000'], ['MiniFarm','normal','8000',local],
      ['MiniFarm','normal','19786',local,'-online=127.0.0.1'], ['MiniFarm','pvp','19786',local],
      ['MiniFarm -port=7777','normal','19786',local]]) assert.throws(() => offlineRoom(invalid));
});

test('room lifecycle survives repeat maps and does not log identities or end reasons', () => {
  const out = [], observe = roomJournal(x => out.push(x));
  const map = '[SERVER] Map loaded: MiniFarm', begin = '[SERVER_LIFECYCLE] match_started';
  const preorder = '[BRT-INVENTORY] owner-preorder-submitted roles=6 slots=36';
  for (const line of [map, '[PLAYER] private player data', preorder, preorder + ' account=private',
    '[BRT-INVENTORY] role-displayed', begin, '[SERVER_LIFECYCLE] match_end_detected reason=private text', map]) observe(line);
  assert.deepEqual(out, [map, preorder, begin, '[SERVER_LIFECYCLE] match_end_detected', map]);
});

test('records typed AI gameplay receipts but drops unrelated player data', () => {
  const out = [], observe = roomJournal(x => out.push(x));
  const clean = [
    '[BRT-BOT-POD] released id=MISSILE-HIVE clip-before=2 clip-after=1',
    '[BRT-BOT-POD] seeking friendly medical station',
    '[BRT-BOT-POD] post-release id=FORT_TAC-ADS side=0 clip-before=1 clip-min-observed=0 clip-last=1 samples=11 elapsed-ms=2000',
    '[BRT-BOT-POD] fast move released held-ms=4400 travel-cm=1800',
    '[BRT-BOT-POD] maneuver sample speed-before=0.000000 speed-after=450.000000',
    '[BRT-ARCHIVE] event=trial-slot life=1 slot=1 gun=SNIPER_RU-PTRD same=1',
    '[BRT-BOT-POD] grapple outcome snapped=1 goal-progress-cm=-120',
    '[BRT-BOT-POD] native patrol resumed', '[BRT-BOT-POD] friendly regroup accepted',
    '[BRT-BOT-POD] mobility equipped=grapple', '[BRT-BOT-POD] grapple interval locked-ms=900 travel-cm=345',
    '[BRT-BOT-POD] grapple locked','[BRT-BOT-MARK] stage=sent-to-teammate',
    '[BRT-BOT-POD] boost loadout selected', '[BRT-BOT-POD] fast move active',
    '[BRT-BOT-POD] scouting loadout selected', '[BRT-BOT-POD] scouting launch requested', '[BRT-BOT-POD] scouting route accepted',
    '[BRT-BOT-POD] probe removed outside map', '[BRT-BOT-POD] probe removed flight limit',
    '[BRT-BOT-POD] hard contact ready-ms=400', '[BRT-BOT-POD] hard fire observed-ms=840',
    '[BRT-BOT-POD] hard flank accepted team=1', '[BRT-BOT-POD] hard flank progress-cm=420 team=1',
    '[BRT-BOT-POD] easy contact ready-ms=945', '[BRT-BOT-POD] normal flank accepted team=0',
    '[BRT-BOT-POD] normal aim correction rounds=3', '[BRT-BOT-POD] normal aim correction observed-rounds=2',
    '[BRT-BOT-POD] post-release id=PROBE_INFO-PROBE side=1 clip-before=1 clip-min-observed=0 clip-last=0 samples=10 elapsed-ms=2000',
    '[BRT-BOT-POD] deploy requested id=INFO-PROBE',
    '[BRT-BOT-POD] post-release id=INFO-PROBE side=1 clip-before=1 clip-min-observed=0 clip-last=0 samples=11 elapsed-ms=2133',
    '[BRT-BOT-KIT] gun-suit selected=Gun_A', '[BRT-BOT-KIT] operator-suit=Suit_A paint=None',
  ];
  for (const line of clean) { observe(line); observe(line + ' player=private'); }
  observe(clean[2].replace('FORT_TAC-ADS','private'));
  observe('[BRT-BOT-POD] grapple locked\nplayer=private');
  assert.deepEqual(out, clean);
});

test('long matches retain the server result stage and drain outcome without claiming a client MVP', () => {
  const out = [], observe = roomJournal(x => out.push(x));
  for (let n = 0; n < 4100; n++) observe('[BRT-INVENTORY] owner-preorder-submitted roles=6 slots=36');
  observe('[SERVER_LIFECYCLE] match_end_detected reason=process_event_start_showing_match_result');
  observe('[SERVER_LIFECYCLE] postmatch_drained');
  assert.deepEqual(out.slice(-3), [
    '[SERVER_LIFECYCLE] match_end_detected', '[SERVER_LIFECYCLE] server_result_phase_started',
    '[SERVER_LIFECYCLE] postmatch_drained',
  ]);
});

test('preserves the real MiniFarm start and subsequent map transition', {skip: !process.env.BRT_QA_ROOM_LOG}, () => {
  const out = [], observe = roomJournal(x => out.push(x));
  for (const s of fs.readFileSync(process.env.BRT_QA_ROOM_LOG, 'utf8').split('\n')) observe(s.trimEnd());
  const map = out.indexOf('[SERVER] Map loaded: MiniFarm'), ready = out.indexOf('[SERVER] Server is now listening.');
  const start = out.indexOf('[SERVER_LIFECYCLE] match_started'), next = out.indexOf('[SERVER] Map loaded: Warehouse');
  assert.ok(map >= 0 && ready > map && start > ready && next > start);
});

test('keeps per-life and per-slot game readbacks separate from submission and rejection', () => {
  const out = [], observe = roomJournal(s => out.push(s)), prefix = '[BRT-INVENTORY] ';
  const birth = 'observed-birth life=1 pawn-age=0.0167 inventory=2 holding=0 acknowledged=0';
  const received = 'newborn-weapon life=1 slot=1 submitted=1 parts-readback=1';
  const rejected = 'newborn-weapon life=1 slot=2 submitted=1 parts-readback=0';
  const skipped = 'newborn-slot-skipped life=2 slot=1 reason=weapon-in-use';
  const noArchive = 'newborn-skipped life=2 reason=local-archive-unavailable';
  const already = 'newborn-weapon life=2 slot=2 submitted=0 parts-readback=1';
  for (const bad of [received+' account=private', received.replace('slot=1','slot=3'), already.replace('life=2','life=0'),
    skipped.replace('weapon-in-use','custom text'), noArchive+'\n', birth.replace('0.0167','nan'),
    rejected.replace('life=1','life=76561198200512751'), received.replace('submitted=1','submitted=3')]) observe(prefix+bad);
  const emissions = [birth, received, rejected, skipped, noArchive, already].map(s => prefix+s);
  for (const line of emissions) observe(line);
  assert.deepEqual(out,emissions);
});

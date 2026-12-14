'use strict';
const {test} = require('node:test');
const assert = require('node:assert/strict');
const {roomJournal} = require('./local-pve-host.cjs');

test('long matches retain the server result stage and drain outcome without claiming a client MVP', () => {
  const out = [], observe = roomJournal(x => out.push(x));
  for (let n = 0; n < 4100; n++) observe('[BRT-INVENTORY] owner-preorder-submitted roles=6 slots=36');
  observe('[SERVER_LIFECYCLE] match_end_detected reason=process_event_start_showing_match_result');
  observe('[BRT-POSTMATCH] result-archived');
  observe('[BRT-POSTMATCH] archive-http-status=403 player=private');
  observe('[BRT-POSTMATCH] native-exit-sent\n');
  observe('[SERVER_LIFECYCLE] postmatch_drained');
  assert.deepEqual(out.slice(-4), [
    '[SERVER_LIFECYCLE] match_end_detected', '[SERVER_LIFECYCLE] server_result_phase_started',
    '[BRT-POSTMATCH] result-archived',
    '[SERVER_LIFECYCLE] postmatch_drained',
  ]);
});

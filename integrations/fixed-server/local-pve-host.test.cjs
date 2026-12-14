'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { roomJournal } = require('./local-pve-host.cjs');

test('aggregate known movement events and flush only once on match end', () => {
  const lines = [];
  const record = roomJournal(line => lines.push(line));
  for (let i = 0; i < 5000; i++) record('[BRT-MOVE] event=run_press');
  record('[BRT-MOVE] event=hook_locked');
  record('[BRT-MOVE] event=unrecognized');
  record('[BRT-MOVE] event=hook_locked extra');
  assert.deepEqual(lines, []);
  record('[SERVER_LIFECYCLE] match_end_detected reason=ignored');
  record.flush();
  assert.deepEqual(lines, [
    '[BRT-MOVE] run_press=5000 hook_locked=1',
    '[SERVER_LIFECYCLE] match_end_detected'
  ]);
  record('[BRT-MOVE] event=route_retry');
  record('[SERVER] Map loaded: MiniFarm');
  record('[BRT-MOVE] event=run_speed');
  record.flush();
  assert.deepEqual(lines.slice(2), [
    '[BRT-MOVE] route_retry=1', '[SERVER] Map loaded: MiniFarm', '[BRT-MOVE] run_speed=1'
  ]);
});

test('reject malformed dash samples and reset the per-round limit', () => {
  const lines = [];
  const record = roomJournal(line => lines.push(line));
  const sample = '[BRT-DASH] stage=2 ms=500 travel=700';
  for (const data of [sample + ' extra', sample.replace('=2', '=3'), sample.replace('500', '10000')])
    record(data);
  assert.deepEqual(lines, []);
  for (let i = 0; i < 120; i++) record(sample);
  assert.deepEqual(lines, Array(96).fill(sample));
  record('[SERVER_LIFECYCLE] match_end_detected');
  record(sample);
  assert.equal(lines.length, 98);
  assert.equal(lines.at(-1), sample);
});

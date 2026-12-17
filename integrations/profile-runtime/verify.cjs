'use strict';

const assert = require('node:assert/strict');
const { spawn, execFileSync } = require('node:child_process');
const { createHash } = require('node:crypto');
const dgram = require('node:dgram');
const { once } = require('node:events');
const fs = require('node:fs');
const net = require('node:net');
const path = require('node:path');
const { setTimeout: delay } = require('node:timers/promises');
const { prepare } = require('./prepare.cjs');
const { exerciseWire } = require('./verify-wire.cjs');

// 使用启动器里的组件清单，避免单独维护一套测试补丁。
function stageKit(area) {
  const kit = path.join(area, 'kit');
  fs.mkdirSync(kit);
  const core = path.resolve(__dirname, '../../src/core');
  const manifest = fs.readFileSync(path.join(core, 'local_profile.rs'), 'utf8').split('const KIT:')[1]?.split('];')[0];
  assert.ok(manifest, 'missing profile kit');
  const entries = [...manifest.matchAll(/\(\s*"([^"]+)",\s*include_bytes!\(\s*"([^"]+)"\s*\)/g)];
  assert.equal(entries.length, (manifest.match(/include_bytes!/g) || []).length, 'unrecognized profile kit entry');
  for (const [, name, file] of entries) {
    assert.equal(name, path.basename(name));
    fs.copyFileSync(path.resolve(core, file), path.join(kit, name), fs.constants.COPYFILE_EXCL);
  }
  return kit;
}

// 只复制源码、规则、协议和依赖。服务的所有数据目录都位于本轮临时目录。
function stageSources(area) {
  const sources = new Map();
  const env = process.env;
  if (env.PROFILE_TEST_RELEASE) {
    const zip = path.resolve(env.PROFILE_TEST_RELEASE);
    const checksum = createHash('sha256').update(fs.readFileSync(zip)).digest('hex');
    assert.equal(checksum, 'fff143b06c2782d559a19c86d32979c09fdeaa29afcccc99a16637c70fc16094',
      'Expected ProjectRebound V0.8.4 Release.zip');
    const name = 'BoundaryMetaServer-main';
    execFileSync('tar', ['-xf', zip, '-C', area, ...['index.js', 'game', 'node_modules'].map(p => name + '/' + p)],
      { windowsHide: true });
    sources.set('projectrebound-release-v0.8.4', path.join(area, name));
  }
  for (const [kind, origin, modules] of [
    ['metaserver-main-007850d0', env.PROFILE_TEST_MAIN, env.PROFILE_TEST_MAIN_MODULES],
    ['local-archive-3961c933', env.PROFILE_TEST_SOURCE, env.PROFILE_TEST_MODULES],
  ]) {
    if (!origin) continue;
    const copy = path.join(area, kind);
    fs.mkdirSync(path.join(copy, 'game'), { recursive: true });
    const files = ['index.js', 'game/definitions', 'game/proto'];
    if (kind === 'local-archive-3961c933') files.push('game/definitionIndex.js', 'game/loadoutStore.js');
    for (const file of files) fs.cpSync(path.join(origin, file), path.join(copy, file), { recursive: true });
    fs.cpSync(fs.realpathSync(modules || path.join(origin, 'node_modules')), path.join(copy, 'node_modules'), { recursive: true });
    sources.set(kind, copy);
  }
  assert.ok(sources.size, 'Set PROFILE_TEST_RELEASE, PROFILE_TEST_MAIN or PROFILE_TEST_SOURCE. See profile-runtime/README.md.');
  return sources;
}

async function allocatePorts() {
  const tcp = [];
  const udp = dgram.createSocket('udp4');
  try {
    for (let i = 0; i < 3; i++) {
      const server = net.createServer().listen(0, '127.0.0.1');
      tcp.push(server);
      await once(server, 'listening');
    }
    const ports = tcp.map(server => server.address().port);
    udp.bind(ports[2], '127.0.0.1');
    await once(udp, 'listening');
    return ports;
  } finally {
    udp.close();
    await Promise.all(tcp.filter(s => s.listening).map(s => new Promise(done => s.close(done))));
  }
}

async function run(area, kit, kind, source) {
  const root = fs.mkdtempSync(path.join(area, 'runtime-'));
  const { appDir, loadoutDir, careerDir } = prepare(source, root, kit);
  const location = JSON.parse(fs.readFileSync(path.join(appDir, 'profile-location.json'), 'utf8'));
  assert.equal(location.sourceKind, kind);
  const ports = await allocatePorts();
  const env = { PORT: String(ports[0]), RPC_PORT: String(ports[1]), MATCHMAKING_PORT: String(ports[2]) };
  for (const key of ['SystemRoot', 'WINDIR', 'TEMP', 'TMP']) if (process.env[key]) env[key] = process.env[key];
  const child = spawn(process.execPath, ['--no-global-search-paths', 'index.js'], {
    cwd: appDir, env, windowsHide: true, stdio: ['ignore', 'ignore', 'pipe'],
  });
  let stderr = '';
  child.stderr.on('data', chunk => { stderr = (stderr + chunk).slice(-1500); });
  const closed = new Promise(resolve => child.once('close', resolve));
  async function request(method, route, body) {
    const res = await fetch('http://127.0.0.1:' + ports[0] + route, {
      method, headers: { 'content-type': 'application/json' }, body: JSON.stringify(body),
      redirect: 'error', signal: AbortSignal.timeout(3000),
    });
    return { status: res.status, body: await res.json() };
  }
  try {
    await once(child, 'spawn');
    let ready = false;
    for (let i = 0; i < 80 && child.exitCode === null; i++) {
      try { ready = (await request('GET', '/api/health')).body.status === 'ok'; }
      catch (error) { if (error.cause?.code !== 'ECONNREFUSED') throw error; }
      if (ready) break;
      await delay(75);
    }
    assert.ok(ready, 'Mock startup failed: ' + stderr);
    await exerciseWire({ ports, request }, kind);
    assert.equal(child.exitCode, null);
    assert.equal(fs.existsSync(loadoutDir) || fs.existsSync(careerDir), false);
  } finally {
    if (child.exitCode === null && child.signalCode === null) child.kill();
    await closed;
  }
  console.log('PASS ' + kind + ' independent RPC, presence isolation, regions, playlists and reconnect');
}

async function main() {
  assert.deepEqual(process.argv.slice(2), ['--wire'], 'Usage: node integrations/profile-runtime/verify.cjs --wire');
  const area = fs.mkdtempSync(path.join(__dirname, '.profile-test-'));
  try {
    const kit = stageKit(area);
    for (const [kind, source] of stageSources(area)) await run(area, kit, kind, source);
  } finally {
    assert.equal(path.dirname(fs.realpathSync(area)), fs.realpathSync(__dirname));
    fs.rmSync(area, { recursive: true, maxRetries: 4 });
  }
}

main().catch(error => { console.error(error); process.exitCode = 1; });

'use strict';

const assert = require('node:assert/strict');
const net = require('node:net');
const { once } = require('node:events');

const keepalive = Buffer.from('000000022f2f', 'hex');
const setPresence = '/party.party/SetPresence';
const queryPresence = '/party.party/QueryPresence';
const regions = '/matchmaking.Matchmaking/QueryUnityMatchmakingRegion';
const playlists = '/matchmaking.Matchmaking/QueryPlayList';

// 固定 BRT 回归样本的正整数、字符串和 bytes。独立于服务端的 protobufjs 和 .proto。
function uint(n) {
  const bytes = [];
  while (n >= 128) {
    bytes.push((n & 127) | 128);
    n >>>= 7;
  }
  return Buffer.from([...bytes, n]);
}

function bytes(tag, value) {
  const body = Buffer.from(value);
  return Buffer.concat([Buffer.from([tag]), uint(body.length), body]);
}

function frame(id, route, body = Buffer.alloc(0)) {
  const payload = Buffer.concat([Buffer.from([0x08]), uint(id), bytes(0x12, route), bytes(0x1a, body)]);
  const header = Buffer.alloc(4);
  header.writeUInt32BE(payload.length);
  return Buffer.concat([header, payload]);
}

// 按当前发行器的字节顺序核对，零值也须显式出现。只用于这些已知消息。
function reader(buf) {
  let pos = 0;
  function number() {
    let n = 0;
    for (let shift = 0; shift <= 28; shift += 7) {
      const b = buf.readUInt8(pos++);
      n += (b & 127) * 2 ** shift;
      if (b < 128 && n <= 0x7fffffff) return n;
    }
    throw new Error('Invalid positive int32');
  }
  function field(tag) {
    assert.equal(number(), tag, 'unexpected protobuf field');
    const size = number();
    assert.ok(size <= buf.length - pos, 'truncated protobuf field');
    pos += size;
    return buf.subarray(pos - size, pos);
  }
  return {
    int(tag) { assert.equal(number(), tag); return number(); },
    text: tag => new TextDecoder('utf-8', { fatal: true }).decode(field(tag)),
    nested: tag => reader(field(tag)),
    done() { assert.equal(pos, buf.length, 'unexpected trailing field'); },
  };
}

async function connect(port, run) {
  const socket = net.createConnection(port, '127.0.0.1');
  socket.setTimeout(5000, () => socket.destroy(new Error('Mock RPC timed out')));
  try {
    await once(socket, 'connect');
    const chunks = socket[Symbol.asyncIterator]();
    let pending = Buffer.alloc(0);
    async function read() {
      while (true) {
        if (pending.length >= 4) {
          const size = pending.readUInt32BE();
          assert.ok(size > 0 && size <= 16 * 1024 * 1024, 'invalid reply length');
          if (pending.length >= 4 + size) {
            const packet = pending.subarray(0, 4 + size);
            pending = pending.subarray(packet.length);
            return packet;
          }
        }
        const chunk = await chunks.next();
        assert.ok(!chunk.done, 'connection closed before full reply');
        pending = Buffer.concat([pending, chunk.value]);
      }
    }
    async function reply(id, route, error = 0) {
      const wrap = reader((await read()).subarray(4));
      assert.equal(wrap.int(0x08), id, 'MessageId');
      assert.equal(wrap.text(0x12), route, 'RPCPath');
      assert.equal(wrap.int(0x18), error, 'ErrorCode');
      const body = wrap.nested(0x22);
      wrap.done();
      if (!error) assert.equal(body.int(0x08), 0, 'StatusCode');
      return body;
    }
    await run({
      send: (...packets) => socket.write(Buffer.concat(packets)),
      read, reply,
      async endWith(partial) {
        socket.end(partial);
        assert.equal(pending.length, 0);
        assert.ok((await chunks.next()).done, 'unexpected response to incomplete frame');
      },
    });
  } finally {
    socket.destroy();
  }
}

async function checkPresence(client, id, player, status) {
  const body = await client.reply(id, queryPresence);
  const row = body.nested(0x12);
  assert.equal(row.text(0x0a), player);
  assert.equal(row.text(0x12), status);
  row.done();
  body.done();
}

async function exerciseWire({ ports, request }, kind) {
  const discovery = await request('GET', '/');
  assert.equal(discovery.status, 200);
  const names = kind === 'metaserver-main-007850d0' ? ['us-east1', 'asia-east2'] : ['asia-east2'];
  assert.equal(discovery.body.servers.length, names.length);
  async function login(player, run) {
    const session = await request('POST', '/connectServer', { playerId: player, platform: 'steam', version: '124840' });
    assert.equal(session.status, 200);
    assert.equal(session.body.userId, player);
    assert.equal(session.body.endpoint, '127.0.0.1:' + ports[1]);
    assert.ok(session.body.gateToken);
    await connect(ports[1], async client => {
      const bind = frame(1, session.body.gateToken);
      client.send(bind);
      assert.ok((await client.read()).equals(bind), 'binding reply differs');
      await run(client);
    });
  }

  async function pipeline(client, player, state, split) {
    // 先发心跳和下一帧的开头。收到心跳回包后才补齐帧，随后连发查询。
    const update = frame(127, setPresence, bytes(0x0a, state));
    client.send(keepalive, update.subarray(0, split));
    assert.deepEqual(await client.read(), keepalive);
    client.send(update.subarray(split), frame(128, queryPresence), keepalive,
      frame(16383, regions), frame(16384, playlists));
    (await client.reply(127, setPresence)).done();
    await checkPresence(client, 128, player, state);
    assert.deepEqual(await client.read(), keepalive);
    const body = await client.reply(16383, regions);
    for (const [i, name] of names.entries()) {
      const row = body.nested(0x12);
      assert.equal(row.text(0x0a), discovery.body.servers[i].region_id);
      assert.equal(row.text(0x12), name);
      row.done();
    }
    body.done();
    const list = await client.reply(16384, playlists);
    const catalog = JSON.parse(list.text(0x12));
    list.done();
    assert.deepEqual(catalog.PVE.map(p => p.GameModeList), [['Rush_PVE_Easy'], ['Rush_PVE_Normal'], ['Rush_PVE_Hard']]);
    assert.ok(catalog.PVP.some(p => p.GameModeList.includes('Purge')));
  }

  const alice = 'rpc_wire_a', bob = 'rpc_wire_b';
  await login(bob, async b => {
    await login(alice, async a => {
      await Promise.all([pipeline(a, alice, 'InHall', 2), pipeline(b, bob, 'InShowRoom', -1)]);
      // 一次业务拒绝和一个不完整的正文，均不应改变上一条成功写入的状态。
      a.send(frame(16385, setPresence, bytes(0x0a, '')), frame(16386, setPresence, bytes(0x0a, 'InTutorial').subarray(0, -1)),
        frame(16387, queryPresence));
      (await a.reply(16385, setPresence, 2)).done();
      (await a.reply(16386, setPresence, 5)).done();
      await checkPresence(a, 16387, alice, 'InHall');
      await a.endWith(frame(16388, setPresence, bytes(0x0a, 'InTutorial')).subarray(0, -1));
    });
    b.send(frame(16385, queryPresence));
    await checkPresence(b, 16385, bob, 'InShowRoom');
    await login(alice, async a => {
      a.send(frame(2, queryPresence));
      await checkPresence(a, 2, alice, 'InMatching');
      await pipeline(a, alice, 'InTutorial', 1);
    });
    b.send(frame(16386, queryPresence));
    await checkPresence(b, 16386, bob, 'InShowRoom');
  });
  assert.equal((await request('GET', '/api/health')).body.status, 'ok');
}

module.exports = { exerciseWire };

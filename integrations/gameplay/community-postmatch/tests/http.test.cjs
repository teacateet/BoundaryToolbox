'use strict';
const http = require('node:http'), assert = require('node:assert/strict');
const {spawn} = require('node:child_process');
async function run() {
  const received = [];
  const srv = http.createServer((req, res) => {
    let data = '';
    req.on('data', chunk => data += chunk);
    req.on('end', () => {
      received.push([req.method, req.url, JSON.parse(data)]);
      res.writeHead(received.length === 1 ? 204 : 503).end();
    });
  });
  await new Promise(resolve => srv.listen(0, '127.0.0.1', resolve));
  try {
    const child = spawn(process.argv[2], ['http://127.0.0.1:' + srv.address().port], {stdio: 'inherit'});
    assert.equal(await new Promise((resolve, reject) => { child.once('error', reject); child.once('exit', resolve); }), 0);
    const end = ['POST', '/v1/rooms/qa-room/end', {hostToken:'qa-only'}];
    assert.deepEqual(received, [end, end]);
    console.log('HTTP 204 accepted; HTTP 503 rejected; no start or tokenless request received.');
  } finally { srv.close(); }
}
run().catch(e => { console.error(e); process.exitCode = 1; });

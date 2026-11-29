'use strict';
const fs=require('node:fs'), path=require('node:path'), assert=require('node:assert/strict');
const {randomBytes}=require('node:crypto');
const {fixture}=require('./fixture.cjs'),{managed}=require('./fixture-kit.cjs');
const {createRoomSpawnClient}=require('./room-spawn-client.cjs');
const src=path.resolve(process.argv[2]),qa=path.resolve(process.argv[3]);
fs.mkdirSync(qa,{recursive:true});
const key=randomBytes(32).toString('hex');
process.env.BRT_SPAWN_ROOMS=JSON.stringify({trial:key});
const ids=['PEACE_RU-TP82','SNIPER_RU-TP82','SNIPER_RU-PTRD'];
const owner='76561198012345671', peer='76561198012345672';
const slots=rows=>rows.map(r=>[r.PrimaryWeapon,r.SecondWeapon]);
fixture(src,async f=>{
 fs.cpSync(fs.realpathSync(path.join(src,'node_modules')),path.join(f.dir,'node_modules'),{recursive:true});
 let preparationSource=f.dir;
 if(process.argv[4]) {
   const alternate=path.resolve(process.argv[4]); preparationSource=path.join(f.root,'alternate');
   fs.mkdirSync(preparationSource);for(const name of ['index.js','game'])
     fs.cpSync(path.join(alternate,name),path.join(preparationSource,name),{recursive:true});
   const modules=path.join(alternate,'node_modules');
   fs.cpSync(fs.realpathSync(fs.existsSync(modules)?modules:path.join(src,'node_modules')),path.join(preparationSource,'node_modules'),{recursive:true});
 }
 let oldScope,priorBytes;
 if(process.env.BRT_OLDKIT) {
   const kit=fs.realpathSync(process.env.BRT_OLDKIT);
   fs.mkdirSync(path.join(f.root,'old-runtime'));
   const prior=require(path.join(kit,'prepare.cjs')).prepare(preparationSource,path.join(f.root,'old-runtime'),kit);
   await f.start(prior.appDir);
   const old=await f.login(owner);
   oldScope=(await f.http('GET','/api/definitions/roles/PEACE')).body.weaponScope;
   assert.ok(!oldScope.includes(ids[0]));
   await old.equip('PEACE',1,'PEACE_GSW-DMR');
   priorBytes=fs.readFileSync(path.join(prior.loadoutDir,owner+'.json'));
   await f.stop();
 }
 const {appDir,loadoutDir}=managed(f.root,preparationSource);
 if(priorBytes)assert.deepEqual(fs.readFileSync(path.join(loadoutDir,owner+'.json')),priorBytes);
 const dir=path.join(loadoutDir,'../brt-trial-weapons');fs.mkdirSync(dir,{recursive:true});
 await f.start(appDir);
 let client=await f.login(owner);
 const other=await f.login(peer),original=slots(await client.archive('PEACE','SNIPER'));
 client.close();
 fs.writeFileSync(path.join(dir,owner+'-'+ids[0]),'',{flag:'wx'});
 const peerBefore=slots(await other.archive('PEACE','SNIPER')); assert.ok(!peerBefore.flat().some(id=>ids.includes(id)));
 await new Promise(resolve=>setTimeout(resolve,2400));
 assert.equal(fs.readdirSync(dir).length,1);
 client=await f.login(owner);
 for(const id of ids.slice(1))fs.writeFileSync(path.join(dir,owner+'-'+id),'',{flag:'wx'});
 // 已进入大厅但不再调用角色档案。通过轮询待办与磁盘的实际槽位验证后台消费。
 for(let tries=0;tries<80 && fs.readdirSync(dir).length;tries++)await new Promise(resolve=>setTimeout(resolve,100));
 assert.equal(fs.readdirSync(dir).length,0,'connected owner must consume without another archive RPC');
 const disk=JSON.parse(fs.readFileSync(path.join(loadoutDir,owner+'.json')));
 const diskRole=id=>Object.entries(disk.roles).find(([name])=>name.toUpperCase()===id)[1];
 assert.deepEqual([diskRole('PEACE').secondaryWeapon,diskRole('SNIPER').secondaryWeapon,diskRole('SNIPER').primaryWeapon],ids);
 const after=await client.archive('PEACE','SNIPER');
 assert.deepEqual(slots(after),[[original[0][0],ids[0]],[ids[2],ids[1]]]);
 assert.equal(fs.readdirSync(dir).length,0); assert.deepEqual(slots(await other.archive('PEACE','SNIPER')),peerBefore);
 for(const [role,bad] of [['PEACE','PEACE_RU-PTRD'],['FIXER','FIXER_RU-TP82'],['SNIPER','SNIPER_EVENT-TP82'],['SNIPER','SNIPER_RU-PTRD-HC']])
   assert.notEqual(await client.roleStatus(role,1,bad),200);
 await f.stop();await f.start(appDir);client=await f.login(owner);
 assert.deepEqual(slots(await client.archive('PEACE','SNIPER')),slots(after));
 const room=createRoomSpawnClient({origin:f.origin(),roomId:'trial',credential:key}), admitted=await room.admit(owner);
 const result=[];
 for (const [n,r] of after.entries()) {
   const role=r.RoleID.toUpperCase();
   const config=await admitted.prepare(n+1,{role,primary:r.PrimaryWeapon,secondary:r.SecondWeapon});
   assert.equal(config.CharacterID,role);
   assert.equal(config.FirstWeaponPartData.WeaponID,r.PrimaryWeapon);
   assert.equal(config.SecondWeaponPartData.WeaponID,r.SecondWeapon);
   result.push(config);
 }
 assert.ok(JSON.stringify(result[0]).includes('RU-TP82'));
 assert.ok(JSON.stringify(result[1]).includes('RU-PTRD') && JSON.stringify(result[1]).includes('RU-TP82'));
 await client.equip('SNIPER',1,original[1][0]);
 assert.equal((await client.archive('SNIPER'))[0].PrimaryWeapon,original[1][0]);
 const receipt={oldProfilePreservedBeforeSelection:priorBytes ? true : null, requested:ids,consumedWithoutArchiveRead:true,disconnectedOwnerNotConsumed:true,slotsAfterRestart:slots(after),spawn:result,returnedToPreviousWeapon:true,peerUnchanged:true,excludedRejected:4,playerRendered:false};
 fs.writeFileSync(path.join(qa,'weapon-rpc.json'),JSON.stringify(receipt,null,2));
 console.log('PASS: queued equip, authenticated RPC read/write/restart, player isolation, exclusions and two spawn envelopes');
},{roleSuccess:200,scratch:qa}).catch(e=>{console.error(e);process.exitCode=1});

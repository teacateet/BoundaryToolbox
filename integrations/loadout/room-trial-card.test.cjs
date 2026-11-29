'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),net=require('node:net');
const {once}=require('node:events'),{randomBytes,randomUUID,createHash,createHmac}=require('node:crypto');
const {fixture}=require('./fixture.cjs'),{managed}=require('./fixture-kit.cjs');
const src=path.resolve(process.argv[2]), scratch=path.resolve(process.argv[3]);
fs.mkdirSync(scratch,{recursive:true});
fixture(src,async f=>{
 fs.cpSync(fs.realpathSync(path.join(src,'node_modules')),path.join(f.dir,'node_modules'),{recursive:true});
 managed(f.root,f.dir);
 const home=path.join(f.root,'profile-runtime');fs.mkdirSync(home);
 const {appDir,loadoutDir}=require('../profile-runtime/prepare.cjs').prepare(f.dir,home,path.join(f.root,'kit'));
 const owner='76561198012345671', other='76561198012345672', signer=randomBytes(32).toString('hex');
 const previous=process.cwd();process.chdir(appDir);
 let control,http,session;
 try {
  const store=require(path.join(appDir,'game/loadoutStore.js')).getLoadoutStore();
  const pb=require(path.join(src,'node_modules/protobufjs'));
  const type=pb.loadSync(path.join(appDir,'game/proto/Request/UpdateWeaponArchiveV2Request.proto')).lookupType('ProjectBoundary.UpdateWeaponArchiveV2Request');
  const express=require(path.join(src,'node_modules/express')), app=express();app.use(express.json());
  const registerSpawn=require(path.join(appDir,'room-spawn.cjs')).installRoomSpawn(app,()=>store,()=>type,undefined,signer);
  http=app.listen(0,'127.0.0.1');await once(http,'listening');
  const table=require(path.join(appDir,'game/definitions/DT_GameModeDefinition.json'));
  const {pvePlan,roomFileFor}=require(path.join(appDir,'native-menu.cjs'));
  const {createReadyRoomSession}=require(path.join(appDir,'ready-room.cjs'));
  control=net.createServer();control.listen(0,'127.0.0.1');await once(control,'listening');
  const runId=randomUUID(),controlIpc={v:1,port:control.address().port,nonce:randomBytes(32).toString('hex')};
  let receipt={v:1,runId,controlIpc,expiresAt:Date.now()+14000,mode:'pve',offline:true,autoPool:true,nextMatch:1};
  fs.writeFileSync(roomFileFor(appDir),JSON.stringify(receipt));
  await f.start(appDir);
  const peer=await f.login(owner);
  const playlistType=pb.loadSync(path.join(appDir,'game/proto/Response/QueryPlaylistResponse.proto')).lookupType('ProjectBoundary.QueryPlaylistResponse');
  const raw=await peer.exchange('/matchmaking.Matchmaking/QueryPlayList',Buffer.alloc(0));
  const menu=JSON.parse(playlistType.decode(raw).PlaylistsJSON), regions={authenticated:true,ids:[],published:[{RegionId:'test'}]};
  peer.close();await f.stop();
  session=createReadyRoomSession(()=>table,()=>receipt,{registerSpawn});
  for (const role of ['SNIPER', 'PEACE']) {
   const retired = 'BRT_NEXT_Trial_' + role;
   assert.ok(!menu.PVE.some(card => card.Name === retired));
   assert.equal(session.start(owner, owner, retired, 'test', 1, regions).status, 'unavailable');
  }
  {
   const id = 'BRT_NEXT_Easy_Warehouse';
   const card = menu.PVE.find(card => card.Name === id);
   assert.deepEqual(card.GameModeList, [id]);
   assert.equal(session.start(owner,other,id,'test',1,regions).status,'unavailable');
   assert.equal(session.start(owner,owner,id,'test',1,regions).status,'queued');
   const accepted=once(control,'connection',{signal:AbortSignal.timeout(2000)});
   const published=Promise.withResolvers();
   session.prepare(owner,'test',{localAddress:'127.0.0.1',remoteAddress:'127.0.0.1',localPort:31815,remotePort:31816},
     published.resolve);
   const [socket]=await accepted;
   try{
    const [line]=await once(socket,'data'), command=JSON.parse(line), choice=command.requestId;
    assert.deepEqual([command.mode,command.map],['Rush_PVE_Easy','Warehouse']);
    const token=randomBytes(32), verifier=createHash('sha256').update(token).digest('hex');
    const signature=createHmac('sha256',Buffer.from(signer,'hex')).update(['brt-local-room-v1',runId,choice,owner,verifier].join('\n')).digest('hex');
    Object.assign(receipt,{choiceId:choice,spawnChoice:choice,port:31991,difficulty:'easy',map:'Warehouse',gameClass:pvePlan(table,command.mode,command.map).gameClass});
    socket.write(JSON.stringify({op:'prepared',requestId:choice,spawn:{owner,verifier,signature}})+'\n');
    await Promise.race([published.promise,require('timers/promises').setTimeout(2000,null,{ref:false}).then(()=>{throw Error('prepare timeout')})]);
    const send=(op,body)=>fetch('http://127.0.0.1:'+http.address().port+'/api/brt/v1/rooms/pve-'+choice+'/spawn/'+op,
     {method:'POST',headers:{authorization:'Bearer '+token.toString('hex'),'content-type':'application/json'},body:JSON.stringify(body)});
    const base={connectionId:randomUUID(),authenticatedSteamId:owner};
    const menuResponse=await send('session-menu',{...base,previousConnectionId:null});assert.equal(menuResponse.status,200);
    const rows=(await menuResponse.json()).roles;
    for (const subject of ['SNIPER','PEACE']){
     const orig=store.getNormalizedRoleData(subject,{}), old={role:subject,primary:orig.primaryWeapon,secondary:orig.secondaryWeapon};
     const expected = [old.primary, old.secondary];
     assert.deepEqual(rows.find(r=>r.CharacterID===subject).InventoryItems.slice(0,2),expected);
     const birth={...base,life:1,selection:old};
     assert.equal((await send('birth-plan',{...birth,authenticatedSteamId:other})).status,403);
     const res=await send('birth-plan',birth), data=await res.json();assert.equal(res.status,200,JSON.stringify(data));
     assert.deepEqual([data.loadout.FirstWeaponPartData.WeaponID,data.loadout.SecondWeaponPartData.WeaponID],expected);
     assert.equal(data.useTrialSlots,undefined);
     assert.deepEqual(data.trialSlots,undefined);
    }
    delete receipt.spawnChoice;
    assert.equal((await send('birth-plan',{...base,life:2,selection:{role:'SNIPER'}})).status,403);
    assert.equal(fs.existsSync(path.join(loadoutDir,owner+'.json')),false);
   }finally{socket.destroy();session.reset();}
  }
  console.log('PASS retired cards are refused, and ordinary Warehouse keeps saved slots through signed menu and birth');
 }finally{session?.reset();control?.close();http?.closeAllConnections();http?.close();process.chdir(previous);}
},{scratch}).catch(e=>{console.error(e);process.exitCode=1});

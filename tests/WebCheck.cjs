// Run with Playwright in NODE_PATH. No real devices, camera output or public
// room service are required. Each peer gets a fresh browser context.
const assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),http=require("node:http");
const {chromium,firefox,webkit,_android}=require("playwright");
const root=path.resolve(__dirname,"../web");
const results=process.env.VEILLINK_WEB_CHECK;
const server=http.createServer((req,res)=>{
  const pathname=new URL(req.url,"http://localhost").pathname;
  const file=path.join(root,pathname==="/"?"index.html":pathname);
  if(!file.startsWith(root+path.sep)||!fs.existsSync(file)){res.writeHead(404);res.end();return;}
  res.writeHead(200,{"Content-Type":({".html":"text/html",".js":"text/javascript",".css":"text/css",".svg":"image/svg+xml"})[path.extname(file)]+"; charset=utf-8"});
  res.end(fs.readFileSync(file));
});
const browsers=new Map(),pages=[],errors=[];
async function page(name,width=1160,height=840) {
  let p;
  if(name==="android"){
    const serial=process.env.VEILLINK_TEST_EMULATOR;
    if(!/^emulator-\d+$/.test(serial))throw Error("Use an isolated Android emulator");
    const device=(await _android.devices()).find(d=>d.serial()===serial);
    if(!device)throw Error("Android test emulator is not running");
    browsers.set(name,device);
    const ctx=await device.launchBrowser({args:["--no-first-run","--disable-fre","--disable-background-networking","--use-fake-device-for-media-stream",...(process.env.VEILLINK_TEST_NO_PERMISSION?[]:["--use-fake-ui-for-media-stream"])]});
    p=ctx.pages()[0]||await ctx.newPage();
    console.log("Android test",await p.evaluate(()=>navigator.userAgent));
  } else if(!browsers.has(name)){
    const browser=name==="firefox"?await firefox.launch({firefoxUserPrefs:{"media.navigator.streams.fake":true,"media.navigator.permission.disabled":true}})
      :name==="webkit"?await webkit.launch():await chromium.launch({channel:name==="edge"?"msedge":undefined,
        args:["--use-fake-device-for-media-stream","--disable-background-timer-throttling",
          ...(process.env.VEILLINK_TEST_NO_PERMISSION?[]:["--use-fake-ui-for-media-stream"])]});
    browsers.set(name,browser);
  }
  p=p||await browsers.get(name).newPage({viewport:{width,height}});
  pages.push(p);
  if(name!=="android")await p.emulateMedia({reducedMotion:"reduce"});
  p.setDefaultTimeout(14000);
  p.on("pageerror",e=>errors.push(name+" "+e.message));
  p.on("console",m=>{if(["error","warning"].includes(m.type()))console.log("Browser",name,m.text().slice(0,180));});
  await p.addInitScript(()=>{
    window.captureRequests=[];
    window.localTracks=[];
    if (!navigator.mediaDevices)return;
    const get=navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
    navigator.mediaDevices.getUserMedia=async options=>{
      window.captureRequests.push(options);
      const media=await get(options);
      window.localTracks.push(...media.getTracks());
      return media;
    };
  });
  return p;
}
async function snapshot(p,file){
  assert.ok(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1),"horizontal overflow "+file);
  if(results)await p.screenshot({fullPage:true,path:path.join(results,file+".png")});
}
async function waitFor(p,selector,timeout=14000){
  await p.waitForFunction(q=>!document.querySelector(q).hidden||!document.querySelector("#alert").hidden,selector,{timeout});
  const warning=await p.locator("#alert").textContent();
  if(warning)throw Error(warning);
}
async function verifyQR(p) {
  const matches=await p.evaluate(async()=>{
    const {fromImage}=await import("./qr.js");
    const file=await new Promise(resolve=>document.querySelector("#qr").toBlob(resolve));
    const decoded=await fromImage(file);
    return decoded===document.querySelector("#outgoing").value;
  });
  assert.ok(matches,"unreadable QR");
}
const sleep=ms=>new Promise(resolve=>setTimeout(resolve,ms));
// Serve a test-only WebView2 origin to this isolated context. The public
// server serves web/ only. WebBridge.ps1 tests the real Windows adapter.
async function windowsPanel(engine) {
  const r=await page(engine);
  const origin="https://receiver.veillink.invalid/";
  const privateRoot=path.resolve(__dirname,"../windows/receiver");
  const shared=["mark.svg","connect.svg","app.css","peer.js","pair.js","pairing-ui.js","qr.js","vendor/qrcode.js","vendor/jsQR.js"];
  await r.route(origin+"**",async route=>{
    const file=new URL(route.request().url()).pathname.slice(1);
    if(file==="desktop.js")return route.fulfill({contentType:"text/javascript",body:`
      export const desktop={
        begin(){},stop(){window.lastTracks=null;},stats(){},
        tracks(video,audio){window.lastTracks={video:!!video,audio:!!audio};}
      };`});
    const directory=shared.includes(file)?root:privateRoot;
    const target=path.join(directory,file);
    if(!target.startsWith(directory+path.sep)||!fs.existsSync(target))return route.abort();
    await route.fulfill({path:target});
  });
  await r.goto(origin+"index.html");
  await r.waitForFunction(()=>document.body.classList.contains("native"));
  assert.equal(await r.locator("video,#previewBtn,#listenBtn,#sender,#receiver").count(),0);
  return r;
}
async function checkSender(p,url,engine,layout){
  for(const hash of ["","#send","#receive"]){
    await p.goto(url+hash);
    await p.waitForFunction(()=>document.body.dataset.phase==="idle" && !location.hash);
    assert.equal(await p.locator("#create,#receiver,#sender,#role,#listenBtn,#lanIP").count(),0);
    assert.ok(await p.locator("#scanBtn").isVisible());
    assert.ok(await p.locator("#import").isDisabled());
    assert.match(await p.locator("#intro").innerText(),/系统相机和系统麦克风可以同时使用/);
    assert.match(await p.locator("#lead").innerText(),/网页接收/);
    assert.equal(await p.locator("#useAudio").isChecked(),false);
    assert.match(await p.locator("#configHint").innerText(),/需要声音时请打开「麦克风」/);
    assert.match(await p.locator("#outputs").innerText(),/开启系统相机/);
    assert.match(await p.locator("#outputs").innerText(),/开启输出/);
    assert.equal(await p.evaluate(()=>captureRequests.length),0);
    if(hash==="#receive")assert.match(await p.locator("#tip").textContent(),/Windows 客户端/);
  }
  await p.reload();
  await p.waitForFunction(()=>document.body.dataset.phase==="idle");
  assert.ok(await p.evaluate(()=>{const ids=Array.from(document.querySelectorAll("[id]"),n=>n.id);return ids.length===new Set(ids).size;}),"duplicate control ID");
  await p.locator("#helpBtn").click();
  await p.locator("#help[open] .exit").click();
  await snapshot(p,"web-sender");
  if(layout)for(const [w,h] of [[320,670],[390,844],[844,390],[1024,768],[1440,1200]]){
    await p.setViewportSize({width:w,height:h});
    await snapshot(p,engine+"-s"+w);
  }
  console.log("PASS sender-only default, old links, Windows instructions, no capture on page load");
}
async function tracks(p,video,audio){
  await p.waitForFunction(([v,a])=>window.lastTracks?.video===v && window.lastTracks.audio===a,[video,audio]);
}
async function pairing(r,s,url,tests) {
  if(process.env.VEILLINK_TEST_LAN){
    const field=r.locator("#lanIP");
    await r.locator("#lanOptions").evaluate(d=>d.open=true);
    await field.fill("192.0.2.1");
    await r.locator("#create").click();
    await r.locator("#alert").waitFor({state:"visible"});
    assert.match(await r.locator("#alert").textContent(),/内网 IPv4/);
    const addresses=Object.values(require("node:os").networkInterfaces()).flat()
      .filter(a=>a.family==="IPv4" && !a.internal && /^(?:10\.|192\.168\.|172\.(?:1[6-9]|2\d|3[01])\.)/.test(a.address));
    const chosen=addresses[Number(process.env.VEILLINK_TEST_LAN)-1];
    assert.ok(chosen,"no private IPv4 on this host");
    await field.fill(chosen.address);
    await r.locator("#lanOptions").evaluate(d=>d.open=false);
  }
  await r.locator("#create").click();
  await waitFor(r,"#ticket");
  const invitation=await r.locator("#outgoing").inputValue();
  assert.ok(invitation.startsWith("https://cal.pugua.net/veillink/web/#VLW1.I."));
  if(tests){
    const candidates=JSON.parse(Buffer.from(invitation.split("#VLW1.I.")[1],"base64url"))[7];
    console.log("Receiver candidates",candidates.length,"mDNS",candidates.filter(e=>e[0].endsWith(".local")).length);
    await verifyQR(r);
    await snapshot(r,"web-invite");
    await r.locator("#incoming").fill(invitation);
    await r.locator("#import").click();
    assert.match(await r.locator("#alert").textContent(),/邀请/);
    await r.locator("#incoming").fill("");
  }
  await s.goto(url+"#"+invitation.split("#")[1]);
  await s.locator("#incoming").waitFor({state:"visible"});
  await s.waitForFunction(()=>!location.hash);
  assert.ok((await s.locator("#incoming").inputValue())===invitation.split("#")[1],"invitation field not updated");
  if(tests)await snapshot(s,"web-send");
  await s.locator("#import").click();
  await waitFor(s,"#ticket");
  if(tests){await verifyQR(s);await snapshot(s,"web-reply");}
  let response=await s.locator("#outgoing").inputValue();
  if(process.env.VEILLINK_TEST_MASK_ADDRESS){
    const data=JSON.parse(Buffer.from(response.slice(7),"base64url"));
    data[7]=[];
    response="VLW1.R."+Buffer.from(JSON.stringify(data)).toString("base64url");
  }
  assert.ok(response.startsWith("VLW1.R."));
  if(process.env.VEILLINK_TEST_DELAY)await sleep(+process.env.VEILLINK_TEST_DELAY);
  await r.locator("#incoming").fill(response);
  await r.locator("#import").click();
  await Promise.all([waitFor(r,"#connected"),waitFor(s,"#connected")]);
  const code=await r.locator("#check").textContent();
  assert.match(code,/^[0-9A-F]{4} [0-9A-F]{4}$/);
  assert.equal(code,await s.locator("#check").textContent());
  assert.equal(await r.locator("#outgoing").inputValue(),"");
  assert.equal(await s.locator("#incoming").inputValue(),"");
  console.log("PASS one-time offer and reply",invitation.length,response.length,"chars, verification code matches");
}
async function run() {
  const [receiver="edge",sender=receiver,mode="all"]=process.argv.slice(2);
  const url=process.env.VEILLINK_WEB_URL||"http://127.0.0.1:"+server.address().port+"/";
  const probe=await page(receiver);
  await checkSender(probe,url,receiver,mode==="layout");
  if(mode==="layout"){assert.deepEqual(errors,[]);return;}
  const r=await windowsPanel(receiver);
  await snapshot(r,"windows-panel");
  const s=await page(sender,390,844);
  await pairing(r,s,url,true);
  await snapshot(s,"web-paired");
  assert.equal(await r.evaluate(()=>captureRequests.length),0);
  assert.equal(await s.evaluate(()=>captureRequests.length),0);
  if(mode==="data"){
    await s.locator("#stop").click();
    await r.locator("#connected").waitFor({state:"hidden"});
    assert.deepEqual(errors,[]);
    return;
  }
  await s.locator("#useAudio").check();
  await s.locator("#start").click();
  await waitFor(s,"#pauseAudio");
  await tracks(r,true,true);
  await r.waitForFunction(()=>document.getElementById("fps").textContent.includes("fps"));
  assert.equal(await s.evaluate(()=>document.querySelector("#preview").srcObject===null),true);
  await sleep(1800);
  console.log("PASS real WebRTC",sender,"->",receiver,(await r.locator(".stats").innerText()).replace(/\s+/g," "),(await r.locator("#detail").textContent()));
  await snapshot(r,"web-active");
  await snapshot(s,"web-sending");
  await s.locator("#previewBtn").click();
  assert.ok(await s.locator("#preview").isHidden());
  await s.locator("#confirmPreview").click();
  await s.waitForFunction(()=>document.getElementById("preview").videoWidth>0);
  await s.keyboard.press("Escape");
  assert.ok(await s.locator("#preview").isHidden());
  await s.locator("#pauseAudio").click();
  await tracks(r,true,false);
  assert.equal(await s.locator("#pauseAudio").getAttribute("aria-pressed"),"true");
  await s.locator("#pauseVideo").click();
  await tracks(r,false,false);
  await s.locator("#pauseVideo").click();await s.locator("#pauseAudio").click();
  await tracks(r,true,true);
  await s.locator("#res").selectOption("640");
  await s.waitForFunction(()=>!document.getElementById("res").disabled);
  await sleep(1400);
  console.log("After profile change",await r.locator("#size").textContent(),await s.locator("#alert").textContent());
  await r.locator("#stop").click();
  await s.waitForFunction(()=>localTracks.length===2 && localTracks.every(t=>t.readyState==="ended"));
  assert.equal(await r.evaluate(()=>captureRequests.length),0);
  console.log("PASS preview guard, pause, mute, resume, remote stop releases both tracks");
  if(mode==="all")for(const audio of [true,false]){
    await pairing(r,s,url,false);
    await s.locator("#useVideo").setChecked(!audio);
    await s.locator("#useAudio").setChecked(audio);
    await s.locator("#start").click();
    await tracks(r,!audio,audio);
    assert.equal(await s.evaluate(()=>localTracks.filter(t=>t.readyState==="live").length),1);
    assert.ok(await s.locator(audio?"#previewBtn":"#pauseAudio").isHidden());
    await s.locator("#stop").click();
    await r.locator("#connected").waitFor({state:"hidden"});
    assert.ok(await s.evaluate(()=>localTracks.every(t=>t.readyState==="ended")));
    console.log("PASS",audio?"mic only":"camera only","and stop");
  }
  assert.deepEqual(errors,[]);
}
server.listen(Number(process.env.VEILLINK_WEB_PORT||0),"127.0.0.1",async()=>{
  try{await run();}
  catch(e){
    console.error(e);
    for(const p of pages)if(!p.isClosed())console.log(await p.evaluate(()=>["stateText","alert","title","tip","detail"].map(s=>document.getElementById(s)?.textContent)));
    process.exitCode=1;
  }finally{
    for(const b of browsers.values())await b.close();
    server.close();
  }
});

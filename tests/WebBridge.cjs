// Synthetic browser -> actual offline WebView2 receiver -> isolated camera +
// DirectShow mic buses. Stdin/stdout carry only test session pairing data.
const {chromium,_android}=require("playwright");
const {spawn}=require("node:child_process");
const fs=require("node:fs"),path=require("node:path"),http=require("node:http");
const assert=require("node:assert/strict");
const readline=require("node:readline");
const root=path.resolve(__dirname,"../web");
const server=http.createServer((req,res)=>{
  const pathname=new URL(req.url,"http://localhost").pathname;
  const file=path.join(root,pathname==="/"?"index.html":pathname);
  if(!file.startsWith(root+path.sep)||!fs.existsSync(file)){res.writeHead(404);res.end();return;}
  res.writeHead(200,{"Content-Type":({".html":"text/html",".js":"text/javascript",".css":"text/css",".svg":"image/svg+xml"})[path.extname(file)]+"; charset=utf-8"});
  res.end(fs.readFileSync(file));
});
const delay=ms=>new Promise(resolve=>setTimeout(resolve,ms));
async function until(fn,label,timeout=18000) {
  const start=Date.now();
  while(!fn()){
    if(Date.now()-start>timeout)throw Error("Timeout: "+label);
    await delay(120);
  }
}
const size=+(process.env.VEILLINK_TEST_WIDTH||1280), fps=+(process.env.VEILLINK_TEST_FPS||30);
const duration=+(process.env.VEILLINK_TEST_HOLD||5500);
async function test(){
  const app=spawn(process.argv[2],[process.argv[3]],{windowsHide:true,stdio:["pipe","pipe","inherit"]});
  let invitation,paired,done,browser,stat=[];
  const rows=[];
  const send=cmd=>{if(app.exitCode===null)app.stdin.write(cmd+"\n");};
  app.stdin.on("error",()=>{});
  app.on("exit",c=>{done=true;if(c)console.log("Receiver exited",c);});
  readline.createInterface({input:app.stdout}).on("line",line=>{
    if(line.startsWith("INV ")){invitation=JSON.parse(line.slice(4));return;}
    if(line==="READY")paired=true;
    if(line.startsWith("STAT ")){stat=line.split(" ").slice(1,14).map(Number);rows.push(stat);}
    console.log(line.slice(0,225));
  });
  try{
    let p;
    const emulator=process.env.VEILLINK_TEST_EMULATOR;
    if(emulator){
      if(!/^emulator-\d+$/.test(emulator))throw Error("Use an isolated Android emulator");
      browser=(await _android.devices()).find(d=>d.serial()===emulator);
      if(!browser)throw Error("Android test emulator is not running");
      const ctx=await browser.launchBrowser({args:["--no-first-run","--disable-fre","--disable-background-networking","--use-fake-device-for-media-stream"]});
      p=ctx.pages()[0]||await ctx.newPage();
    }else{
      browser=await chromium.launch({headless:true,channel:"msedge",args:["--use-fake-device-for-media-stream","--disable-background-timer-throttling"]});
      p=await browser.newPage();
    }
    p.setDefaultTimeout(18000);
    p.on("pageerror",e=>console.log("PAGE ERROR",e.message));
    await p.addInitScript(({size,fps})=>{
      const NativePeer=window.RTCPeerConnection;
      window.RTCPeerConnection=class extends NativePeer {constructor(...a){super(...a);window.peer=this;}};
      // A moving test frame and unequal channel amplitudes make an accidental
      // mono mix observable, even if the two-channel header were preserved.
      navigator.mediaDevices.getUserMedia=async options=>{
        const c=document.createElement("canvas"),g=c.getContext("2d",{alpha:false});
        c.width=size;c.height=size*9/16;
        let n=0;
        const draw=()=>{
          g.fillStyle="#278B72";g.fillRect(0,0,c.width,c.height);
          g.fillStyle="#fcaa5b";g.fillRect(n*13%c.width,10,160,c.height-20);
          g.fillStyle="white";g.font="bold 140px sans-serif";g.fillText("VeilLink "+n++,30,220);
        };
        draw();setInterval(draw,1000/fps);
        const stream=c.captureStream(fps);
        const a=new AudioContext({sampleRate:48000});
        await a.resume();
        const out=a.createMediaStreamDestination(),merger=a.createChannelMerger(2);
        [440,710].forEach((hz,i)=>{
          const sine=a.createOscillator(),gain=a.createGain();
          sine.frequency.value=hz;gain.gain.value=i ? 0.1 : 0.52;
          sine.connect(gain);gain.connect(merger,0,i);sine.start();
        });
        merger.connect(out);
        const mic=out.stream.getAudioTracks()[0];
        stream.addTrack(mic);
        window.synthetic={a,c,stream,mic};
        return stream;
      };
    },{size,fps});
    await until(()=>invitation||done,"WebView2 startup",27000);
    if(!invitation)throw Error("No receiver invitation");
    const fragment=invitation.slice(invitation.indexOf("#"));
    await p.goto((process.env.VEILLINK_WEB_URL||"http://127.0.0.1:"+server.address().port+"/")+fragment);
    await p.locator("#import").click();
    await p.locator("#ticket").waitFor({state:"visible"});
    send(await p.locator("#outgoing").inputValue());
    await until(()=>paired||done,"data channel");
    if(done)throw Error("Pairing failed");
    await p.locator("#res").selectOption(String(size));
    await p.locator("#rate").selectOption(String(fps));
    await p.locator("#useAudio").check();
    await p.locator("#start").click();
    await p.locator("#pauseVideo").waitFor({state:"visible"});
    console.log("Synthetic input",await p.evaluate(()=>[synthetic.mic.getSettings().channelCount,synthetic.a.state]));
    await until(()=>stat[3]>0 && stat[9]===1 && stat[6]===2 && stat[10]===1,"desktop camera and audio");
    await delay(3400);
    console.log("Sender stats",await p.evaluate(async()=>{
      const out=[];
      for(const r of (await peer.getStats()).values())if(r.type==="outbound-rtp")out.push([r.kind,r.qualityLimitationReason,r.targetBitrate,r.encoderImplementation,r.frameWidth,r.frameHeight]);
      return out;
    }));
    assert.ok(rows.filter(s=>s[7]>5000 && s[8]>800 && s[7]>s[8]*2.1).length>=3,"distinct stereo");
    send("mute");
    await until(()=>stat[7]===0 && stat[10]===0,"mic mute");
    send("unmute");
    await until(()=>stat[7]>5000 && stat[10]===1,"mic restore");
    await p.locator("#pauseAudio").click();
    await until(()=>stat[7]===0 && stat[10]===0,"remote mic mute");
    await p.locator("#pauseVideo").click();
    await until(()=>stat[9]===0 && stat[1]===0,"blackout");
    send("system");
    await p.locator("#pauseVideo").click();await p.locator("#pauseAudio").click();
    await until(()=>stat[9]===2 && stat[7]>5000 && stat[10]===1,"resume system path");
    send("min");
    const start=stat;
    await delay(duration);
    const rate=(stat[3]-start[3])*1000/(stat[0]-start[0]);
    assert.ok(rate>9 && stat[7]>5000 && stat[9]===2,"minimized media");
    console.log("Minimized",stat[1],stat[2],rate.toFixed(1),"fps over",duration,"ms, dropped",stat[4]-start[4]);
    send("cut");
    await until(()=>stat[9]===0 && stat[7]===0 && stat[10]===0 && stat[11]===0,"emergency cut");
    await delay(1300);
    assert.equal(stat[9],0);assert.equal(stat[10],0);
    console.log("PASS WebView2, native frames, independent stereo, mute, blackout, both routes, minimized, privacy cut");
  }finally{
    if(browser)await browser.close();
    send("exit");app.stdin.end();
    for(let n=0;n<60 && !done;n++)await delay(100);
    if(!done)app.kill();
  }
}
server.listen(Number(process.env.VEILLINK_WEB_PORT||0),"127.0.0.1",async()=>{
  try{await test();}catch(e){console.error(e);process.exitCode=1;}
  finally{server.close();}
});

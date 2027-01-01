import {WindowsInput} from "./input.js";
import {desktop} from "./desktop.js";
import {unpack} from "./pair.js";
import {el,text,show,warn,state,supported,PairingUI} from "./pairing-ui.js";

const sendPage="https://cal.pugua.net/veillink/web/";
const ui=new PairingUI(accept,end);
const title=el("title").textContent,lead=el("lead").textContent;
let link=null,applying=false;

function phase(next,heading,description){
  show("startPane",next==="idle");show("guide",next==="idle");
  show("entry",next==="invite");
  ui.phase(next,heading,description);
}
function idle(){
  state("未连接");phase("idle",title,lead);
  el("create").disabled=!desktop || !supported;
}
function end(message=""){
  const old=link;
  link=null;applying=false;
  old?.close();desktop?.stop();ui.reset();idle();warn(message);
}
async function create(){
  if(!desktop || !supported || link)return;
  warn("");
  let peer;
  try{
    peer=link=new WindowsInput({
      paired:code=>{
        if(link!==peer)return;
        ui.clearTicket();text("check",code);
        desktop.begin(error=>{if(link===peer)end(error);});
        state("已配对","active");
        phase("paired","等待网页开始发送","确认两端核对码一致，在手机或另一台电脑的网页上点「开始发送」。");
      },
      tracks:(stream,info)=>{if(link===peer)tracks(peer,stream,info);},
      end:message=>{if(link===peer)end(message);}
    });
    state("正在准备","busy");
    phase("pending","正在生成邀请","正在查找局域网连接，请保持窗口打开。");
    const code=await peer.invite(el("lanIP").value.trim());
    if(link!==peer || peer.live)return;
    state("等待回执","busy");
    phase("invite","用手机扫描邀请","用手机相机扫码打开网页，或打开网页发送页粘贴邀请。");
    text("qrHint","此邀请仅用一次。请勿在直播或屏幕共享中展示。");
    ui.ticket(sendPage+"#"+code,"邀请已复制，请在自己的发送设备上打开。","邀请已过期，请重新生成。");
  }catch(e){if(!peer || link===peer)end(e);}
}
async function accept(value){
  const peer=link;
  if(!peer || peer.live || applying || document.body.dataset.phase!=="invite")return;
  warn("");
  if(ui.expired()){end("邀请已过期，请重新生成。");return;}
  try{unpack(value,"R",peer.id);}catch(e){warn(e);return;}
  applying=true;
  ui.clearTicket();phase("pending","正在连接","请保持发送页和此窗口打开。");
  try{await peer.accept(value);}catch(error){if(link===peer)end(error);}
}
function tracks(peer,stream,info){
  const video=stream.getVideoTracks()[0],audio=stream.getAudioTracks()[0];
  const hasVideo=video && info.video && !video.muted;
  const hasAudio=audio && info.audio && !audio.muted;
  if(document.body.dataset.phase!=="active"){
    state("接收中","active");
    phase("active","正在接收网页音视频","请在主窗口选择输出设备。此窗口可以最小化，关闭会断开。");
    ui.measure(peer,stats=>desktop.stats(stats.rtt));
  }
  text("coverText",hasVideo?"画面已隐藏":video?"画面已暂停":"仅传声音");
  text("coverSub",hasAudio?"音频已接入客户端":audio?"麦克风已静音":"未传输声音");
  desktop.tracks(hasVideo?video:null,hasAudio?audio:null,info);
}
el("create").onclick=create;
idle();
if(!desktop || !supported){
  warn("请在 VeilLink Windows 客户端中打开「网页接收」，并确保 WebView2 运行时可用。");
}else document.body.classList.add("native");

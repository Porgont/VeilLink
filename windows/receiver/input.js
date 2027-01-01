import {newId,pack,unpack,gather,mediaSDP,stereoSDP} from "./pair.js";
import {Peer,localMedia,timeout} from "./peer.js";

export class WindowsInput extends Peer {
  constructor(handlers) {
    super(false,handlers);
    this.channel(this.pc.createDataChannel("VeilLink/1"));
    this.pc.ontrack=e=>{
      const t=e.track;
      if (this.closed || this.stream.getTracks().some(x=>x.kind===t.kind)) {t.stop();return;}
      this.stream.addTrack(t);
      // Request a small playout buffer on fast LANs. Engines can raise it
      // for jitter or ignore the hint entirely.
      try{if("jitterBufferTarget" in e.receiver)e.receiver.jitterBufferTarget=t.kind==="audio"?20:30;}catch{}
      t.onended=()=>this.fail("对方停止了传输。");
      t.onmute=t.onunmute=()=>{if(this.started&&!this.closed)this.handlers.tracks(this.stream,this.info);};
    };
  }
  async invite(lanIP){
    this.id=newId();
    return pack(await gather(this.pc,await this.pc.createOffer()),this.id,lanIP);
  }
  async accept(text) {
    const reply=unpack(text,"R",this.id);
    await this.pc.setRemoteDescription(reply.description);
    if (!this.live) this.deadline=setTimeout(()=>this.fail(timeout),20000);
  }
  async negotiate(m,pc){
    if (m.type==="offer" && !this.started) {
      this.setInfo(m.info);
      const sdp=mediaSDP(m.sdp,pc.remoteDescription.sdp);
      await pc.setRemoteDescription({type:"offer",sdp:this.info.channels===2?stereoSDP(sdp):sdp});
      const answer=await localMedia(pc,await pc.createAnswer(),this.info.channels);
      if (this.closed)return;
      this.started=true;
      this.send({type:"answer",sdp:mediaSDP(answer,pc.localDescription.sdp)});
      this.handlers.tracks(this.stream,this.info);
    } else if(m.type==="state" && this.started){
      this.setInfo(m.info);
      this.handlers.tracks(this.stream,this.info);
    }
  }
  setInfo({video,audio,channels,fps}) {
    if(typeof video!=="boolean" || typeof audio!=="boolean" || ![0,1,2].includes(channels) ||
       !Number.isInteger(fps) || fps<1 || fps>480) throw Error();
    this.info={video,audio,channels,fps};
  }
}

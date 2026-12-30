// SPDX-License-Identifier: GPL-3.0-only
// What the two pages share: a sound file -> a row with its choices -> the bytes the firmware plays; and a zip.
// The page gives: $ (by id), items (the rows), free() (bytes left), bytesOf(it) (what a row takes), refresh(), say(text, bad).
const NOTES=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
const noteName=n=>NOTES[n%12]+(Math.floor(n/12)-1);
const Q={hi:[44100,16,'Alta (44 kHz)'],mid:[22050,16,'Media (22 kHz)'],lo:[22050,8,'Bassa (8 bit)']};
const rawBytes=it=>{const [r,b]=Q[it.q];return Math.ceil(it.sec*r)*(b/8)*it.ch;};
function cleanName(s){return s.toUpperCase().normalize('NFD').replace(/[\u0300-\u036f]/g,'').replace(/[^A-Z0-9 \-+]/g,' ').replace(/ +/g,' ').trim().slice(0,14)||'SAMPLE';}

/* the pitch, by autocorrelation just after the attack: a first guess for the select */
function guessNote(x,sr){
  let pk=0;for(const v of x)pk=Math.max(pk,Math.abs(v));
  let on=x.findIndex(v=>Math.abs(v)>pk*.1);on=Math.max(0,on)+Math.floor(sr*.06);
  const n=Math.floor(sr*.06),max=Math.floor(sr/50);
  if(on+n+max>x.length)return null;
  let e0=0;for(let i=0;i<n;i++)e0+=x[on+i]**2;
  const r=[];let best=0;
  for(let l=Math.floor(sr/1500);l<max;l++){let s=0,e=0;for(let i=0;i<n;i++){const y=x[on+i+l];s+=x[on+i]*y;e+=y*y;}r[l]=s/Math.sqrt(e0*e+1e-12);best=Math.max(best,r[l]);}
  if(best<.8)return null;
  for(let l=Math.floor(sr/1500)+1;l<max-1;l++)if(r[l]>best*.93&&r[l]>=r[l-1]&&r[l]>=r[l+1])return Math.min(108,Math.max(12,Math.round(69+12*Math.log2(sr/l/440))));
  return null;
}
async function add(file){
  let buf;
  const ctx=new OfflineAudioContext(2,1,44100);
  try{buf=await ctx.decodeAudioData(await file.arrayBuffer());}catch(e){say(file.name+': il browser non riesce a leggerlo. Prova a salvarlo come WAV.',1);return;}
  const chans=[...Array(Math.min(2,buf.numberOfChannels))].map((_,c)=>buf.getChannelData(c));
  let pk=0;for(const c of chans)for(const v of c)pk=Math.max(pk,Math.abs(v));
  if(!pk){say(file.name+': è silenzioso.',1);return;}
  let on=0;while(chans.every(c=>Math.abs(c[on])<pk*.01))on++;   // the silence before it
  on=Math.max(0,on-40);
  const parts=chans.map(c=>c.subarray(on)),len=parts[0].length/44100;
  const g=guessNote(parts[0],44100);
  const it={file,row:null,parts,pk,len,sec:len,ch:parts.length,root:g??60,q:'hi',loop:false,name:cleanName(file.name.replace(/\.[^.]*$/,''))};
  for(const q of ['hi','mid','lo']){it.q=q;if(bytesOf(it)<=free()*(q==='hi'?.4:q==='mid'?.7:1))break;}   // (leave room for the next ones)
  if(bytesOf(it)>free()){it.sec=Math.max(.05,Math.min(len,Math.floor(free()/22050/it.ch*100)/100-.01));say(file.name+': accorciato, perché lo spazio è finito.',1);}
  const d=it.row=document.createElement('div');d.className='row';
  d.innerHTML='<div class="head"><span></span><span class="soft"></span><button>Togli</button></div>'+
    '<label>Nome sullo schermo<input type="text" maxlength="14"></label><label>Nota originale<select></select></label>'+
    '<label>Canali<select><option value="1">Mono</option><option value="2">Stereo</option></select></label>'+
    '<label>Qualità<select></select></label><label>Durata, secondi<input type="number" min="0.05" step="0.01"></label>'+
    '<label class="check"><input type="checkbox"> Ripeti finché tengo il tasto</label>';
  const [title,info]=d.querySelectorAll('.head span'),sel=d.querySelectorAll('select'),[nm]=d.querySelectorAll('input[type=text]'),[sec]=d.querySelectorAll('input[type=number]'),[lp]=d.querySelectorAll('input[type=checkbox]');
  title.textContent=file.name;it.info=info;nm.value=it.name;
  for(let n=12;n<=108;n++)sel[0].add(new Option(noteName(n)+(n===g?' (stimata)':''),n));
  sel[0].value=it.root;sel[1].value=it.ch;if(parts.length<2)sel[1].disabled=true;
  for(const k in Q)sel[2].add(new Option(Q[k][2],k));sel[2].value=it.q;
  sec.value=it.sec.toFixed(2);sec.max=len.toFixed(2);
  nm.onchange=()=>{nm.value=it.name=cleanName(nm.value);};
  sel[0].onchange=()=>{it.root=+sel[0].value;};
  sel[1].onchange=()=>{it.ch=+sel[1].value;refresh();};
  sel[2].onchange=()=>{it.q=sel[2].value;refresh();};
  sec.onchange=()=>{it.sec=Math.min(len,Math.max(.05,+sec.value||len));sec.value=it.sec.toFixed(2);refresh();};
  lp.onchange=()=>{it.loop=lp.checked;};
  d.querySelector('button').onclick=()=>{items.splice(items.indexOf(it),1);d.remove();refresh();};
  items.push(it);$('list').append(d);refresh();
}

async function render(it){
  const [rate]=Q[it.q],n=Math.ceil(it.sec*rate);
  let src=it.parts;
  if(it.ch===1&&src.length===2){                     // to mono; if the channels cancel out, the louder one
    const a=src[0],b=src[1],m=new Float32Array(a.length);let ea=0,eb=0,em=0;
    for(let i=0;i<a.length;i++){m[i]=(a[i]+b[i])/2;ea+=a[i]**2;eb+=b[i]**2;em+=m[i]**2;}
    src=[em*4>=Math.max(ea,eb)?m:ea>=eb?a:b];
  }
  const ctx=new OfflineAudioContext(src.length,n,rate),b=ctx.createBuffer(src.length,src[0].length,44100);
  src.forEach((c,i)=>b.copyToChannel(c,i));
  const s=ctx.createBufferSource();s.buffer=b;s.connect(ctx.destination);s.start();
  const o=await ctx.startRendering(),x=src.map((_,c)=>o.getChannelData(c));
  let loop=0;
  if(it.loop&&n>400){                                // it ends where the sound before the loop's start is most alike, faded across
    const cf=Math.floor(n*.12),y=x[0],step=Math.max(1,Math.floor(cf/400));let best=-2;
    const like=s=>{let a=0,b=0,c=0;for(let i=0;i<cf;i+=step){const p=y[s-cf+i],q=y[n-cf+i];a+=p*q;b+=p*p;c+=q*q;}return a/Math.sqrt(b*c+1e-12);};
    for(let s=Math.floor(n*.3);s<n*.86;s++){const r=like(s);if(r>best){best=r;loop=s;}}
    for(const c of x)for(let i=0;i<cf;i++){const w=i/cf;c[n-cf+i]=(c[n-cf+i]*(1-w)+c[loop-cf+i]*w)/Math.sqrt((1-w)**2+w*w+2*w*(1-w)*Math.max(best,0));}
  }else{const f=Math.min(n,Math.floor(rate*.01));for(const c of x)for(let i=0;i<f;i++)c[n-1-i]*=i/f;}
  let pk=1e-9;for(const c of x)for(const v of c)pk=Math.max(pk,Math.abs(v));
  const g=.98/pk,bits=Q[it.q][1],ch=x.length,out=new Uint8Array(n*ch*bits/8);
  for(let i=0;i<n;i++)for(let c=0;c<ch;c++){
    const v=x[c][i]*g,k=i*ch+c;
    if(bits===16){const w=Math.round(v*32767);out[2*k]=w&255;out[2*k+1]=w>>8&255;}
    else out[k]=128+Math.round(127*Math.sign(v)*Math.log1p(255*Math.abs(v))/Math.log(256));
  }
  return {out,n,loop,rate,bits,ch};
}
/* a zip, stored */
const CRC=[...Array(256)].map((_,n)=>{for(let k=0;k<8;k++)n=n&1?n>>>1^0xEDB88320:n>>>1;return n>>>0;});
function zip(files){
  const te=new TextEncoder(),parts=[],dir=[];let at=0;
  for(const name in files){
    const nm=te.encode(name),d=te.encode(files[name]);let c=~0;
    for(const v of d)c=CRC[(c^v)&255]^c>>>8;c=~c>>>0;
    const f=(sig,extra)=>{const b=new DataView(new ArrayBuffer(sig?46:30));let o=0;const u4=v=>{b.setUint32(o,v,true);o+=4;},u2=v=>{b.setUint16(o,v,true);o+=2;};
      u4(sig?0x02014b50:0x04034b50);if(sig)u2(20);u2(20);u2(0x800);u2(0);u2(0);u2(0x5c21);u4(c);u4(d.length);u4(d.length);u2(nm.length);u2(0);if(sig){u2(0);u2(0);u2(0);u4(0);u4(extra);}return new Uint8Array(b.buffer);};
    dir.push(f(1,at),nm);const h=f(0);parts.push(h,nm,d);at+=h.length+nm.length+d.length;
  }
  const size=dir.reduce((s,p)=>s+p.length,0),e=new DataView(new ArrayBuffer(22)),n=dir.length/2;
  e.setUint32(0,0x06054b50,true);e.setUint16(8,n,true);e.setUint16(10,n,true);e.setUint32(12,size,true);e.setUint32(16,at,true);
  return new Blob([...parts,...dir,new Uint8Array(e.buffer)],{type:'application/zip'});
}

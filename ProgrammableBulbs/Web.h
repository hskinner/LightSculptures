#pragma once

// Self-contained page in program flash. No external fonts, scripts or FS image.
static const char INDEX_HTML[] = R"LEDROOM(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#111316"><meta name="apple-mobile-web-app-capable" content="yes">
<title>LED Room</title>
<style>
:root{color-scheme:dark;--bg:#111316;--surface:#1b1e22;--line:#35393e;--ink:#f3f4f5;--soft:#acb2b9;--lime:#d3f896}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.45 system-ui,-apple-system,sans-serif}
main{max-width:970px;margin:auto;padding:24px 18px 50px}header,.row,.heading,.transport,.entry,.tag{display:flex;align-items:center;gap:12px}
header,.row,.heading{justify-content:space-between}header{margin:0 0 24px}h1,h2,h3,p{margin:0}h1{font-size:21px;letter-spacing:-.6px;display:flex;align-items:center;gap:10px}
.logo{display:flex;align-items:center;gap:3px;height:28px;transform:rotate(26deg)}.logo b{width:6px;height:17px;border-radius:5px;background:var(--lime)}.logo b:nth-child(2){height:27px}
.tag{font-size:13px;color:var(--soft);gap:7px}.tag:before{content:'';width:7px;height:7px;border-radius:50%;background:#f5ba8d}
.tag.live:before{background:var(--lime);box-shadow:0 0 9px #bdee934d}
.indicators,#clockStatus{display:flex;align-items:center;gap:16px}.indicators{justify-content:flex-end;flex-wrap:wrap}
#clockStatus{gap:6px;font-size:13px;color:var(--soft)}#clockStatus svg{width:15px;height:15px}
#clockStatus.approx svg{color:#f5ba8d}#clockStatus.synced svg{color:var(--lime)}
@media(max-width:500px){.indicators{flex-direction:column;align-items:flex-end;gap:3px}#clockStatus{font-size:12px}}
.grid{display:grid;grid-template-columns:minmax(0,1.12fr) minmax(0,1fr);gap:18px;align-items:start}
section{background:var(--surface);padding:21px;border-radius:20px;border:1px solid #2d3035;min-width:0}
h2{font-size:18px;font-weight:630;letter-spacing:-.4px}h3{font-size:13px;color:var(--soft);font-weight:500}
strong{font-weight:580}button,a,select,input{font:inherit;color:inherit;touch-action:manipulation}
button,a,select{border:1px solid #40454b;background:#292d32;border-radius:11px;min-height:42px;padding:9px 13px;cursor:pointer;display:inline-flex;align-items:center;justify-content:center;gap:7px;text-decoration:none;font-weight:520}
button:hover:not(:disabled),a:hover{filter:brightness(1.2)}button:active:not(:disabled){transform:translateY(1px)}
button:disabled,select:disabled{opacity:.4;cursor:default}button:focus-visible,a:focus-visible,select:focus-visible{outline:2px solid var(--lime)}
.primary{color:#182210;background:var(--lime);border-color:transparent;font-weight:650}
svg{width:19px;height:19px;flex:none;fill:none;stroke:currentColor;stroke-width:1.8;stroke-linecap:round;stroke-linejoin:round}
.eyebrow{text-transform:uppercase;letter-spacing:1.8px;font-size:11px;font-weight:650;color:var(--lime)}
#time{font:14px ui-monospace,monospace;color:var(--soft)}#name{font-size:clamp(24px,3.5vw,34px);letter-spacing:-1.2px;line-height:1.2;overflow-wrap:anywhere;margin:13px 0 6px}
p,.sub{color:var(--soft);font-size:13px}#stage{display:flex;background:#121419;min-height:120px;border-radius:14px;margin:19px 0 15px;justify-content:center;align-items:center;overflow:hidden;flex-wrap:wrap;gap:16px;padding:22px;text-align:center}
.orb{background:var(--light);width:42px;aspect-ratio:1;border-radius:50%;box-shadow:0 0 24px var(--light),0 0 72px var(--light);border:1px solid #ffffff29;transition:background .35s,box-shadow .35s}
.transport button{height:49px;font-size:16px}.transport{gap:9px}.transport .primary{flex:1}.transport button:not(.primary){width:53px}
.settings{display:grid;gap:13px;margin-top:24px}.settings select{min-width:104px}output{font-variant-numeric:tabular-nums;color:var(--lime)}input[type=range]{width:100%;margin:0;height:30px;accent-color:var(--lime)}
.heading{margin-bottom:13px}.heading button{font-size:14px}.side{display:grid;gap:18px;min-width:0}
.entry{border-top:1px solid var(--line);padding:10px 0;gap:5px;min-width:0}.entry:last-child{padding-bottom:0}
.entry .title{min-width:0;flex:1;text-align:left;justify-content:start;overflow-wrap:anywhere}
.minor{background:none;border-color:transparent;color:var(--soft);padding:9px}
.entry .title.minor{padding-left:0;color:var(--ink)}.entry .title.active{color:var(--lime);opacity:1}
.entry strong{display:block;overflow-wrap:anywhere}.entry .sub{font-size:12px;display:block;overflow-wrap:anywhere}
.entry select{max-width:50%;min-width:0;text-overflow:ellipsis;font-size:14px}.entry .title:disabled{opacity:.62}
#notice{padding:12px;border-radius:12px;background:#2c3a29;margin-bottom:15px;overflow-wrap:anywhere}
#notice.error,.warn{background:#462e28;color:#ffccb9}.warn{padding:10px;border-radius:9px}
#projects:empty,#lamps:empty{display:none}#mapHelp{margin-bottom:12px}
footer{display:flex;justify-content:space-between;gap:12px;flex-wrap:wrap;margin-top:20px;color:#9097a1;font-size:12px}
@media(max-width:730px){.grid{grid-template-columns:minmax(0,1fr)}main{max-width:540px;padding:18px 13px 28px}header{margin-bottom:18px}section{padding:17px}.grid,.side{gap:13px}#stage{min-height:86px;margin:15px 0}.orb{width:35px}.settings{margin-top:16px;gap:8px}select{font-size:16px}}
</style></head><body>
<main>
<header><h1><span class="logo" aria-hidden="true"><b></b><b></b><b></b></span>LED Room</h1><div class="indicators">
<span class="tag" id="status">Connecting…</span>
<span id="clockStatus" role="status"><svg aria-hidden="true" viewBox="0 0 24 24"><circle cx="12" cy="12" r="9"/><path d="M12 6v6l4 2"/></svg><span id="clockText">Checking clock…</span></span>
</div></header>
<div id="notice" hidden role="status"></div>
<div class="grid">
<section>
<div class="row"><span class="eyebrow" id="mode">Player</span><span id="time">00:00</span></div>
<h2 id="name">Choose a project</h2><p id="meta">Upload a simulator JSON file to begin.</p>
<div id="stage" aria-label="Last sent colors"><p>Waiting for the controller…</p></div>
<div class="transport">
<button id="restart" aria-label="Restart" title="Restart" disabled><svg viewBox="0 0 24 24"><path d="M3 4v6h6M3.5 10a9 9 0 1 1 2 8"/></svg></button>
<button id="play" class="primary" disabled>Play</button>
<button id="stop" aria-label="Stop and switch off" title="Stop and switch off" disabled><svg viewBox="0 0 24 24"><rect x="5" y="5" width="14" height="14" rx="2"/></svg></button>
</div>
<div class="settings">
<div class="row"><label for="dim">Brightness</label><output for="dim" id="level">100%</output></div>
<input type="range" min="0" max="100" id="dim" value="100">
<div class="row"><label for="speed">Playback speed</label><select id="speed"></select></div>
<div class="row"><label for="interval">Rate limit per bulb</label><select id="interval"><option value="500">2 Hz</option><option value="200">5 Hz</option><option value="100" selected>10 Hz</option><option value="67">15 Hz</option><option value="50">20 Hz</option></select></div>
<p>The limit applies to each bulb. Lower rates can skip short flashes. Stop switches off assigned lamps used for playback.</p>
</div></section>
<div class="side">
<section>
<div class="heading"><h2>Projects</h2><button id="upload" disabled><svg viewBox="0 0 24 24"><path d="M12 16V3m-5 5 5-5 5 5M4 15v5h16v-5"/></svg>Upload</button></div>
<input id="file" type="file" accept=".json,application/json" hidden>
<p id="empty">Choose a room file up to 32 KB.</p>
<div id="projects"></div>
</section>
<section>
<div class="heading"><h2>Bulbs</h2><button id="scan" disabled><svg viewBox="0 0 24 24"><path d="M4 9a8.5 8.5 0 0 1 15-2l1 3m0-6v6h-6M20 15a8.5 8.5 0 0 1-15 2l-1-3m0 6v-6h6"/></svg><span>Scan</span></button></div>
<p id="mapHelp">Assign each lamp a virtual bulb number.</p><div id="lamps"></div>
<details style="margin-top:14px"><summary style="cursor:pointer">Adding AiDot bulbs</summary>
<p>Pair in the AiDot app, then run <code>tools/setup_aidot.py</code> on your computer to generate <code>AiDotConfig.h</code>. Rebuild and upload the sketch. Scan finds configured AiDot bulbs and nearby LIFX bulbs.</p></details>
</section></div></div>
<footer><span>Local playback · ESP32</span><span id="stats"></span></footer>
</main>
<script>
'use strict';
const $=id=>document.getElementById(id);
const el=(tag,cls,text)=>{const n=document.createElement(tag);n.className=cls;if(text!==undefined)n.textContent=text;return n};
let state, pending=false, reading=false, dirty=false, editing=false, lastProjects='', lastLamps='', lastStage='', clockAt=0, timer;
for(const n of [1,2,3,4,5,6,8,12,16,20,32,40]) $('speed').add(new Option(n/4+'×',n));
$('speed').value='4';
function message(text,bad=false){
  clearTimeout(timer); $('notice').textContent=text; $('notice').className=bad?'error':''; $('notice').hidden=false;
  if(!bad) timer=setTimeout(()=>$('notice').hidden=true,3500);
}
function icon(tag,title,path){
  const n=el(tag,'minor');n.title=title;n.setAttribute('aria-label',title);
  n.innerHTML='<svg viewBox="0 0 24 24"><path d="'+path+'"/></svg>';return n;
}
// Only the controller can confirm a successful sync. Keep background clock
// traffic independent of transport controls, uploads and the playback timer.
let clockRequested=true, clockPosting=false, clockRetryAt=0;
function clockIndicator(synced){
  const text=synced===true?'Clock synchronized':synced===false?'Using approximate time':'Clock unavailable';
  if($('clockText').textContent!==text)$('clockText').textContent=text;
  $('clockStatus').className=synced===true?'synced':synced===false?'approx':'';
}
async function syncClock(){
  if(document.hidden||clockPosting||performance.now()<clockRetryAt)return;
  clockPosting=true;clockRequested=false;
  try{
    const r=await fetch('/api/control?action=clock&value='+Date.now(),{
      method:'POST',headers:{'X-LED-Room':'1'},signal:AbortSignal.timeout(5000)
    });
    if(!r.ok)throw Error();
    refresh();
  }catch(e){
    // Retry from normal state polling, even if the first POST was lost.
    clockRequested=true;clockRetryAt=performance.now()+10000;
  }finally{clockPosting=false}
}
function draw(s){
  clockIndicator(s.clockSynced);
  if(clockRequested||s.clockSynced===false)syncClock();
  state=s;clockAt=performance.now();
  const stopped=s.mode==='stopped',playing=s.mode==='playing';
  const online=s.lamps.filter(l=>l.online);
  const used=online.filter(l=>l.track>0&&l.track<=s.tracks.length);
  $('status').className='tag live';$('status').textContent=online.length+' online';
  $('mode').textContent=s.mode;
  $('name').textContent=s.name||'Choose a project';
  $('meta').textContent=s.name?s.tracks.length+' virtual · '+used.length+' assigned and online':'Upload a simulator JSON file to begin.';
  $('stats').textContent=s.failures?'Network errors since boot · '+s.failures:'';
  $('scan').disabled=s.scanning;$('scan').lastElementChild.textContent=s.scanning?'Scanning…':'Scan';
  $('play').disabled=!playing&&!used.length;
  $('play').textContent=playing?'Pause':stopped?'Play':'Resume';
  $('restart').disabled=!used.length;$('stop').disabled=stopped;
  $('upload').disabled=!s.storage;
  if(!editing){$('dim').value=s.dim;$('level').textContent=s.dim+'%'}
  for(const id of ['speed','interval']) if(document.activeElement!==$(id)) $(id).value=s[id==='speed'?'speed4':id];
  const hint=!s.name?'Upload or select a project':!used.length?'Assign a lamp under Bulbs':stopped?'Ready to play':'';
  const sk=JSON.stringify([hint,used.map(l=>l.id)]);
  if(sk!==lastStage){
    lastStage=sk;$('stage').replaceChildren();
    if(hint)$('stage').append(el('p','',hint));
    else for(const l of used){const orb=el('div','orb');orb.title=l.label||l.id;$('stage').append(orb)}
  }
  if(!hint)used.forEach((l,i)=>$('stage').children[i].style.setProperty('--light',l.color));
  const pk=JSON.stringify([s.projects,s.name,stopped,s.storage]);
  if(pk!==lastProjects){
    lastProjects=pk;$('projects').replaceChildren();$('empty').hidden=!!s.projects.length;
    $('empty').textContent=s.storage?'Choose a room file up to 32 KB.':'Storage unavailable. Check LittleFS in Serial Monitor.';
    for(const name of s.projects){
      const row=el('div','entry'),on=name===s.name;
      const choose=el('button','title minor'+(on?' active':''),(on?'✓  ':'')+name);
      choose.disabled=!stopped||on;choose.onclick=()=>command('select',{name});
      const download=icon('a','Download '+name,'M12 3v13m-5-5 5 5 5-5M4 17v4h16v-4');
      download.href='/api/project?name='+name;download.download=name+'.json';
      const del=icon('button','Delete '+name,'M4 6h16M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7m4-7v7');
      del.disabled=!stopped;del.onclick=()=>{if(confirm('Delete '+name+' from this controller?'))command('delete',{name})};
      row.append(choose,download,del);$('projects').append(row);
    }
  }
  $('mapHelp').textContent=!s.lamps.length?'No bulbs found yet. Check power and Wi-Fi, then scan.':
    !stopped?'Stop playback to change projects or assignments.':'Assignments apply across projects. Unassigned lamps stay untouched.';
  const lk=JSON.stringify([stopped,s.groups,s.tracks,s.lamps.map(l=>[l.id,l.label,l.track,l.online,l.failed,l.authError,l.brand])]);
  if(lk!==lastLamps){
    lastLamps=lk;$('lamps').replaceChildren();
    for(const l of s.lamps){
      const row=el('div','entry'),label=el('div','title');
      const status=l.authError?'Login failed':!l.online?'Offline':l.failed?(l.brand==='AiDot'?'Command failed':'No power reply'):'Online';
      const identity=l.brand==='AiDot'?'AiDot · '+l.id.slice(-6):'LIFX · '+l.id;
      label.append(el('strong','',l.label||l.brand),el('span','sub',identity+' · '+status));
      const sel=el('select','');sel.setAttribute('aria-label','Assign '+(l.label||l.id));
      sel.add(new Option('Unassigned',0));
      s.tracks.forEach((group,i)=>sel.add(new Option((i+1)+' · '+s.groups[group],i+1)));
      if(l.track>s.tracks.length)sel.add(new Option(l.track+' · Unavailable',l.track));
      sel.value=l.track;sel.disabled=!stopped||(!s.name&&!l.track);
      sel.onchange=()=>command('map',{id:l.id,value:sel.value});
      row.append(label,sel);$('lamps').append(row);
    }
  }
  updateClock();
}
function updateClock(){
  if(!state)return;
  const sec=Math.floor((state.ms+(state.mode==='playing'?(performance.now()-clockAt)*state.speed4/4:0))/1000);
  $('time').textContent=[Math.floor(sec/60),sec%60].map(v=>String(v).padStart(2,'0')).join(':');
}
async function refresh(){
  if(reading||pending){dirty=true;return}
  reading=true;
  try{
    const r=await fetch('/api/state',{signal:AbortSignal.timeout(5000)});
    if(!r.ok)throw Error();
    const data=await r.json();if(!pending)draw(data);
  }catch(e){$('status').textContent='Reconnecting…';$('status').className='tag';clockIndicator()}
  finally{reading=false;if(dirty&&!pending){dirty=false;refresh()}}
}
async function send(path,body,ok){
  if(pending){message('Wait for the previous request.',true);lastLamps='';return}
  pending=true;$('notice').hidden=true;
  try {
    const headers={'X-LED-Room':'1'};
    if(body)headers['Content-Type']='application/json';
    const r=await fetch(path,{method:'POST',headers,body,signal:AbortSignal.timeout(15000)});
    if(!r.ok)throw Error(await r.text()||'The controller rejected the request.');
    if(ok)message(ok);
  }catch(e){lastLamps='';message(e.message,true)}
  finally{pending=false;editing=false;refresh()}
}
function command(action,args={}){return send('/api/control?'+new URLSearchParams({action,...args}))}
$('play').onclick=()=>command(state.mode==='playing'?'pause':'play');
for(const id of ['restart','stop','scan'])$(id).onclick=()=>command(id);
$('dim').oninput=()=>{editing=true;$('level').textContent=$('dim').value+'%'};
for(const id of ['dim','speed','interval'])$(id).onchange=()=>command(id,{value:$(id).value});
$('upload').onclick=()=>$('file').click();
$('file').onchange=async()=>{
  const file=$('file').files[0];if(!file)return;$('file').value='';
  if(!file.size||file.size>32768)return message('Choose a nonempty JSON file up to 32 KB.',true);
  const name=file.name.replace(/\.json$/i,'').replace(/[^A-Za-z0-9_-]/g,'-').slice(0,40)||'project';
  const exists=state.projects.includes(name);
  if(exists&&!confirm('Replace '+name+' on this controller?'))return;
  try{
    const bytes=await file.arrayBuffer();
    await send('/api/project?name='+name+(exists?'&replace=1':''),bytes,'Saved '+name);
  }catch(e){message('Unable to read the selected file.',true)}
};
function listen(){
  const ws=new WebSocket('ws://'+location.host+'/events');
  ws.onmessage=refresh;ws.onclose=()=>setTimeout(listen,5000);
}
refresh();listen();setInterval(updateClock,250);
setInterval(()=>{if(!document.hidden)refresh()},1500);
function resumePage(){
  if(document.hidden)return;
  clockRequested=true;clockRetryAt=0;refresh();
}
document.addEventListener('visibilitychange',resumePage);
window.addEventListener('pageshow',e=>{if(e.persisted)resumePage()});
</script></body></html>)LEDROOM";

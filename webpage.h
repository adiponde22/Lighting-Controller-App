#pragma once
#include <pgmspace.h>

// Web UI served from flash. Edit freely, then re-upload the sketch.
const char MAIN_page[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>CAE Lighting</title>
<style>
:root{
  --bg:#080c14; --card:#111a29; --line:#24344d; --btn:#1c2a40; --btn-line:#354966;
  --accent:#087ce5; --accent-line:#168cff; --text:#fff; --dim:#8492a6; --soft:#c5d4e8;
  --warn:#e0a030; --bad:#e5484d; --good:#3ecf8e;
}
*{box-sizing:border-box}
body{margin:0;padding:20px;background:var(--bg);color:var(--text);font-family:Arial,sans-serif}
.container{max-width:480px;margin:auto}
.header{text-align:center;padding:16px 0 10px}
.header h1{color:var(--accent-line);letter-spacing:4px;margin:0 0 5px}
.header p{color:var(--dim);letter-spacing:2px;font-size:12px;margin:0}
.status{display:flex;justify-content:center;align-items:center;gap:7px;font-size:12px;color:var(--dim);margin-top:10px}
.dot{width:9px;height:9px;border-radius:50%;background:var(--dim)}
.dot.ok{background:var(--good)} .dot.bad{background:var(--bad)}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:18px;margin-bottom:15px}
h2{font-size:15px;color:#8dbfff;margin:0 0 12px;display:flex;justify-content:space-between;align-items:baseline}
h2 .value{color:var(--accent-line);font-weight:bold}
button{background:var(--btn);color:var(--text);border:1px solid var(--btn-line);padding:12px;border-radius:9px;cursor:pointer;font-size:14px}
button:disabled{opacity:.4;cursor:default}
button.active{background:var(--accent);border-color:var(--accent-line)}
button:active:not(:disabled){opacity:.7}
button:focus-visible,input:focus-visible,select:focus-visible{outline:2px solid #8dbfff;outline-offset:2px}
.master{width:100%;font-size:17px;font-weight:bold;padding:17px}
.master.on{background:var(--accent);border-color:var(--accent-line)}
.master.off{background:#5c2630;border-color:#7a3340}
.slider{width:100%;accent-color:var(--accent-line)}
.note{color:var(--dim);font-size:12px;margin:10px 0 0;line-height:1.4}
.note.warn{color:var(--warn)}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:9px}
.grid3{display:grid;grid-template-columns:repeat(3,1fr);gap:9px}
.chips{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:14px}
.chips button{padding:9px 14px;border-radius:20px;font-size:13px}
.swatches{display:flex;gap:10px;flex-wrap:wrap;margin-bottom:14px}
.swatch{width:46px;height:46px;border-radius:50%;padding:0;border:2px solid var(--btn-line)}
.swatch.active{border-color:#fff;box-shadow:0 0 0 2px var(--accent-line)}
.pickers{display:flex;gap:22px}
.picker{display:flex;align-items:center;gap:10px;font-size:13px;color:var(--soft)}
input[type=color]{width:56px;height:42px;border:none;background:transparent;cursor:pointer;padding:0}
.row{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-top:14px;color:var(--soft);font-size:13px}
.lbl{display:flex;justify-content:space-between;margin-bottom:7px;color:var(--soft);font-size:13px}
.lbl .value{color:var(--accent-line);font-weight:bold}
.stepper{display:flex;align-items:center;gap:12px}
.stepper button{width:42px;height:38px;padding:0;font-size:22px;line-height:1}
#headsValue{min-width:22px;text-align:center;color:var(--accent-line);font-size:17px;font-weight:bold}
.slot{display:flex;align-items:center;gap:8px;margin-bottom:8px}
.slot span{flex:1;font-size:14px;color:var(--soft)}
.slot button{padding:9px 12px;font-size:13px}
.setrow{display:grid;grid-template-columns:1fr 110px 80px;gap:8px;align-items:center;margin-bottom:8px;font-size:13px;color:var(--soft)}
select,input[type=number],input[type=password]{width:100%;background:var(--bg);color:var(--text);border:1px solid var(--btn-line);border-radius:9px;padding:10px;font-size:14px}
input[type=password]{padding:12px;margin-bottom:10px}
.footer{text-align:center;color:#52627a;font-size:11px;padding:16px}
.hidden{display:none!important}
</style>
</head>
<body>
<div class="container">

  <div class="header">
    <h1>CAE LIGHTING</h1>
    <p>GLOBAL 6000</p>
    <div class="status"><span id="dot" class="dot"></span><span id="dotText">Connecting…</span></div>
  </div>

  <div class="card">
    <button id="master" class="master on" onclick="patch({master:!S.master})">Lighting on</button>
  </div>

  <div class="card">
    <h2>Brightness <span class="value" id="briValue">0%</span></h2>
    <input class="slider" id="bri" type="range" min="0" max="100" value="40"
      oninput="patch({brightness:+this.value})">
    <p class="note" id="power"></p>
    <p class="note warn hidden" id="capNote">Brightness is held lower after an unexpected restart. Move the slider to release it.</p>
  </div>

  <div class="card hidden" id="noZones">
    <h2>No zones set up</h2>
    <p class="note" style="margin:0">Choose a pin and LED count for at least one zone in Zone setup below.</p>
  </div>

  <div id="zoneUI">
    <div class="card">
      <h2>Zones <span class="value" id="targetNote"></span></h2>
      <div class="chips" id="chips"></div>
      <button id="zoneOn" style="width:100%" onclick="toggleZoneOn()">Zone on</button>
      <div class="row" style="display:block">
        <div class="lbl"><label for="level">Zone level</label><span class="value" id="levelValue"></span></div>
        <input class="slider" id="level" type="range" min="0" max="100"
          oninput="patchZ({level:+this.value})">
      </div>
      <p class="note">Level trims a zone below the main brightness. It can never raise it.</p>
    </div>

    <div class="card">
      <h2>Color</h2>
      <div class="swatches" id="swatches"></div>
      <div class="pickers">
        <label class="picker">Main <input type="color" id="c1" oninput="patchZ({color:this.value})"></label>
        <label class="picker">Background <input type="color" id="c2" oninput="patchZ({color2:this.value})"></label>
      </div>
      <p class="note">Background is the color between the moving lights. Leave it black for a plain fade.</p>
    </div>

    <div class="card">
      <h2>Effect</h2>
      <div class="grid3" id="effects"></div>

      <div id="speedRow" class="row" style="display:block">
        <div class="lbl"><label for="speed">Speed</label><span class="value" id="speedValue"></span></div>
        <input class="slider" id="speed" type="range" min="1" max="100"
          oninput="patchZ({speeds:{[ref().effect]:+this.value}})">
      </div>

      <div id="headsRow" class="row">
        <span id="headsLabel">Number of heads</span>
        <div class="stepper">
          <button type="button" aria-label="Fewer" onclick="stepHeads(-1)">−</button>
          <span id="headsValue">1</span>
          <button type="button" aria-label="More" onclick="stepHeads(1)">+</button>
        </div>
      </div>

      <div id="dirRow" class="grid2" style="margin-top:14px">
        <button id="reverse" onclick="patchZ({reverse:!ref().reverse})">Reverse</button>
        <button id="mirror" onclick="patchZ({mirror:!ref().mirror})">Mirror</button>
      </div>
    </div>
  </div>

  <div class="card">
    <h2>Scenes</h2>
    <div id="slots"></div>
    <p class="note">A scene saves every zone's color, effect, speed, level and on/off. Brightness is never changed by loading one.</p>
  </div>

  <div class="card">
    <h2>Zone setup</h2>
    <div id="setupRows"></div>
    <button style="width:100%;margin-top:6px" onclick="applySetup()">Apply and restart</button>
    <p class="note" id="setupMsg"></p>
    <p class="note">Each strip needs its own data pin. Set a zone to 0 LEDs to switch it off. Join the grounds of every supply to the controller, and power each strip from its own supply or a properly fused feed.</p>
  </div>

  <div class="card">
    <h2>Wi-Fi password</h2>
    <p class="note warn hidden" id="pwWarn" style="margin:0 0 10px">This unit still uses the factory password. Anyone nearby can control the lights. Set your own below.</p>
    <input type="password" id="pw" placeholder="New password (8–63 characters)" autocomplete="new-password">
    <button style="width:100%" onclick="savePassword()">Save and restart</button>
    <p class="note" id="pwMsg"></p>
  </div>

  <div class="footer">CAE Lighting System · Global 6000</div>
</div>

<script>
const FX=[["solid","Solid"],["comet","Comet"],["waterfall","Waterfall"],["breathe","Breathe"],["rainbow","Rainbow"],["scanner","Scanner"],["twinkle","Twinkle"]];
const SWATCHES=[["CAE blue","#0088ff"],["White","#ffffff"],["Night","#001a40"],["Showroom","#ffc896"],["Demo","#00ffff"]];
const SEND_GAP=80;

let S=null, pending=null, inflight=false, timer=null, lastSend=0, dragging=false;
let armedSlot=-1, armTimer=null, target="all", setupBuilt=false;
const $=id=>document.getElementById(id);

// ---- zone helpers -------------------------------------------------
const active=()=>S.order.filter(n=>S.zones[n].count>0);
const targets=()=>target==="all"?active():[target];
function ref(){ return S.zones[target==="all"?active()[0]:target]; }
function patchZ(fields){
  const p={zones:{}};
  targets().forEach(n=>{p.zones[n]=JSON.parse(JSON.stringify(fields));});
  patch(p);
}
function setTarget(t){ target=t; render(); }
function toggleZoneOn(){
  const anyOn=targets().some(n=>S.zones[n].on);
  patchZ({on:!anyOn});
}
function stepHeads(d){
  const n=Math.max(1,Math.min(12,(ref().heads||1)+d));
  if(n!==ref().heads) patchZ({heads:n});
}

// ---- networking ---------------------------------------------------
function merge(t,s){
  for(const k in s){
    if(s[k]&&typeof s[k]==="object"&&!Array.isArray(s[k])) t[k]=merge(t[k]&&typeof t[k]==="object"?t[k]:{},s[k]);
    else t[k]=s[k];
  }
  return t;
}
async function http(path,body){
  const opt=body===undefined?{cache:"no-store"}:{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(body)};
  const r=await fetch(path,opt);
  if(!r.ok) throw new Error(r.status);
  return r.json();
}
function setOnline(ok){
  $("dot").className="dot "+(ok?"ok":"bad");
  $("dotText").textContent=ok?"Connected":"Disconnected. Check that your phone is on the lighting Wi-Fi.";
  if(!ok) setupBuilt=false;   // rebuild the setup form with fresh values after a reconnect
}
// Optimistic update + coalesced sending: at most one request in flight,
// at most one every SEND_GAP ms, and only the newest values are sent.
function patch(p){
  if(!S) return;
  merge(S,p);
  pending=merge(pending||{},p);
  render();
  schedule();
}
function schedule(){
  if(timer||inflight) return;
  timer=setTimeout(flush,Math.max(0,SEND_GAP-(Date.now()-lastSend)));
}
async function flush(){
  timer=null;
  if(!pending) return;
  const body=pending; pending=null; inflight=true; lastSend=Date.now();
  try{
    const r=await http("/api/set",body);
    setOnline(true);
    if(!pending&&!dragging){S=r;render();}
  }catch(e){ setOnline(false); }
  inflight=false;
  if(pending) schedule();
}
async function poll(){
  if(inflight||pending||dragging) return;
  try{
    const r=await http("/api/status");
    setOnline(true);
    if(!pending&&!dragging&&!inflight){S=r;render();}
  }catch(e){ setOnline(false); }
}

// ---- scenes, setup, password -------------------------------------
async function slotAction(op,slot){
  if(op==="save"&&S.slots[slot]&&armedSlot!==slot){
    armedSlot=slot; render();
    clearTimeout(armTimer);
    armTimer=setTimeout(()=>{armedSlot=-1;render();},3000);
    return;
  }
  armedSlot=-1;
  try{ S=await http("/api/slot",{op,slot}); setOnline(true); }catch(e){ setOnline(false); }
  render();
}

async function applySetup(){
  const zones={};
  S.order.forEach(n=>{
    const c=parseInt($("cnt_"+n).value,10);
    zones[n]={pin:+$("pin_"+n).value,count:Math.max(0,Math.min(S.maxZoneLeds,isNaN(c)?0:c))};
  });
  $("setupMsg").textContent="Saving…";
  try{
    const r=await fetch("/api/zonesetup",{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify({zones})});
    const j=await r.json();
    if(!r.ok){ $("setupMsg").textContent=(j.error||"Could not save")+"."; return; }
    $("setupMsg").textContent=j.restart?"Saved. The controller is restarting. This page reconnects on its own.":"No changes to apply.";
  }catch(e){ $("setupMsg").textContent="Could not reach the controller."; }
}

async function savePassword(){
  const v=$("pw").value;
  if(v.length<8||v.length>63){ $("pwMsg").textContent="Use 8 to 63 characters."; return; }
  try{
    await http("/api/wifi",{password:v});
    $("pwMsg").textContent="Saved. The controller is restarting. Reconnect to the lighting Wi-Fi with the new password.";
    $("pw").value="";
  }catch(e){ $("pwMsg").textContent="Could not save. Try again."; }
}

function buildSetup(){
  $("setupRows").innerHTML=S.order.map(n=>{
    const z=S.zones[n];
    const opts=S.pins.map(p=>`<option value="${p}"${p===z.pin?" selected":""}>GPIO ${p}</option>`).join("");
    return `<div class="setrow"><span>${z.label}</span>
      <select id="pin_${n}" aria-label="${z.label} pin">${opts}</select>
      <input type="number" id="cnt_${n}" min="0" max="${S.maxZoneLeds}" value="${z.count}" inputmode="numeric" aria-label="${z.label} LED count"></div>`;
  }).join("")+`<p class="note" style="margin:0 0 8px">Pin, then number of LEDs (up to ${S.maxZoneLeds} per zone, ${S.maxTotalLeds} in total).</p>`;
  setupBuilt=true;
}

// ---- rendering ----------------------------------------------------
function render(){
  if(!S) return;
  const m=$("master");
  m.textContent=S.master?"Lighting on":"Lighting off";
  m.className="master "+(S.master?"on":"off");

  $("briValue").textContent=S.brightness+"%";
  if(!dragging) $("bri").value=S.brightness;
  $("power").textContent="Estimated draw "+(S.ma/1000).toFixed(1)+" A of "+(S.maxMa/1000).toFixed(1)+" A allowed"+(S.limited?" (limited to protect the supply)":"");
  $("capNote").classList.toggle("hidden",!S.capped);

  const act=active();
  $("noZones").classList.toggle("hidden",act.length>0);
  $("zoneUI").classList.toggle("hidden",act.length===0);
  if(target!=="all"&&!act.includes(target)) target="all";

  if(act.length>0){
    const z=ref();
    const many=act.length>1;
    $("chips").classList.toggle("hidden",!many);
    $("chips").innerHTML=many?[["all","All zones"],...act.map(n=>[n,S.zones[n].label])].map(([k,l])=>
      `<button class="${k===target?"active":""}" onclick="setTarget('${k}')">${l}</button>`).join(""):"";
    $("targetNote").textContent=many&&target==="all"?"editing all "+act.length:"";

    const anyOn=targets().some(n=>S.zones[n].on);
    const zl=target==="all"&&many?"All zones":z.label;
    $("zoneOn").textContent=zl+(anyOn?" on":" off");
    $("zoneOn").classList.toggle("active",anyOn);
    $("levelValue").textContent=z.level+"%";
    if(!dragging) $("level").value=z.level;

    document.querySelectorAll(".swatch").forEach(b=>b.classList.toggle("active",b.dataset.c===z.color));
    if(document.activeElement!==$("c1")) $("c1").value=z.color;
    if(document.activeElement!==$("c2")) $("c2").value=z.color2;

    document.querySelectorAll("#effects button").forEach(b=>b.classList.toggle("active",b.dataset.fx===z.effect));
    const solid=z.effect==="solid", still=solid||z.effect==="breathe";
    $("speedRow").classList.toggle("hidden",solid);
    $("speedValue").textContent=(z.speeds[z.effect]||0)+"%";
    if(!dragging) $("speed").value=z.speeds[z.effect]||50;
    const multi=["comet","waterfall","twinkle"].includes(z.effect);
    $("headsRow").classList.toggle("hidden",!multi);
    $("headsLabel").textContent=z.effect==="twinkle"?"Sparkles at once":"Number of heads";
    $("headsValue").textContent=z.heads;
    $("dirRow").classList.toggle("hidden",still);
    $("reverse").classList.toggle("active",z.reverse);
    $("mirror").classList.toggle("active",z.mirror);
  }

  $("slots").innerHTML=S.slots.map((used,i)=>
    `<div class="slot"><span>Scene ${i+1}${used?"":" (empty)"}</span>
      <button ${used?"":"disabled"} onclick="slotAction('load',${i})">Load</button>
      <button onclick="slotAction('save',${i})">${armedSlot===i?"Tap to overwrite":"Save"}</button>
      <button ${used?"":"disabled"} onclick="slotAction('clear',${i})" aria-label="Clear scene ${i+1}">Clear</button></div>`).join("");

  if(!setupBuilt&&!document.activeElement.closest?.("#setupRows")) buildSetup();
  $("pwWarn").classList.toggle("hidden",!S.defaultPassword);
}

function init(){
  $("swatches").innerHTML=SWATCHES.map(([n,c])=>
    `<button class="swatch" data-c="${c}" style="background:${c}" aria-label="${n}" title="${n}" onclick="patchZ({color:'${c}'})"></button>`).join("");
  $("effects").innerHTML=FX.map(([k,n])=>
    `<button data-fx="${k}" onclick="patchZ({effect:'${k}'})">${n}</button>`).join("");
  document.addEventListener("pointerdown",e=>{ if(e.target.type==="range") dragging=true; });
  const release=()=>{ if(dragging){ dragging=false; setTimeout(poll,300); } };
  window.addEventListener("pointerup",release);
  window.addEventListener("pointercancel",release);
  setInterval(poll,3000);
  poll();
}
window.onload=init;
</script>
</body>
</html>
)rawliteral";

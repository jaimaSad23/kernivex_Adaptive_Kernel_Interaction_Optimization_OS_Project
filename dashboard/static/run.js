"use strict";
// Wrapped in a function: app.js also declares top-level names such as $, and two classic
// scripts share one global scope, so a second top-level "const $" stops this script from running.
(()=>{
const $=id=>document.getElementById(id);
const modes=["static","fixed","queue-adaptive","drab","threshold-migration","camo","independent","jaco","predictive","jaco-x"];
const lists={r_mode:modes,r_transport:["pipe","socket","shm"],r_workload:["steady","bursty","mixed","alternating","deadline","slow-consumer"],
 r_contention:["none","cpu","memory"],r_ablation:["none","no-depth","no-notify","no-uncertainty","no-prediction","no-migration","no-hysteresis"]};
for(const [id,values] of Object.entries(lists))$(id).replaceChildren(...values.map(v=>{const o=document.createElement("option");o.value=v;o.textContent=v;return o;}));
$("r_mode").value="fixed";
const num=v=>typeof v==="number"?v.toLocaleString(undefined,{maximumFractionDigits:2}):"—";
let timer=null;
function syncKind(){
 const demo=$("r_kind").value==="demo";
 for(const e of document.querySelectorAll(".bench-only"))e.hidden=demo;
 $("r_messages_label").hidden=demo;$("r_lines_label").hidden=!demo;
}
function body(){
 const demo=$("r_kind").value==="demo";
 const b={kind:$("r_kind").value,mode:$("r_mode").value,transport:$("r_transport").value,contention:$("r_contention").value,ablation:$("r_ablation").value,
  batch:Number($("r_batch").value),max_wait_us:Number($("r_max_wait_us").value),seed:Number($("r_seed").value)};
 if(demo)b.lines=Number($("r_lines").value);else{b.messages=Number($("r_messages").value);b.size=Number($("r_size").value);b.workload=$("r_workload").value;}
 return b;
}
function row(tbody,item){
 const r=tbody.insertRow(),res=item.result||{},req=item.request||{};
 const cells=["#"+item.id,item.kind==="demo"?"demo":"benchmark",req.mode+" / "+req.transport+(req.contention&&req.contention!=="none"?" / "+req.contention:""),
  item.state+(item.error?" — "+item.error:""),num(res.p50),num(res.p99),num(res.throughput_msgs_per_s??res.throughput_lines_per_s),num(res.elapsed_s),
  res.migrations===undefined||res.migrations===null?"—":res.migrations,item.state==="done"?(res.integrity_ok?"verified":"FAILED"):"—"];
 for(const c of cells)r.insertCell().textContent=c;
}
function show(s){
 const running=s.state==="running";
 $("r_start").disabled=running;$("r_cancel").disabled=!running;
 $("r_status").textContent=running?"Running run #"+s.id+"… (the native program is measuring; please do not use the laptop heavily)":
  s.state==="idle"?"Idle.":"Last run #"+s.id+": "+s.state+(s.error?" — "+s.error:"");
 const tbody=$("r_history");tbody.replaceChildren();
 if(running)row(tbody,s);
 for(const h of s.history||[])row(tbody,h);
 if(running&&!timer)timer=setInterval(poll,1000);
 if(!running&&timer){clearInterval(timer);timer=null;}
}
async function poll(){
 try{const r=await fetch("/api/run");if(r.ok)show(await r.json());}catch(e){$("r_status").textContent="Dashboard not reachable.";}
}
async function post(url,payload){
 const r=await fetch(url,{method:"POST",headers:{"Content-Type":"application/json","X-Kernivex-Request":"1"},body:JSON.stringify(payload||{})});
 return {ok:r.ok,data:await r.json().catch(()=>({}))};
}
$("runform").addEventListener("submit",async e=>{
 e.preventDefault();
 const r=await post("/api/run",body());
 if(!r.ok){$("r_status").textContent="Not started: "+(r.data.error||"request refused");return;}
 show(r.data);
});
$("r_cancel").addEventListener("click",async()=>{await post("/api/run/cancel");poll();});
$("r_kind").addEventListener("change",syncKind);
syncKind();poll();
})();

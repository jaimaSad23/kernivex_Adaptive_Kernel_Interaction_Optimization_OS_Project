"use strict";
const $=id=>document.getElementById(id);
const labels={p50_us:"P50 latency (µs)",p95_us:"P95 latency (µs)",p99_us:"P99 latency (µs)",max_us:"Maximum latency (µs)",throughput_msgs_s:"Throughput (msg/s)",miss_pct:"Deadline misses (%)",cpu_ms:"CPU time (ms)",buffer_peak_bytes:"Buffer peak (bytes)",submissions_per_msg:"Submissions / message",notifications_per_msg:"Notifications / message",win32_calls_per_msg:"Selected Win32 calls / message",migrations:"Migrations",rollbacks:"Rollbacks",migration_pause_us:"Migration pause (µs)",controller_us:"Controller overhead (µs)",feedback_us:"Feedback overhead (µs)",forecast_mae_msgs_s:"Forecast MAE (msg/s)",forecast_coverage:"Forecast coverage (fraction)"};
let data;
const fmt=v=>typeof v==="number"?v.toLocaleString(undefined,{maximumFractionDigits:3}):"Unavailable";
const unique=a=>[...new Set(a)];
function options(id,values,display=x=>x,preferred){
 const s=$(id);s.replaceChildren(...values.map(v=>{const o=document.createElement("option");o.value=v;o.textContent=display(v);return o;}));
 if(values.map(String).includes(String(preferred)))s.value=preferred;
}
function cell(row,text,cls){const e=row.insertCell();e.textContent=text;if(cls)e.className=cls;}
function svg(tag,attrs){const el=document.createElementNS("http://www.w3.org/2000/svg",tag);for(const [k,v] of Object.entries(attrs))el.setAttribute(k,String(v));return el;}
function render(){
 const w=$("workload").value,s=Number($("size").value),m=$("metric").value;
 const groups=data.groups.filter(g=>g.workload===w&&g.size===s&&g.metric===m).sort((a,b)=>a.median-b.median);
 const chart=$("chart");chart.replaceChildren();$("axislabel").textContent=labels[m]||m;
 const max=Math.max(1,...groups.map(g=>Math.max(g.median,g.q3)));
 for(const g of groups){
  const row=document.createElement("div");row.className="bar-row";
  const name=document.createElement("span");name.className="name";name.textContent=g.variant;
  const graphic=svg("svg",{class:"bar-svg",viewBox:"0 0 600 24",preserveAspectRatio:"none",role:"img","aria-label":g.variant+" median "+fmt(g.median)+", IQR "+fmt(g.q1)+" to "+fmt(g.q3)});
  const x=v=>600*v/max;
  graphic.append(svg("rect",{x:0,y:5,width:600,height:14,rx:3,fill:"#202e3a"}),svg("rect",{x:0,y:5,width:x(g.median),height:14,rx:3,fill:g.variant==="jaco-x"?"#51dfb5":"#6baeea"}),svg("line",{x1:x(g.q1),x2:x(g.q3),y1:12,y2:12,stroke:"#f2f6fa","stroke-width":2}));
  for(const q of [g.q1,g.q3])graphic.append(svg("line",{x1:x(q),x2:x(q),y1:7,y2:17,stroke:"#f2f6fa","stroke-width":2}));
  const v=document.createElement("span");v.className="value";v.textContent=fmt(g.median);v.title="n="+g.n+"; IQR "+fmt(g.q1)+" – "+fmt(g.q3);
  row.append(name,graphic,v);chart.append(row);
 }
 if(!groups.length)chart.textContent="No measured values for this selection.";
 const tbody=$("pairs");tbody.replaceChildren();
 for(const p of data.paired_p99.filter(p=>p.workload===w&&p.size===s)){
  const row=tbody.insertRow();cell(row,p.treatment);cell(row,p.baseline);cell(row,p.n);cell(row,fmt(p.median_p99_delta_us));
  const known=typeof p.ci95_low==="number"&&typeof p.ci95_high==="number";
  cell(row,known?fmt(p.ci95_low)+" to "+fmt(p.ci95_high):"Unavailable");
  const label=!known?"Insufficient pairs":p.ci95_high<0?"Lower P99":p.ci95_low>0?"Higher P99":"Includes zero";
  cell(row,label,!known||label==="Includes zero"?"uncertain":label==="Lower P99"?"negative":"positive");
 }
 if(!tbody.rows.length){const td=tbody.insertRow().insertCell();td.colSpan=6;td.textContent="No paired comparisons for this selection.";}
}
async function load(){
 try{
  const res=await fetch("/api/results/"+encodeURIComponent($("experiment").value));
  if(!res.ok)throw Error("Cannot load selected summary.");
  data=await res.json();
  $("accepted").textContent=data.accepted+" / "+data.expected;
  $("workloads").textContent=unique(data.groups.map(g=>g.workload)).length;
  $("policies").textContent=unique(data.groups.map(g=>g.variant)).length;
  options("workload",unique(data.groups.map(g=>g.workload)).sort(),x=>x,"alternating");
  options("size",unique(data.groups.map(g=>g.size)).sort((a,b)=>a-b),x=>x+" B",256);
  options("metric",unique(data.groups.map(g=>g.metric)),x=>labels[x]||x,"p99_us");
  const meta=$("meta");meta.replaceChildren();
  for(const [k,v] of Object.entries({"Profile":data.profile,"Power mode":data.power_mode,"Warm-up":data.warmup,"Rejected / missing":(data.issues||[]).length,"Calibration SHA-256":data.calibration_sha256,"Executable SHA-256":data.executable_sha256})){
   const dt=document.createElement("dt"),dd=document.createElement("dd");dt.textContent=k;dd.textContent=v??"Unavailable";meta.append(dt,dd);
  }
  $("status").textContent=data.complete?"Complete experiment · all planned runs accepted":"Incomplete experiment · consult summary.json for exclusions";
  $("content").hidden=false;render();
 }catch(e){$("content").hidden=true;$("status").textContent=e.message;}
}
async function init(){
 try{
  const r=await fetch("/api/results");if(!r.ok)throw Error("Unable to load experiment list.");
  const a=await r.json();if(!a.length){$("status").textContent="No curated summary.json files found. Run the M18 analyzer first.";return;}
  const sorted=a.sort((a,b)=>Number(b.profile==="standard"&&b.complete)-Number(a.profile==="standard"&&a.complete)||b.name.localeCompare(a.name));
  options("experiment",sorted.map(v=>v.name),name=>{const item=sorted.find(x=>x.name===name);return name+" · "+item.accepted+"/"+item.expected;});
  await load();
 }catch(e){$("status").textContent=e.message;}
}
$("experiment").addEventListener("change",load);
for(const id of ["workload","size","metric"])$(id).addEventListener("change",render);
init();

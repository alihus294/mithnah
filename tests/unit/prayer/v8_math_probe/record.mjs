import fs from 'node:fs';
const G=new URL('../../../../tools/golden/gen-prayer.mjs', import.meta.url).href;
const m = await import(G);
const { adhan, CITIES, civilDates, adhanDate } = m;
const names=['sin','cos','tan','asin','acos','atan','atan2','pow'];
const orig={}; for(const n of names) orig[n]=Math[n];
const seen=new Map();
const buf=[];
names.forEach((n,i)=>{ Math[n]=function(a,b){ const r=orig[n](a,b); const k=i+'|'+a+'|'+b; if(!seen.has(k)){seen.set(k,1); buf.push(i,a,b===undefined?0:b,r);} return r; }; });
const methods=['Jafari','MoonsightingCommittee','QatifShia','MuslimWorldLeague'];
const dates=civilDates();
for (const id of methods){ const mm=m.LEGACY_METHODS.METHODS.find(x=>x.id===id);
 for(const c of CITIES) for(const d of dates) for (const mad of [adhan.Madhab.Shafi, adhan.Madhab.Hanafi]){
  const p=mm.factory(); p.madhab=mad; new adhan.PrayerTimes(new adhan.Coordinates(c.lat,c.lng), adhanDate(d), p);} }
// qibla
for(const c of CITIES) adhan.Qibla(new adhan.Coordinates(c.lat,c.lng));
for(const n of names) Math[n]=orig[n];
// dense sweeps
for(let i=0;i<200000;i++){ const x=(Math.random()*4-2)*Math.PI; buf.push(0,x,0,Math.sin(x),1,x,0,Math.cos(x),2,x/2.1,0,Math.tan(x/2.1),5,x*3,0,Math.atan(x*3)); const y=Math.random()*2-1; buf.push(3,y,0,Math.asin(y),4,y,0,Math.acos(y),6,y,x,Math.atan2(y,x)); const T=Math.random()*0.1+0.2; buf.push(7,T,2,Math.pow(T,2),7,T,3,Math.pow(T,3)); }
fs.writeFileSync('cases.bin', Buffer.from(new Float64Array(buf).buffer));
console.log('records', buf.length/4, 'unique-recorded', seen.size);

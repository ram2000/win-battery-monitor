const $=id=>document.getElementById(id);
const q=selector=>document.querySelector(selector);
const qa=selector=>[...document.querySelectorAll(selector)];
const set=(id,text)=>{$(id).textContent=text};
const show=(id,b)=>{$(id).toggleAttribute('hidden',!b)};
const make=(tag,text,cls)=>{
 const n=document.createElement(tag);
 if(text!=null)n.textContent=text;
 if(cls)n.className=cls;
 return n;
};
function icon(name,cls=''){
 const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
 const use=document.createElementNS(svg.namespaceURI,'use');
 use.setAttribute('href','#'+name);svg.setAttribute('class','icon '+cls);svg.setAttribute('aria-hidden','true');
 svg.append(use);return svg;
}
function grid(id,pairs){
 $(id).replaceChildren(...pairs.map(([label,value])=>{
  const line=make('div');line.append(make('dt',label),make('dd',value??'–'));return line;
 }));
}
const fmt=(v,n=1)=>v==null?'–':v.toLocaleString('de-DE',{maximumFractionDigits:n});
const pct=v=>v==null?'–':fmt(v)+' %';
const wh=v=>v==null?'–':fmt(v/1000,2)+' Wh';
const watt=v=>v==null?'–':fmt(v/1000,2)+' W';
const bytes=v=>v>=1048576?fmt(v/1048576,2)+' MB':fmt(v/1024)+' KB';
const pad=n=>String(n).padStart(2,'0');
const hm=t=>{const d=new Date(t);return pad(d.getHours())+':'+pad(d.getMinutes())};
const clockTime=t=>hm(t)+':'+pad(new Date(t).getSeconds());
const shortTime=(a,b)=>b-a<minute?Math.max(1,Math.round((b-a)/1000))+' s':elapsed(a,b);
const dateKey=t=>{const d=new Date(t);return d.getFullYear()+'-'+pad(d.getMonth()+1)+'-'+pad(d.getDate())};
const localInput=t=>dateKey(t)+'T'+hm(t);
const dayName=(t,year=false)=>new Date(t).toLocaleDateString('de-DE',{day:'numeric',month:'short',year:year?'numeric':undefined});
const dateTime=t=>dayName(t,true)+' · '+hm(t);
const startDay=(key,offset=0)=>{const d=new Date(key+'T00:00');d.setDate(d.getDate()+offset);return +d};
const duration=m=>m==null?'–':m<1?'< 1 min':m>=60?Math.floor(m/60)+' h'+(m%60?' '+Math.floor(m%60)+' min':''):Math.floor(m)+' min';
const timeout=s=>s==null?'–':s===0?'Nie':s<60?s+' s':duration(s/60);
const elapsed=(from,to)=>duration(Math.floor((to-from)/60000));
const minute=60000,hour=60*minute,day=24*hour,missing='Nicht gemeldet';
const stable=r=>r?.eta_source==='stable_target';
const observedState=r=>stable(r)?'held':r?.state;
const stateName=r=>stable(r)?'Am Ladeziel':r?({charging:'Wird geladen',discharging:'Akkubetrieb',plugged:'Netzbetrieb',idle:'Ruhezustand des Akkus',
 transition:r.ac?'Netzteil verbunden':'Netzteil getrennt',unknown:'Kein Akkusignal'}[r.state]||'Unbekannt'):'Keine Messung';
const has=(r,k)=>!!r?.events?.split('|').includes(k);
const capText=r=>({user:'bestätigt',inferred:'vermutet',conflict:'Ziel überschritten',unknown:'unbekannt'}[r?.target_source]||'unbekannt');
const limit=r=>r?.target==null?(r?.target_source==='conflict'?'Prüfung nötig':'Unbekannt'):pct(r.target)+' · '+capText(r);
const goalHeld=r=>r?.target!=null&&r.ac===1&&r.state==='plugged'&&r.pct!=null&&r.pct>=r.target-1;
const effective=r=>['Energie sparen','Höhere Effizienz','Ausbalanciert','Hohe Leistung','Beste Leistung','Spielmodus','Mixed Reality'][r.effective_mode]||missing;
const boost=m=>['Aus','Aktiv','Aggressiv','Effizient','Effizient aggressiv','Aggressiv bis garantiert','Effizient bis garantiert'][m]??(m==null?'–':'Stufe '+m);
const plan=r=>r?.plan||({balanced:'Ausbalanciert',power_saver:'Energiesparen',high_performance:'Höchstleistung'}[r?.plan_id]??missing);
const etaText=r=>({stable_target:'Ladestand stabil',near_target:'Ladeziel im Rundungsbereich',settling:'Nach Netzwechsel ausgesetzt',rolling:'Geglättete Leistung der letzten zehn Minuten',instant:'Momentanleistung',windows:'Windows-Prognose'}[r?.eta_source]||'–');
const speed=r=>r?.state==='charging'?'Ladeleistung':r?.state==='discharging'?'Entladeleistung':'Akkuleistung';
const delta=(a,b)=>a==null||b==null?'':(b>a?'+':'')+fmt(b-a)+' Prozentpunkte';
const isBreak=(a,b)=>!a||!b||a.origin!=='monitor'||b.origin!=='monitor'||has(b,'gap')||has(b,'resume')||
  has(b,'start')||has(a,'suspend')||has(a,'stop')||b.ts-a.until>16*minute;
let seq=0,noticeTimer;
const calls=new Map(),native=window.chrome?.webview;
native?.addEventListener('message',e=>{
 const {id,error,data}=e.data,waiting=calls.get(id);if(!waiting)return;
 clearTimeout(waiting.timer);calls.delete(id);
 if(error)waiting.reject(new Error(error));else waiting.resolve(data);
});
function request(op,...args){
 return new Promise((resolve,reject)=>{
  if(!native){reject(new Error('Bitte Win Battery Monitor über das Taskleistensymbol öffnen.'));return}
  const id=++seq;
  const timer=setTimeout(()=>{calls.delete(id);reject(new Error('Die lokale Auswertung antwortet nicht.'))},5*60000);
  calls.set(id,{resolve,reject,timer});native.postMessage([id,op,...args].join('|'));
 });
}
function notice(msg,delay=5300){
 clearTimeout(noticeTimer);set('notice',msg);show('notice',true);
 noticeTimer=setTimeout(()=>show('notice',false),delay);
}
const on=(id,fn,event='click')=>$(id).addEventListener(event,e=>Promise.resolve().then(()=>fn(e)).catch(err=>notice(err.message)));
const delay=ms=>new Promise(resolve=>setTimeout(resolve,ms));
let state=null,tab='verlauf',date=dateKey(Date.now()),follow=true,selected=null,selection=null,gap=null,viewRows=[];
let plot={},latestLoad=0,signalled=false,seriesOnly=true,usage=null,busy=false,preview=null,firstData=true;
let dateChange=false,mutedWarning="";
function status(){
 const active=state.session?state.session_running:state.service;
 let text=active?'':state.session?'Die Aufzeichnung ist beendet. Bitte das Taskleistensymbol neu starten.':'Der Windows-Dienst läuft nicht. Die gespeicherten Werte sind weiterhin verfügbar.';
 if(active&&state.latest&&(state.now??Date.now())-state.latest.until>17*minute)text='Letzte Messung am '+dateTime(state.latest.until)+'. Aufzeichnung prüfen.';
 if(!text)mutedWarning='';
 set('warning',text);show('warning',!!text&&text!==mutedWarning);
}
async function load(when=null){
 const version=++latestLoad;
 if(follow)date=dateKey(Date.now());
 const a=startDay(date),b=startDay(date,1);
 if(!Number.isFinite(a)||a<0||b<=a)throw new Error('Bitte ein gültiges Datum wählen.');
 const result=await request('snapshot',a,b);
 if(version!==latestLoad)return;
 state=result;
 if(firstData){
  firstData=false;
  allExport();
  $('cutoff').value=localInput(Math.min(Date.now()-minute,startDay(dateKey(Date.now()),-30)-minute));
 }
 status();
 $('date').value=date;$('date').max=dateKey(Date.now());
 $('date').min=dateKey(Math.min(state.stats.oldest??Date.now(),Date.now()));
 $('next').disabled=date>=dateKey(Date.now());
 $('prev').disabled=date<=$('date').min;
 set('dateText',date===dateKey(Date.now())?'Heute':dayName(a,new Date(a).getFullYear()!==new Date().getFullYear()));
 const monitored=state.data.filter(r=>r.origin==='monitor'&&r.pct!=null);
 const hasEarlier=state.data.some(r=>r.origin==='windows_105');
 if(when!=null&&state.data.some(r=>r.until===when&&r.origin==='windows_105'))seriesOnly=false;
 const zoom=hasEarlier&&monitored.length>=2&&monitored[0].ts>state.data[0].ts+30*minute;
 show('span',zoom);set('span',seriesOnly?'Ganzen Tag zeigen':'Messreihe zeigen');
 viewRows=zoom&&seriesOnly?monitored:state.data;
 const wanted=when??(follow?null:selected);
 selection=wanted==null?viewRows.at(-1):viewRows.find(r=>r.until===wanted)??viewRows.at(-1);
 selected=selection?.until??null;gap=null;
 draw();renderSelection();timeline();renderSwitches();
 if(tab==='akku')health();
 if(tab==='laufzeit')renderRuntime();
 if(tab==='diagnose')diagnose();
 if(tab==='daten')storage();
 if(!signalled){
  signalled=true;
  native.postMessage('ready|ok|'+state.stats.rows+'|'+viewRows.length+'|'+q('.world').width+'|'+q('.pathway').childElementCount);
 }
}
async function chooseDate(key,when=null){
 if(!key||key>dateKey(Date.now())||key<'1970-01-01')return;
 date=key;follow=false;selected=null;seriesOnly=false;dateChange=true;
 try{await load(when)}finally{dateChange=false}
}
function switchPage(name){
 tab=name;q('.horizon').dataset.view=tab;
 for(const page of qa('[data-page]'))page.hidden=page.dataset.page!==tab;
 for(const item of qa('[data-tab]')){
  if(item.dataset.tab===tab)item.setAttribute('aria-current','page');
  else item.removeAttribute('aria-current');
 }
 window.scrollTo(0,0);
 if(!state)return;
 if(tab==='akku')health();
 if(tab==='laufzeit')renderRuntime();
 if(tab==='diagnose')diagnose();
 if(tab==='daten'){storage();checkExport()}
 if(tab==='verlauf'){draw();renderSelection()}
}
async function home(){
 follow=true;seriesOnly=true;selected=null;gap=null;
 switchPage('verlauf');await load();
}
function headline(v,unit,minutes=null){
 const root=$('instant');root.classList.toggle('word',unit==='word');
 root.replaceChildren(document.createTextNode(String(v)));
 if(unit&&unit!=='word')root.append(make('small',unit));
 if(minutes!=null)root.append(make('span',pad(minutes),'space'),make('small','min'));
}
function showTime(mins){
 if(mins>=60)headline(Math.floor(mins/60),'h',mins%60);
 else headline(mins,'min');
}
function renderSelection(){
 const r=selection;
 const t=gap?.time??r?.until??startDay(date)+18*hour;
 const point=new Date(t),m=point.getHours()*60+point.getMinutes();
 paintLandscape(q('.world'),m);
 set('time',r||gap?hm(t):dayName(t));
 set('state',gap?'Messpause':stateName(r));
 show('now',!follow||date!==dateKey(Date.now()));
 let caption='';
 if(gap){
  headline(elapsed(gap.a.until,gap.b.ts),'word');
  caption=pct(gap.a.pct)+' vor der Pause, '+pct(gap.b.first_pct)+' danach';
 }else if(!r){
  headline('–','');caption='Für diesen Tag liegen keine Messwerte vor.';
 }else if(stable(r)){
  headline(r.pct,'%');caption='Ladestand stabil · Netzteil angeschlossen';
 }else if(r.eta_source==='settling'){
  headline(r.pct??'–',r.pct==null?'':'%');caption='Netzwechsel · Leistung wird neu gemessen';
 }else if(r.state==='charging'&&r.target!=null&&r.pct>=r.target){
  headline(r.pct,'%');caption='Am Ladeziel · Treiber meldet noch Laden';
 }else if(r.state==='discharging'&&r.eta_min!=null){
  showTime(r.eta_min);caption='Geschätzte Restlaufzeit bei '+pct(r.pct)+' Ladung';
 }else if(r.state==='charging'&&r.eta_min!=null){
  showTime(r.eta_min);caption='Geschätzt bis '+(r.target!=null?pct(r.target):'100 %')+' · jetzt '+pct(r.pct);
  if(r.target_source==='inferred')caption+=' (vermutet)';
 }else{
  headline(r.pct??'–',r.pct==null?'':'%');
  if(goalHeld(r))caption='Ladeziel erreicht · Netzteil angeschlossen';
  else if(r.target_source==='conflict')caption='Ladeziel überschritten · Einstellung prüfen';
  else if(r.origin==='windows_105')caption='Netzwechsel aus dem Windows-Protokoll';
  else if(r.state==='charging')caption=r.target!=null?'Lädt bis '+pct(r.target)+' · noch keine Zeitprognose':'Ladezeit noch unbekannt';
  else if(r.state==='plugged')caption='Netzteil angeschlossen · Akku lädt nicht';
  else if(r.state==='discharging')caption='Noch keine verlässliche Restlaufzeit';
  else caption='Windows meldet keine aktive Ladung.';
 }
 const live=follow&&!gap&&r&&r.origin==='monitor'&&r.until===state.latest?.until;
 show('compare',!!live);
 if(live)caption=forecastCaption(r,caption);
 set('caption',caption);
 $('values').disabled=!r&&!gap;
 const quick=$('quick');
 const hit=[...viewRows].reverse().find(row=>has(row,'target_reached')||has(row,'stable_target'));
 const recentChange=[...viewRows].reverse().find(row=>has(row,'charge_start')||has(row,'charge_stop')||has(row,'cpu_limit')||has(row,'ac_off')||has(row,'ac_on'));
 let quickLabel,quickIcon;
 if(hit){quickLabel=hm(hit.until)+(has(hit,'stable_target')?' · Ladestand stabil':' · Ladeziel erreicht');quickIcon='shield'}
 else if(state.latest?.target_source==='conflict'&&follow){quickLabel='Ladeziel prüfen';quickIcon='shield'}
 else if(r?.target!=null&&r?.state==='charging'){quickLabel=(state.acer?'Acer · ':'')+'Ladeziel '+pct(r.target)+(r.target_source==='inferred'?' vermutet':'');quickIcon='shield'}
 else if(recentChange){quickLabel=hm(recentChange.until)+' · '+eventTitle(recentChange);quickIcon=eventIcon(recentChange)}
 else{quickLabel=r?.target!=null?'Ladeziel '+pct(r.target):'Akkugesundheit';quickIcon='shield'}
 quick.querySelector('span').textContent=quickLabel;
 quick.querySelector('use').setAttribute('href','#'+quickIcon);
 quick.onclick=()=>{
  if(hit||(!quickLabel.includes('Ladeziel')&&recentChange))jump(hit??recentChange);
  else switchPage('akku');
 };
 if(!r&&!gap)detail(false);
 if(!$('panorama-data').hidden)details();
 cursor();
 for(const entry of qa('.entry'))entry.classList.toggle('chosen',!!r&&!follow&&Number(entry.dataset.time)===r.until);
}
function details(){
 const r=selection;
 if(gap){
  set('detailHeading','Keine Messung von '+hm(gap.a.until)+' bis '+hm(gap.b.ts));
  set('detailCaption','Im Zwischenraum sind Energieprofil, Ladestrom und genaue Dauer einer Ladung unbekannt.');
  grid('detailGrid',[['Vor der Pause',pct(gap.a.pct)],['Nach der Pause',pct(gap.b.first_pct)],['Differenz',delta(gap.a.pct,gap.b.first_pct)],['Dauer',elapsed(gap.a.until,gap.b.ts)]]);
  return;
 }
 if(!r)return;
 set('detailHeading',dateTime(r.until)+(r.resolution?' · '+r.samples+' Messungen':''));
 if(r.origin==='windows_105'){
  set('detailCaption','Windows hat hier einen Netzwechsel festgehalten. Ob und wie lange der Akku tatsächlich geladen wurde, lässt sich daraus nicht ablesen.');
  grid('detailGrid',[['Ladestand',pct(r.pct)],['Stromquelle',r.ac?'Netz':'Akku'],['Gespeichert',wh(r.remaining_mwh)],['Volle Kapazität',wh(r.full_mwh)],['Quelle','Kernel-Power 105'],['Energieeinstellungen','Nicht erfasst']]);return;
 }
 const hints=[];
 if(r.resolution)hints.push('Von '+hm(r.ts)+' bis '+hm(r.until)+' verdichtet. Angezeigt sind die letzten Werte dieses Zeitraums.');
 if(has(r,'gap')||has(r,'start'))hints.push('Beginn der beobachteten Phase. Der genaue vorherige Übergang ist unbekannt.');
 if(stable(r))hints.push('Windows meldet weiterhin Laden. Der Akku hat sich über mindestens zwei Minuten nahe dem Ziel kaum verändert. Die gemeldete Leistung lag an den Messpunkten bei höchstens 0,3 W.');
 if(r.eta_source==='settling')hints.push('Direkt nach einem Wechsel der Stromquelle kann die Leistung noch zum vorigen Zustand gehören.');
 if(goalHeld(r))hints.push('Das Netzteil bleibt verbunden, der Akku lädt am Ziel nicht weiter.');
 if(r.target_source==='conflict')hints.push('Der Ladestand liegt oberhalb der eingetragenen Grenze.');
 hints.push('Das CPU-Limit ist die konfigurierte Obergrenze im gewählten Energieprofil.');
 set('detailCaption',hints.join(' '));
 grid('detailGrid',[
  ['Ladestand',pct(r.pct)],[speed(r),watt(r.rate_mw)],
  ['Netzteil',r.ac==null?'–':r.ac?'Verbunden':'Getrennt'],['Treiber meldet Laden',r.charging==null?'–':r.charging?'Ja':'Nein'],
  ['CPU-Limit',pct(r.cpu_max)],['Energieprofil',plan(r)],['CPU-Limit am Akku',pct(r.cpu_max_dc)],['CPU-Limit am Netz',pct(r.cpu_max_ac)],
  ['CPU-Minimum',pct(r.cpu_min)],['CPU-Limit Klasse 1',pct(r.cpu_max_1)],['Boost',boost(r.boost)],['Energiepräferenz (EPP)',r.epp??missing],
  ['CPU-Frequenzgrenze',r.freq_mhz===0?'Offen':r.freq_mhz==null?'–':fmt(r.freq_mhz)+' MHz'],['Effektiver Modus',effective(r)],
  ['Energiesparmodus',r.saver==null?'–':r.saver?'Aktiv':'Aus'],['Bildschirm aus',timeout(r.screen_s)],['Standby',timeout(r.sleep_s)],
  ['Zeitprognose',etaText(r)],['Ladeziel',limit(r)],['Akkugesundheit',pct(r.health_pct)],['Gespeichert',wh(r.remaining_mwh)],
  ['Volle Kapazität',wh(r.full_mwh)],['Auslegung',wh(r.design_mwh)],['Spannung',r.voltage_mv==null?'–':fmt(r.voltage_mv/1000,2)+' V'],
  ...(r.resolution?[['Auflösung',duration(r.resolution)],['Anfang',pct(r.first_pct)],['Minimum',pct(r.low_pct)],['Maximum',pct(r.high_pct)]]:[])
 ]);
}
function detail(open,scroll=false){
 $('values').setAttribute('aria-expanded',String(open));show('panorama-data',open);
 if(open){
  details();if(scroll)$('panorama-data').scrollIntoView({block:'nearest'});
 }
}


// Render a time-proportional trace. Missing spans, historical source changes and
// the breaks around sleep are deliberately left open.
const svg=q('.pathway'),input=q('.scrub');
function draw(){
 if(tab!=='verlauf'||!state)return;
 const w=q('.skyline').clientWidth,h=q('.skyline').clientHeight;
 if(!w||!h)return;
 const valid=viewRows.filter(r=>r.pct!=null);
 const minTime=startDay(date),maxTime=startDay(date,1);
 let a=valid.length?Math.max(minTime,valid[0].ts):minTime;
 let b=valid.length?Math.min(maxTime,valid.at(-1).until):maxTime;
 if(b-a<minute){a=Math.max(minTime,b-hour);b=Math.min(maxTime,a+hour)}
 const span=b-a,base=h-29;
 const x=t=>Math.max(0,Math.min(w,(t-a)/span*w)),y=p=>18+(100-p)*(base-18)/100;
 plot={a,b,w,h,base,x,y};
 input.disabled=!valid.length;
 input.max=String(Math.max(1,Math.floor(span/1000)));
 show('emptyChart',!valid.length);
 svg.setAttribute('viewBox','0 0 '+w+' '+h);
 svg.setAttribute('aria-label','Akkustand von '+hm(a)+' bis '+hm(b)+' Uhr. '+valid.length+' Datenpunkte. Mit den Pfeiltasten zur nächsten Messung.');
 let out='<defs><linearGradient id="wp-f" x2="0" y2="1"><stop stop-color="#b9ddff" stop-opacity=".21"/><stop offset="1" stop-color="#91c5ff" stop-opacity="0"/></linearGradient><linearGradient id="wp-c" x2="0" y2="1"><stop stop-color="#ffbf8f" stop-opacity=".36"/><stop offset="1" stop-color="#fba06d" stop-opacity="0"/></linearGradient></defs>';
 const font=w<455?11.2:12.5;
 const path=(d,c,stroke,width=1,extra='')=>'<path d="'+d+'" stroke="'+stroke+'" fill="'+c+'" stroke-linejoin="round" stroke-linecap="round" stroke-width="'+width+'" '+extra+'/>';
 const mark=(px,py,r,c,extra='')=>'<circle cx="'+px+'" cy="'+py+'" r="'+r+'" fill="'+c+'" '+extra+'/>';
 const text=(px,py,v,c,align='start')=>'<text x="'+px+'" y="'+py+'" text-anchor="'+align+'" fill="'+c+'" font-size="'+font+'" font-weight="500">'+v+'</text>';
 out+=path('M0 '+base+'H'+w,'none','#d7ecff44');
 const labels=w<400?3:w<610?4:6;
 const tick=[1,2,5,10,15,20,30,60,90,120,180,240,360,480,720].find(i=>i*minute>=span/(labels+1))*minute;
 const ticks=[a];
 if(tick>0){
  const first=minTime+Math.ceil((a-minTime)/tick)*tick;
  for(let n=first;n<b;n+=tick)if(x(n)>52&&w-x(n)>52)ticks.push(n);
 }
 ticks.push(b);
 ticks.forEach((v,i)=>{out+=text(x(v),h-5,v===maxTime?'24:00':hm(v),'#d9e3f3',i===0?'start':i===ticks.length-1?'end':'middle')});
 for(let first=0;first<valid.length;){
  const limit=valid[first].target;
  let end=first;
  while(end+1<valid.length&&valid[end+1].target===limit)end++;
  if(limit!=null){
   const level=y(limit),label=pct(limit)+(w>435?' Ladeziel':'');
   const left=first===0?0:x(valid[first].ts);
   const right=end===valid.length-1?w:x(valid[end].until);
   out+=path('M'+left+' '+level+'H'+right,'none','#ffe0bdae',1,'stroke-dasharray="3 5"');
   if(right-left>106)out+=text(left,level-9,label,'#ffe1c1');
  }
  first=end+1;
 }
 let line=[],charging=false,points='',icons='';
 function flush(){
  if(!line.length)return;
  const d=line.map(([px,py],i)=>(i?'L':'M')+px.toFixed(2)+' '+py.toFixed(2)).join('');
  if(line.length>1){
   out+=path(d+'L'+line.at(-1)[0]+' '+base+'H'+line[0][0]+'Z','url(#wp-'+(charging?'c':'f')+')','none',0);
   out+=path(d,'none',charging?'#ffbf86':'#fffaf6',2.4);
  }else points+=mark(line[0][0],line[0][1],3.7,'#ffecce');
  line=[];
 }
 let previous=null;
 for(const r of viewRows){
  if(r.pct==null){flush();previous=null;continue}
  const px=x(r.until),py=y(r.pct);
  const cut=isBreak(previous,r);
  if(cut){
   flush();
   if(previous&&r.origin==='monitor'&&previous.origin==='monitor'&&x(r.ts)-x(previous.until)>40){
    const mid=(x(previous.until)+x(r.ts))/2;
    icons+='<use href="#moon" x="'+(mid-9)+'" y="'+(y(48)-9)+'" width="18" height="18" fill="none" stroke="#dce8fa" stroke-width="1.5"/>';
   }
  }
  if(r.origin==='windows_105'){
   points+=mark(px,py,4.4,r.ac?'#ffbd8b':'#deeaff','stroke="#212a45" stroke-width="1.4"');
  }else{
   const active=observedState(r)==='charging';
   const section=previous&&!cut?observedState(previous)==='charging':active;
   if(line.length&&section!==charging){flush();line.push([x(previous.until),y(previous.pct)])}
   charging=section;
   if(r.resolution){
    line.push([x(r.ts),y(r.first_pct)]);
    const xm=(px+x(r.ts))/2;
    points+=path('M'+xm+' '+y(r.low_pct)+'V'+y(r.high_pct),'none','#bbd8fea8',1.8);
   }
   line.push([px,py]);
   if(has(r,'target_reached')||has(r,'stable_target')||has(r,'charge_start')||has(r,'cpu_limit'))points+=mark(px,py,3.3,has(r,'cpu_limit')?'#b7d8ff':'#ffce98');
  }
  previous=r;
 }
 flush();out+=points+icons;
 out+='<g class="cursor"><line class="rule" stroke="#fefbfa" opacity=".8" stroke-dasharray="2 3" x1="0" x2="0" y2="'+base+'"/><circle class="halo" r="10.5" fill="#ffefdf38"/><circle class="spot" r="5.1" fill="#fffdf2" stroke="#29344d" stroke-width="1.8"/></g>';
 svg.innerHTML=out;cursor();
}
function cursor(){
 const g=q('.cursor');if(!g||!plot.x)return;
 const t=gap?.time??selection?.until;
 if(t==null||selection?.pct==null&&!gap){g.style.display='none';return}
 g.style.display='';const y=plot.y(gap?70:selection.pct);
 g.setAttribute('transform','translate('+plot.x(t)+',0)');
 q('.rule').setAttribute('y1',y);
 for(const cls of ['.spot','.halo']){
  q(cls).setAttribute('cy',y);q(cls).setAttribute('opacity',gap?'0':'1');
 }
 input.value=String(Math.round((t-plot.a)/1000));
 input.setAttribute('aria-valuetext',hm(t)+' · '+(gap?'Messpause':pct(selection.pct)+' · '+stateName(selection)));
}
function selectTime(t,allowGap=true){
 if(!viewRows.length)return;
 gap=null;follow=false;
 let best=viewRows[0],distance=Infinity;
 for(let i=0;i<viewRows.length;i++){
  const r=viewRows[i],prev=viewRows[i-1];
  if(allowGap&&prev&&isBreak(prev,r)&&t>prev.until&&t<r.ts&&r.origin==='monitor'&&prev.origin==='monitor'&&
     plot.x(t)-plot.x(prev.until)>12&&plot.x(r.ts)-plot.x(t)>12){
   gap={a:prev,b:r,time:t};break;
  }
  const d=Math.max(0,r.ts-t,t-r.until);
  if(d<distance){distance=d;best=r}
 }
 selection=gap?null:best;selected=selection?.until??null;
 renderSelection();
}
input.addEventListener('input',()=>selectTime(plot.a+Number(input.value)*1000));
input.addEventListener('keydown',e=>{
 const dir=['ArrowLeft','ArrowDown'].includes(e.key)?-1:['ArrowRight','ArrowUp'].includes(e.key)?1:0;
 if(dir){
  e.preventDefault();
  const index=Math.max(0,Math.min(viewRows.length-1,gap?viewRows.indexOf(dir===1?gap.b:gap.a):viewRows.indexOf(selection)+dir));
  if(viewRows[index])selectTime(viewRows[index].until,false);
 }else if(e.key==='Enter'){e.preventDefault();detail(true,true)}
});
function eventTitle(r){
 if(r.origin==='windows_105')return stateName(r);
 if(has(r,'target_reached'))return 'Ladeziel erreicht';
 if(has(r,'stable_target'))return 'Ladestand am Ziel stabil';
 if(has(r,'target_observed'))return 'Am Ladeziel beobachtet';
 if(has(r,'resume'))return 'Aus dem Standby zurück';
 if(has(r,'suspend'))return 'Standby';
 if(has(r,'stop'))return 'Aufzeichnung beendet';
 if(has(r,'start')||has(r,'first_observation'))return r.state==='charging'?'Akku lud bereits beim Start':'Aufzeichnung gestartet';
 if(has(r,'cap_conflict')||has(r,'cap_reset'))return 'Ladeziel prüfen';
 if(has(r,'gap'))return 'Messung wieder aufgenommen';
 if(has(r,'charge_start'))return 'Ladevorgang begonnen';
 if(has(r,'ac_off'))return 'Netzteil getrennt';
 if(has(r,'charge_stop'))return 'Ladevorgang beendet';
 if(has(r,'ac_on'))return 'Netzteil verbunden';
 if(has(r,'cpu_limit'))return 'CPU-Limit geändert';
 if(has(r,'profile'))return 'Energieeinstellung geändert';
 if(has(r,'capacity'))return 'Kapazitätswert geändert';
 if(has(r,'target_change'))return 'Ladeziel aktualisiert';
 if(has(r,'plateau'))return 'Ladestand stabil';
 if(has(r,'above_80'))return 'Über 82 % geladen';
 return stateName(r);
}
function eventIcon(r){
 if(has(r,'target_reached')||has(r,'stable_target')||has(r,'target_observed')||has(r,'plateau'))return 'shield';
 if(has(r,'suspend')||has(r,'resume')||has(r,'gap')&&!has(r,'start'))return 'moon';
 if(has(r,'charge_start')||r.state==='charging')return 'bolt';
 if(has(r,'ac_on')||has(r,'ac_off'))return 'plug';
 if(has(r,'profile')||has(r,'cpu_limit'))return 'processor';
 return 'battery';
}
function eventNote(r,source){
 if(r.origin==='windows_105')return 'Windows · '+wh(r.remaining_mwh)+' gespeichert';
 const info=[],i=source.indexOf(r);
 let prev=source[i-1];
 if(has(r,'stable_target'))info.push('Treiber meldet Laden',watt(r.rate_mw));
 if(has(r,'start')||has(r,'resume')||has(r,'gap'))info.push(stateName(r));
 if(has(r,'gap')&&prev&&prev.origin==='monitor'&&source===state.data&&r.ts-prev.until>minute)
  info.push(elapsed(prev.until,r.ts)+' Pause',delta(prev.pct,r.pct));
 if(has(r,'target_observed'))info.push('Genauer Ladestopp unbekannt');
 if(has(r,'target_reached')){
  const next=source.slice(i+1).find(n=>n.ac===0||has(n,'suspend')||has(n,'stop')||has(n,'gap')||n.state==='charging');
  const end=next?.until??(source===state.data?state.data.at(-1)?.until:null);
  if(end>=r.until+minute)info.push((!next||next.ac!==0?'Mindestens ':'')+elapsed(r.until,end)+' weiter am Netz');
  else info.push('Netzteil angeschlossen');
 }
 if(has(r,'charge_stop')||has(r,'charge_start')||has(r,'start')&&r.state==='charging'){
  const begins=has(r,'charge_start')||has(r,'start');
  const pair=begins?source.slice(i+1).find(x=>has(x,'charge_stop')||has(x,'gap')||has(x,'suspend')||has(x,'stop')):
   source.slice(0,i).reverse().find(x=>has(x,'charge_start')||has(x,'gap')||has(x,'start')||has(x,'resume'));
  if(pair&&((begins&&has(pair,'charge_stop'))||(!begins&&has(pair,'charge_start')))){
   const a=begins?r:pair,b=begins?pair:r;
   info.push((has(a,'charge_start')?'':'Mindestens ')+elapsed(a.until,b.until)+' · '+pct(a.pct)+' → '+pct(b.pct));
  }else if(!begins)info.push('Ladebeginn unbekannt');
 }
 if(has(r,'profile')||has(r,'start')||has(r,'cpu_limit'))info.push(plan(r));
 if(r.cpu_max!=null)info.push('CPU '+(has(r,'cpu_limit')&&prev?.cpu_max!=null&&prev.cpu_max!==r.cpu_max?pct(prev.cpu_max)+' → ':'')+pct(r.cpu_max));
 if(has(r,'capacity'))info.push('Voll '+wh(r.full_mwh));
 return info.filter(Boolean).join(' · ')||stateName(r);
}
async function jump(r){
 if(!r)return;
 await chooseDate(dateKey(r.until),r.until);
 detail(true);$('panorama-data').scrollIntoView({block:'start'});
}
function timeline(){
 const recent=$('scope').value==='recent';
 const source=recent?[...state.recent].reverse():state.data;
 const entries=source.filter(r=>r.events).reverse();
 const list=$('timeline');list.replaceChildren();
 const until=recent?80:150;
 if(!entries.length)list.append(make('p',state.data.length?'An diesem Tag gab es keine Zustandswechsel.':'Keine Ereignisse an diesem Tag.','none'));
 for(const r of entries.slice(0,until)){
  const button=make('button',null,'entry '+(has(r,'target_reached')?'goal':r.state));
  const when=make('time',has(r,'ac_on')||has(r,'ac_off')?clockTime(r.until):hm(r.until));if(recent)when.append(make('small',dayName(r.until)));
  const label=make('span',eventTitle(r));label.append(make('small',eventNote(r,source)));
  button.dataset.time=r.until;button.classList.toggle('chosen',!!selection&&!follow&&selection.until===r.until);
  button.append(when,icon(eventIcon(r)),label,make('b',pct(r.pct)),icon('right','go'));
  button.addEventListener('click',()=>jump(r).catch(err=>notice(err.message)));list.append(button);
 }
 const notes=[];
 if(entries.length>until||recent&&state.stats.events>entries.length)notes.push('Die letzten '+Math.min(entries.length,until)+' Ereignisse. Wähle einen Tag für ältere Einträge.');
 if(entries.some(r=>r.origin==='windows_105'))notes.push('Einzelne Windows-Punkte zeigen Netzwechsel. Frühere Ladezeiten und CPU-Limits sind dafür unbekannt.');
 if(state.data.some(r=>r.resolution))notes.push('Verdichtete Zeiträume zeigen Anfang, Ende und Spannweite.');
 set('timelineNote',notes.join(' '));
}


function health(){
 const r=state.latest??{};
 const full=r.full_mwh,design=r.design_mwh,stored=r.remaining_mwh,health=r.health_pct;
 set('healthIntro',health==null?'Der Treiber liefert noch keinen Vergleich zwischen voller und ursprünglicher Kapazität.':
  'Bei voller Ladung speichert der Akku '+wh(full)+' von ursprünglich '+wh(design)+'. Die Ladegrenze hat auf diesen Vergleich keinen Einfluss.');
 set('healthPct',pct(health));
 const max=Math.max(full||0,design||0,stored||0,1);
 const meter=$('energyBar');meter.replaceChildren();
 for(const amount of [stored??0,Math.max(0,(full??0)-(stored??0))]){
  const el=make('i');el.style.width=amount/max*100+'%';meter.append(el);
 }
 meter.setAttribute('aria-label',wh(stored)+' gespeichert, '+wh(full)+' voll, '+wh(design)+' ursprünglich');
 const ok=full!=null&&design!=null;
 grid('capacityValues',[
  ['Aktuell gespeichert',wh(stored)],['Am Ladeziel',full&&r.target?wh(full*r.target/100):'–'],
  ['Volle Kapazität',wh(full)],['Ursprüngliche Kapazität',wh(design)],
  ['Kapazitätsverlust',ok?wh(Math.max(0,design-full)):'–'],['Ladezyklen',r.cycles??missing]
 ]);
 const samples=[...state.trend,r].filter(v=>v.full_mwh>0&&v.until).sort((a,b)=>a.until-b.until);
 const trend=[...new Map(samples.map(item=>[dateKey(item.until),item])).values()];
 show('trend',trend.length>=2);
 let info='Für einen Trend werden Messungen an mehreren Tagen benötigt.';
 if(trend.length>=2){
  const first=trend[0],last=trend.at(-1),v=trend.map(p=>p.full_mwh);
  const low=Math.min(...v),high=Math.max(...v),margin=Math.max((high-low)*.2,500),width=$('trend').clientWidth||550;
  const x=t=>1+(t-first.until)/(last.until-first.until)*(width-3),y=value=>20+(high+margin-value)/(high-low+2*margin)*84;
  const path=trend.map((item,i)=>(i?'L':'M')+x(item.until)+' '+y(item.full_mwh)).join('');
  const axis=(px,pos,name)=>'<text y="135" x="'+px+'" text-anchor="'+pos+'" fill="#c6d6ef" font-size="12">'+name+'</text>';
  $('trend').setAttribute('viewBox','0 0 '+width+' 138');
  $('trend').innerHTML='<path d="M0 112H'+width+'" stroke="#ffffff30"/><path d="'+path+'" stroke="#ffce96" stroke-width="1.7" fill="none"/>'+
    trend.map(item=>'<circle cx="'+x(item.until)+'" cy="'+y(item.full_mwh)+'" r="2.6" fill="#ffdbb0"><title>'+dayName(item.until,true)+' · '+wh(item.full_mwh)+'</title></circle>').join('')+
    axis(0,'start',dayName(first.until,true))+axis(width,'end',dayName(last.until,true))+
    '<text x="0" y="13" fill="#ffdaaf" font-size="12">'+wh(first.full_mwh)+'</text><text x="'+width+'" y="13" text-anchor="end" fill="#ffdaaf" font-size="12">'+wh(last.full_mwh)+'</text>';
  const diff=last.full_mwh-first.full_mwh;
  info=(diff===0?'Die gemeldete volle Kapazität ist gegenüber dem ersten Wert unverändert.':'Änderung seit '+dayName(first.until,true)+' um '+(diff>0?'+':'')+wh(diff)+'.')+
   ' '+trend.length+' Messtage. Einzelne Schwankungen können durch eine neue Schätzung des Akkus entstehen.';
 }
 set('trendNote',info);
 set('limitTitle',(state.acer?'Acer · ':'')+'Ladeziel');
 let desc=state.acer?'Automatik wertet wiederholte Ladestopps und Netztrennungen nahe 80 % aus. Der Acer-Schalter ist über den Akkutreiber nicht direkt auslesbar.':
   'Der Akkutreiber meldet keine feste Ladegrenze. Ein bekanntes Ziel lässt sich hier hinterlegen.';
 if(r.target_source==='conflict')desc='Der aktuelle Ladestand liegt über dem bestätigten Ziel. Die Ladezeitprognose ist bis zur Klärung ausgesetzt. '+desc;
 else if(r.target_source==='user')desc='Für die Ladezeit gilt dein bestätigtes Ziel von '+pct(r.target)+'. '+desc;
 else if(r.target_source==='inferred')desc='Der bisherige Verlauf deutet auf ein Ladeziel von '+pct(r.target)+' hin. '+desc;
 else desc='Ohne bekanntes Ziel bezieht sich eine Ladezeitprognose auf 100 %. '+desc;
 if(state.acer&&state.evidence>=3&&r.target===80)desc+=' Mindestens drei getrennte Beobachtungen stützen das 80-%-Ziel.';
 set('limitHelp',desc);
 if(!['capMode','capCustom'].includes(document.activeElement?.id)&&!$('capMode').dataset.edited){
  $('capMode').value=[0,80,100].includes(state.cap)?String(state.cap):'custom';
  if(state.cap)$('capCustom').value=state.cap;
  show('customWrap',$('capMode').value==='custom');
 }
}


function switchBursts(rows){
 const bursts=[];
 let run=[];
 function finish(){
  let match=false;
  for(let i=3;i<run.length;i++)if(run[i].ts-run[i-3].ts<=2*minute)match=true;
  if(match)bursts.push(run);run=[];
 }
 for(const r of rows){
  if(has(r,'gap')||has(r,'suspend')||has(r,'start')||has(r,'stop'))finish();
  if(!has(r,'ac_on')&&!has(r,'ac_off'))continue;
  const previous=run.at(-1);
  if(previous&&(r.origin!==previous.origin||r.ts-previous.ts>2*minute))finish();
  if(!run.length||run.at(-1).ac!==r.ac)run.push(r);
 }
 finish();return bursts.reverse();
}
function renderSwitches(){
 const groups=switchBursts(state.data);
 show('switchLink',groups.length>0);show('switchDetail',groups.length>0);
 const list=$('switches');list.replaceChildren();
 if(!groups.length)return;
 const count=groups.reduce((sum,g)=>sum+g.length,0);
 set('switchLink',fmt(count)+' schnelle Netzwechsel · Diagnose');
 for(const group of groups){
  const first=group[0],last=group.at(-1),line=make('div',null,'phase');
  const times=make('span');times.append(make('strong',clockTime(first.ts)+' – '+clockTime(last.ts)),make('small',group.length+' Netzwechsel in '+shortTime(first.ts,last.ts)));
  const limits=group.map(r=>r.cpu_max).filter(v=>v!=null);
  const a=make('span',pct(first.pct)+' → '+pct(last.pct));
  a.append(make('small',limits.length?'CPU-Limit '+[...new Set(limits)].sort((a,b)=>a-b).map(pct).join(' / '):'CPU-Limit unbekannt'));
  const detail=make('button','Im Verlauf ansehen','link');
  detail.addEventListener('click',()=>{switchPage('verlauf');jump(first).catch(e=>notice(e.message))});
  line.append(times,a,detail);list.append(line);
 }
}

function dayBreakdown(source){
 const groups=new Map(),sessions=[];
 let cycle=null,previous=null;
 for(const r of source){
  if(r.origin!=='monitor'){previous=null;cycle=null;continue}
  const breaks=isBreak(previous,r);
  if(breaks)cycle=null;
  if(observedState(r)==='charging'){
   if(!cycle){
    cycle={start:r,last:r,exact:has(r,'charge_start'),ended:false};
    sessions.push(cycle);
   }else cycle.last=r;
  }else if(cycle){
   if(has(r,'charge_stop')){cycle.last=r;cycle.ended=true}
   if(stable(r)){cycle.last=r;cycle.held=true}
   cycle=null;
  }
  if(!breaks&&previous.state==='discharging'&&r.state==='discharging'&&!previous.resolution&&!r.resolution&&
     previous.remaining_mwh!=null&&r.remaining_mwh!=null&&previous.remaining_mwh>=r.remaining_mwh&&
     previous.plan_id===r.plan_id&&previous.cpu_max===r.cpu_max&&previous.saver===r.saver&&
     previous.effective_mode===r.effective_mode&&!has(r,'profile')){
   const key=JSON.stringify([r.plan_id,r.plan,r.cpu_max,r.saver,r.effective_mode]);
   if(!groups.has(key))groups.set(key,{name:plan(r),limit:r.cpu_max,saving:r.saver,mode:effective(r),energy:0,ms:0});
   const group=groups.get(key);
   group.energy+=previous.remaining_mwh-r.remaining_mwh;
   group.ms+=r.ts-previous.until;
  }
  previous=r;
 }
 const list=$('chargeSessions');list.replaceChildren();
 show('chargeDetail',sessions.length>0);
 for(const c of sessions.reverse()){
  const a=c.start,b=c.last;
  const line=make('div',null,'phase'),timing=make('span');
  const h=b.until-a.ts<minute?clockTime:hm;
  timing.append(make('strong',h(a.ts)+(a.ts===b.until?'':' – '+h(b.until))));
  timing.append(make('small',!c.exact?'Beginn unbekannt':!c.ended?'Ende unbekannt':'Beginn und Ende beobachtet'));
  const detail=make('span',pct(a.first_pct)+' → '+pct(b.pct));
  const diff=b.remaining_mwh!=null&&a.remaining_mwh!=null?b.remaining_mwh-a.remaining_mwh:null;
  if(!a.resolution&&diff>0)detail.append(make('small','+'+wh(diff)));
  const observation=make('span',c.held?'Ladestand stabil':c.ended&&goalHeld(b)?'Ziel erreicht':c.ended?'Laden beendet':has(b,'stop')||has(b,'suspend')?'Unterbrochen':'Zuletzt geladen');
  observation.append(make('small',a.ts===b.until?'Einzelmessung':shortTime(a.ts,b.until)+' beobachtet'));
  line.append(timing,detail,observation);list.append(line);
 }
 const comparisons=[...groups.values()].filter(g=>g.ms>=5*minute&&g.energy>0).sort((a,b)=>b.ms-a.ms);
 const compare=$('powerGroups');compare.replaceChildren();show('groupDetail',comparisons.length>0);
 for(const g of comparisons){
  const line=make('div',null,'phase'),name=make('span');
  name.append(make('strong',g.name),make('small','Modus '+g.mode+(g.saving===1?' · Sparmodus aktiv':'')));
  const limit=make('span','CPU '+pct(g.limit));
  limit.append(make('small',duration(g.ms/minute)+' erfasst'));
  const average=make('span',watt(g.energy*hour/g.ms));
  average.append(make('small',wh(g.energy)+' verbraucht'));
  line.append(name,limit,average);compare.append(line);
 }
}

function diagnose(){
 const r=state.latest??{};
 const active=state.data;
 dayBreakdown(active);
 const spans={charging:0,discharging:0,plugged:0,held:0};
 let energy=0,steps=0,elapsedMs=0,mainsCharge=0;
 const calc=(a,b,kind,v1,v2)=>{
  const dt=b-a;
  if(dt<=0||!(kind in spans))return;
  spans[kind]+=dt;
  if(v1==null||v2==null)return;
  if(kind==='discharging'&&v1>=v2){energy+=v1-v2;elapsedMs+=dt;steps++}
  else if(kind==='charging'&&v2>=v1)mainsCharge+=v2-v1;
 };
 let prev=null;
 for(const p of active){
  if(prev&&!isBreak(prev,p)&&!p.resolution&&(observedState(prev)===observedState(p)||has(p,'charge_stop')||has(p,'ac_on')||has(p,'ac_off')))
   calc(prev.until,p.ts,observedState(prev),prev.remaining_mwh,p.remaining_mwh);
  if(p.resolution)calc(Math.max(p.ts,startDay(date)),Math.min(p.until,startDay(date,1)),observedState(p),null,null);
  prev=p;
 }
 const current=r.until?stateName(r)+' um '+hm(r.until)+(r.rate_mw==null?'':' · '+watt(r.rate_mw))+
  (r.cpu_max==null?'':' · CPU-Limit '+pct(r.cpu_max)):'Noch keine aktuelle Messung';
 set('diagIntro',current+'. Die Tageswerte beziehen sich auf '+dayName(startDay(date),true)+' und nur auf zusammenhängende Messungen.');
 const span=ms=>ms?duration(Math.floor(ms/minute)):'–';
 grid('diagGrid',[
  ['Akkubetrieb',span(spans.discharging)],['Entladene Energie',steps?wh(energy):'–'],
  ['Ø Entladeleistung',elapsedMs>=5*minute&&energy>0?watt(energy*hour/elapsedMs):'–'],
  ['Ladezeit',span(spans.charging)],['Zugeladen',mainsCharge?wh(mainsCharge):'–'],['Am Netz ohne Ladung',span(spans.plugged)],...(spans.held?[['Stabil am Ziel',span(spans.held)]]:[])
 ]);
}
async function runUsage(kind){
 if(busy)return;
 busy=true;usage=null;$('withUsage').checked=false;show('withUsageWrap',false);
 $('energy').disabled=$('cpu').disabled=true;show('cancel',kind==='cpu');show('forget',false);
 show('usageBox',true);$('usageList').replaceChildren();set('usageNote','');
 const seconds=Number($('seconds').value),start=Date.now();
 const update=()=>set('usageTitle',kind==='cpu'?'CPU-Messung · '+Math.max(0,seconds-Math.floor((Date.now()-start)/1000))+' s':'Windows-Bericht wird ausgewertet …');
 update();const tick=kind==='cpu'?setInterval(update,1000):null;
 $('usageBox').scrollIntoView({block:'nearest'});
 try{
  usage=kind==='cpu'?await request('cpu',seconds):await request('energy',start-Number($('usageDays').value)*day,start);
  set('usageTitle',kind==='cpu'?'Anteil der CPU-Zeit':'Geschätzter Verbrauchsanteil');
  if(!usage.items.length){
   set('usageNote',kind==='cpu'?'Keine zuordenbare Aktivität.':'Für diesen Zeitraum gibt es keine zuordenbaren Windows-Schätzwerte. Öffne bei Bedarf die Windows-Akkunutzung.');
  }else{
   for(const item of usage.items){
    const row=make('div',null,'app-row'),name=make('span',item.app),bar=make('span',null,'bar'),line=make('i');
    name.title=item.app;line.style.width=Math.max(.15,Math.min(100,item.pct))+'%';bar.append(line);
    row.append(name,bar,make('span',fmt(item.pct,2)+' %'));$('usageList').append(row);
   }
   set('usageNote',kind==='cpu'?hm(usage.from)+' · '+seconds+' Sekunden. Anteil an der gesamten CPU-Zeit aller logischen Kerne. Erfasst sind eigene Programme, die zu Beginn und am Ende liefen.':
    usage.count+' Schätzwerte von '+dateTime(usage.first)+' bis '+dateTime(usage.last)+'. Die Anteile beziehen sich auf die erfassten Programme im Akkubetrieb. Windows kann Zeiträume auslassen.');
   show('withUsageWrap',true);
  }
  show('forget',true);
 }catch(e){set('usageTitle','Keine Auswertung');set('usageNote',e.message);show('forget',true)}
 finally{
  clearInterval(tick);busy=false;$('energy').disabled=$('cpu').disabled=false;show('cancel',false);
  if(tab==='diagnose')$('usageBox').scrollIntoView({block:'nearest'});
 }
}
function storage(){
 const s=state.stats;
 set('storage',fmt(s.rows)+' Einträge'+(s.oldest!=null?' seit '+dayName(s.oldest,true):'')+' · '+fmt(s.events)+' mit Ereignissen · '+fmt(s.compacted)+' verdichtete Abschnitte. SQLite speichert lokal ohne automatische Löschung.');
 set('spaceStats',bytes(s.bytes)+' belegt · '+bytes(s.freeBytes)+' davon in SQLite wiederverwendbar');
 $('reclaim').disabled=!s.freeBytes;
 $('cutoff').max=localInput(Date.now()-minute);
 set('version','Win Battery Monitor '+state.version+' · '+(state.session?'Aufzeichnung ab der Windows-Anmeldung':state.service?'Windows-Dienst aktiv':'Windows-Dienst beendet'));
}
function toMillis(id){
 const t=+new Date($(id).value);
 if(!Number.isFinite(t)||t<0||localInput(t)!==$(id).value)throw new Error('Bitte eine gültige Ortszeit wählen.');
 return t;
}
function allExport(){
 const now=Date.now();$('exportStart').value=localInput(state.stats.oldest??now);$('exportEnd').value=localInput(now);
}
let exNumber=0,exportReady='';
function exportRange(){
 const from=toMillis('exportStart'),to=toMillis('exportEnd')+minute;
 if(to<=from)throw new Error('Das Ende liegt vor dem Beginn.');
 return [from,to];
}
async function checkExport(){
 const token=++exNumber;$('export').disabled=true;exportReady='';
 try{
  const args=exportRange();
  if($('withUsage').checked&&usage&&(usage.from<args[0]||usage.to>args[1]))throw new Error('Der Zeitraum muss die gesamte Programmanalyse enthalten.');
  const result=await request('exportPreview',...args);
  if(token!==exNumber)return;
  const p=result;
  let str=p.rows?fmt(p.rows)+' Einträge, davon '+fmt(p.events)+' mit Ereignissen und '+fmt(p.summaries)+' Zusammenfassungen.':'Keine Daten in diesem Zeitraum.';
  if(p.crossing)str+=' '+p.crossing+' überlappende Abschnitte werden vollständig und gekennzeichnet ausgegeben.';
  if($('withUsage').checked)str+=' Enthält die zuletzt angezeigten Programmnamen.';
  set('exportInfo',str);$('export').disabled=!p.rows;
  if(p.rows)exportReady=args.join(',');
 }catch(e){if(token===exNumber)set('exportInfo',e.message)}
}
function invalidate(){
 preview=null;show('confirmation',false);
 const erase=$('operation').value==='delete';
 show('resWrap',!erase);
 show('resMinutesWrap',!erase&&$('resolution').value==='custom');
 set('retentionHelp',erase?'Löscht auch Ereignisse, Profilwechsel und Kapazitätswerte bis zur Grenze. Neuere Messungen bleiben erhalten.':
 'Behält Anfang, Ende, Minimum, Maximum und Messanzahl. Ladeereignisse, Profilwechsel, CPU-Limits und Kapazitätsänderungen bleiben erhalten. Verdichtete Messwerte entfallen aus dem Laufzeitvergleich. Einzelwerte lassen sich später nicht wiederherstellen.');
}
function options(){
 const cutoff=toMillis('cutoff')+minute-1;
 if(cutoff>Date.now())throw new Error('Bitte eine vollständig vergangene Minute wählen.');
 if($('operation').value==='delete')return [cutoff,0];
 const step=$('resolution').value==='custom'?$('resMinutes').valueAsNumber:Number($('resolution').value);
 if(!Number.isInteger(step)||step<1||step>1440)throw new Error('Bitte eine ganze Zahl zwischen 1 und 1.440 Minuten wählen.');
 return [cutoff,step];
}
async function updatePreview(){
 invalidate();
 const args=options();$('preview').disabled=true;
 try{
  const info=await request('preview',...args);
  if(args.join()!==options().join())return;
  preview={args,info};
  const action=args[1]?'verdichten':'löschen';
  let text=info.affected?dateTime(info.earliest)+' bis '+dateTime(info.latest)+'. ':'';
  if(!args[1])text+=fmt(info.affected)+' Einträge und darin '+fmt(info.events)+' Ereigniseinträge unwiderruflich löschen.';
  else if(info.affected)text+=fmt(info.affected)+' Einträge zu '+fmt(info.written)+' Abschnitten verdichten. Zeitraster '+duration(args[1])+'. '+fmt(info.events)+' Ereigniseinträge bleiben erhalten.';
  else text+='Keine passenden Einzelmessungen zum Verdichten.';
  if(info.overlaps)text+=' '+fmt(info.overlaps)+' bestehende Zusammenfassungen überlappen die Grenze und bleiben unverändert.';
  set('previewText',text);set('apply','Endgültig '+action);
  show('confirmation',true);show('apply',info.affected>0);$('confirmation').scrollIntoView({block:'nearest'});
 }finally{$('preview').disabled=false}
}


for(const item of qa('[data-tab]'))item.addEventListener('click',()=>switchPage(item.dataset.tab));
on('home',home);on('now',home);
on('warning',()=>{mutedWarning=$('warning').textContent;show('warning',false)});
on('prev',()=>chooseDate(dateKey(startDay(date,-1))));
on('next',()=>chooseDate(dateKey(startDay(date,1))));
on('date',()=>chooseDate($('date').value),'change');
on('reload',async()=>{
 if(busy){notice('Bitte die aktuelle Messung abwarten.');return}
 $('reload').disabled=true;
 try{await request('refresh');await delay(850);await load();notice('Messwerte aktualisiert.',2300)}
 finally{$('reload').disabled=false}
});
on('values',()=>detail($('panorama-data').hidden,true));
on('scope',timeline,'change');
on('switchLink',()=>{switchPage('diagnose');$('switchDetail').scrollIntoView({block:'start'})});
on('span',()=>{seriesOnly=!seriesOnly;selected=null;return load()});
on('capMode',()=>{$('capMode').dataset.edited='true';show('customWrap',$('capMode').value==='custom')},'change');
on('saveCap',async()=>{
 const cap=$('capMode').value==='custom'?Number($('capCustom').value):Number($('capMode').value);
 if(!Number.isInteger(cap)||($('capMode').value!=='0'&&(cap<50||cap>100)))throw new Error('Das Ziel muss zwischen 50 und 100 % liegen.');
 $('saveCap').disabled=true;
 try{
  await request('cap',cap);delete $('capMode').dataset.edited;
  await delay(1100);await load();
  notice('Ladeziel für die Auswertung gespeichert.');
 }finally{$('saveCap').disabled=false}
});
on('windows',()=>request('windows'));
on('cpu',()=>runUsage('cpu'));on('energy',()=>runUsage('energy'));
on('cancel',()=>request('cancel'));
on('forget',async()=>{
 await request('forget');usage=null;show('usageBox',false);$('usageList').replaceChildren();show('withUsageWrap',false);$('withUsage').checked=false;
});
on('all',()=>{allExport();return checkExport()});
for(const id of ['exportStart','exportEnd','withUsage'])on(id,checkExport,'change');
on('export',async()=>{
 const args=exportRange();
 if(exportReady!==args.join(',')){await checkExport();return}
 $('export').disabled=true;
 try{
  const result=await request('export',...args,$('withUsage').checked?1:0);
  if(result)notice('Protokoll gespeichert · '+bytes(result.bytes));
 }finally{$('export').disabled=false}
});
for(const id of ['cutoff','operation','resolution'])on(id,invalidate,'change');
on('resMinutes',invalidate,'input');
on('preview',updatePreview);
on('apply',async()=>{
 if(!preview||preview.args.join()!==options().join())return invalidate();
 $('apply').disabled=true;
 try{
  const result=await request('apply',...preview.args,preview.info.lastId);
  if(!result)return;
  invalidate();await delay(750);await load();await checkExport();notice(fmt(result.affected)+' Einträge bearbeitet.');
 }finally{$('apply').disabled=false}
});
on('reclaim',async()=>{
 $('reclaim').disabled=true;
 const {before,after}=await request('reclaim');
 await load();notice(bytes(Math.max(0,before.bytes-after.bytes))+' auf dem Laufwerk freigegeben. '+bytes(after.freeBytes)+' in SQLite wiederverwendbar.');
});
let redrawTimer;
new ResizeObserver(()=>{
 clearTimeout(redrawTimer);
 redrawTimer=setTimeout(()=>{
  if(!state)return;
  if(tab==='verlauf'){draw();renderSelection()}
  if(tab==='akku')health();
 },90);
}).observe(q('.horizon'));
window.addEventListener('keydown',e=>{
 if(e.key==='Escape'){
  if(tab!=='verlauf')switchPage('verlauf');
  else if(!$('panorama-data').hidden)detail(false);
  else if(!follow)home().catch(err=>notice(err.message));
 }
});
function failure(e){
 set('warning',e.message||'Die Daten konnten nicht geladen werden.');show('warning',true);
 if(!signalled)native?.postMessage('ready|error|0');
}
function periodic(){
 if(document.hidden||!state||busy||dateChange||(!follow&&tab==='verlauf')||!['verlauf','laufzeit','akku','diagnose'].includes(tab))return;
 if(tab==='verlauf'&&gap)return;
 load().catch(failure);
}
document.addEventListener('visibilitychange',periodic);
setInterval(periodic,60000);
bindRuntime();
invalidate();load().catch(failure);

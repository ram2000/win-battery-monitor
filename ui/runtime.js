// Runtime estimates live in the foreground. All energy inputs are mWh and mW.
let byMode=false;
function energyOf(row){
 if(row?.remaining_mwh!=null)return row.remaining_mwh;
 if(row?.pct!=null&&row.full_mwh>0)return row.pct*row.full_mwh/100;
 return null;
}
function runtimeMinutes(mwh,mw){
 if(mwh==null||mwh<0||!Number.isFinite(mw)||mw<=0)return null;
 const minutes=60*mwh/mw;
 return minutes>7*24*60?null:Math.round(minutes);
}
function powerName(row){
 const prefix=(row?.plan_id||'').replace('{','').slice(0,8).toLowerCase();
 return ({'381b4222':'Ausbalanciert',a1841308:'Energiesparmodus','8c5e7fda':'Höchstleistung',e9a42b02:'Ultimative Leistung'})[prefix]||row?.plan||'Plan unbekannt';
}
function timeModel(r){
 const f=state.runtime;
 const exact=f?.modes?.find(x=>x.plan_id===r.plan_id&&x.cpu_max===r.cpu_max&&x.saver===r.saver&&x.effective_mode===r.effective_mode&&x.mw);
 const current=f?.plans?.find(x=>x.plan_id===r.plan_id&&x.mw);
 const base=(r.ac===0&&exact)||current||f?.all;
 const valid=(state.now??Date.now())-r.until<=17*minute;
 const live=valid&&r.ac===0&&r.state==='discharging'&&r.eta_min!=null&&r.eta_source!=='settling';
 const mins=live?r.eta_min:runtimeMinutes(energyOf(r),base?.mw);
 const name=base?.plan_id?powerName(base):'Alle Nutzungsphasen';
 return {base,mins,name,live,valid};
}
function forecastCaption(r,caption){
 const {base,mins,name,live,valid}=timeModel(r);
 let link='Power-Modi vergleichen';
 if(valid&&mins!=null){
  if(!live){
   showTime(mins);
   const more=stable(r)?'Ladestand stabil':goalHeld(r)?'Ladeziel erreicht':
      r.eta_source==='near_target'?'Am Ladeziel':r.state==='charging'&&r.eta_min!=null?
      'Noch '+duration(r.eta_min)+' bis '+pct(r.target??100):'';
   set('state',stateName(r)+' · '+pct(r.pct));
   caption=r.ac===1?'Geschätzte Akkulaufzeit beim Abziehen':'Restlaufzeit aus bisheriger Nutzung';
   if(more)caption+=' · '+more;
   link=(base?.count<3?'Erste Schätzung · ':'')+name+' · Vergleichen';
  }else if(r.eta_source==='instant'){
   caption='Restlaufzeit bei aktueller Last · '+pct(r.pct);
  }
 }else if(valid&&state.runtime&&!state.runtime?.all?.mw){
  link='Laufzeitprognose · Noch zu wenig Daten';
 }
 set('estimateLink',link);
 return caption;
}
function renderRuntime(){
 const r=state.latest, f=state.runtime;
 const model=r?timeModel(r):null;
 const full=r?.full_mwh>0?r.full_mwh:null;
 const target=full&&r?.target>0&&r.target<100?full*r.target/100:null;
 const select=$('runtimeCharge');
 const current=energyOf(r);
 select.options[0].textContent='Jetzt'+(r?.pct!=null?' · '+pct(r.pct):'');
 select.options[1].hidden=select.options[1].disabled=target==null;
 select.options[1].textContent='Ladeziel · '+pct(r?.target);
 select.options[2].disabled=!full;
 if(select.selectedOptions[0]?.disabled)select.value='current';
 const used=select.value==='full'?full:select.value==='target'?target:current;
 const power=r?powerName(r):'';
 const estimate=model?.mins;
 const last=r?dateTime(r.until):'';
 set('runtimePosition',!r?'Akkuprognose':!model.valid?'Letzte Messung · '+last:
      (r.ac===1?'Bei Netztrennung':'Restlaufzeit')+' · '+pct(r.pct)+' · '+hm(r.until));
 set('runtimeHeadline',estimate==null?'Laufzeit noch offen':duration(estimate));
 let intro='Nach einer zusammenhängenden Akkuphase von mindestens fünf Minuten erscheint hier die erste persönliche Schätzung.';
 if(estimate!=null){
  if(model.live){
   intro=(r.eta_source==='windows'?'Windows-Prognose':r.eta_source==='rolling'?'Aktuelle Last der letzten Minuten':'Momentanleistung')+
     ' · '+power+(r.cpu_max!=null?' · CPU-Limit '+pct(r.cpu_max):'')+'. Der Vergleich unten nutzt längere Messphasen.';
  }else{
   intro=(model.base.count<3?'Erste Schätzung':'Schätzung')+' für '+wh(current)+' bei durchschnittlich '+watt(model.base.mw)+'. ';
   intro+=model.base.plan_id?(r.ac===1?'Falls beim Abziehen der Plan „'+model.name+'“ aktiv bleibt.':'Grundlage ist der Plan „'+model.name+'“.'):
     'Für den aktiven Plan fehlen Daten. Grundlage ist deine bisherige Nutzung über alle Pläne.';
  }
 }else if(r&&current==null)intro='Der Treiber meldet keine nutzbare Restenergie. Eine Zeitprognose ist erst mit einem Energiewert möglich.';
 set('runtimeExplain',intro);
 set('runtimeBasis',used!=null?'Bei '+wh(used)+' verfügbarer Energie · bis zu 30 Tage Verlauf':'Verfügbare Energie unbekannt');
 $('compareModes').setAttribute('aria-pressed',String(byMode));
 $('comparePlans').setAttribute('aria-pressed',String(!byMode));
 const groups=[...(byMode?f?.modes||[]:f?.plans||[])];
 const rows=groups.map(g=>({...g,estimate:runtimeMinutes(used,g.mw)}))
   .sort((a,b)=>(b.estimate??-1)-(a.estimate??-1));
 const scale=Math.max(1,...rows.map(g=>g.estimate||0));
 const list=$('runtimeList');
 list.replaceChildren();
 if(!rows.length)list.append(make('p',byMode?
    'Für den Vergleich der Windows-Leistungsmodi und CPU-Limits braucht der Monitor eigene Akkumessungen. Nutze das Notebook mindestens fünf Minuten am Stück je Einstellung im Akkubetrieb. Frühere Windows-Berichte enthalten diese Einstellungen nicht.':
    'Noch keine Akkuphase mit zuordenbarem Energieplan vorhanden.','learning'));
 for(const item of rows){
  const row=make('article',null,'runtime-row');
  const matched=r&&item.plan_id===r.plan_id&&(!byMode||(r.ac===0&&item.effective_mode===r.effective_mode&&item.cpu_max===r.cpu_max&&item.saver===r.saver));
  if(matched)row.classList.add('matches');
  const heading=make('div',null,'runtime-title');
  const label=make('h3',byMode&&item.effective_mode!=null?effective(item):powerName(item));
  if(matched)label.append(make('small',byMode?'Aktiv':'Aktiver Plan'));
  const time=make('strong',item.estimate==null?'–':duration(item.estimate));
  heading.append(label,time);
  row.append(heading);
  if(byMode){
   const parts=[];
   if(item.effective_mode!=null)parts.push('Plan „'+powerName(item)+'“');
   if(item.cpu_max!=null)parts.push('CPU-Limit '+pct(item.cpu_max));
   if(item.saver===1)parts.push('Stromsparmodus');
   row.append(make('p',parts.join(' · '),'runtime-config'));
  }
  const track=make('div',null,'runtime-track');
  const fill=make('i');fill.style.width=100*(item.estimate||0)/scale+'%';track.append(fill);
  track.setAttribute('aria-hidden','true');row.append(track);
  if(!item.mw){
   row.append(make('p','Noch keine ausreichend lange Akkuphase mit diesem Plan.','runtime-observed'));
  }else{
   const proof=make('div',null,'runtime-evidence');
   const count=item.count===1?'1 Abschnitt':fmt(item.count,0)+' Abschnitte';
   const source=item.windows_count?(item.monitor_ms?'Windows + Monitor':'Windows-Verlauf'):'Monitor';
   proof.append(make('span','Ø '+watt(item.mw)+' · '+duration(Math.floor(item.ms/minute))+' erfasst · '+count+' · '+source));
   if(item.count<3)proof.append(make('span','Erste Schätzung','runtime-early'));
   else if(item.upper_mw&&item.lower_mw&&item.upper_mw!==item.lower_mw&&used!=null){
    const short=runtimeMinutes(used,item.upper_mw),long=runtimeMinutes(used,item.lower_mw);
    if(short!=null&&long!=null&&short!==long)proof.append(make('span','Spanne '+duration(short)+' – '+duration(long)));
   }
   row.append(proof);
  }
  list.append(row);
 }
 const fromWindows=f?.all?.windows_count;
 const total=f?.all?.ms;
 set('runtimeQuality',byMode?
   'Nur direkt gemessene Einstellungen. Der Leistungsmodus und die CPU-Grenze beschreiben den Zustand während der Messung.':
   (total?duration(Math.floor(total/minute))+' aktive Akkunutzung. ':'')+
   (fromWindows?'Frühere Energiepläne sind aus Windows-Protokollen abgeleitet und können inzwischen anders konfiguriert sein. ':'')+
   'Weniger als drei Abschnitte liefern nur eine erste Orientierung. Die Auswahl ändert keine Windows-Einstellung.');
}
function bindRuntime(){
 on('compare',()=>switchPage('laufzeit'));
 on('runtimeCharge',renderRuntime,'change');
 on('compareModes',()=>{byMode=true;renderRuntime()});
 on('comparePlans',()=>{byMode=false;renderRuntime()});
}

/* Optional integration tests. No fixture or browser dependency is shipped in the EXE. */
const {chromium}=require('playwright');
const assert=require('node:assert/strict');
const path=require('node:path');
const {pathToFileURL}=require('node:url');
const local=pathToFileURL(path.resolve('build/ui.html')).href;
const fixture=()=>{
 const hr=3600000,min=60000,base=+new Date(new Date().setHours(8,0,0,0));
 const at=m=>base+m*min;
 const line=[[0,51],[30,42],[90,80],[180,80],[300,54],[360,51],[420,41],[510,24],[610,80],[660,80],[720,68]];
 const rows=[];
 for(let m=0;m<=720;m+=2){
  if(m>300&&m<360)continue;
  const i=Math.max(1,line.findIndex(p=>p[0]>=m)),[x,y]=line[i-1],[u,v]=line[i];
  const pct=Math.round(y+(v-y)*(m-x)/(u-x));
  const charging=m>=30&&m<90||m>=510&&m<610;
  const plugged=m>=90&&m<180||m>=610&&m<660;
  const ac=charging||plugged;
  const events=({0:'start',30:'ac_on|charge_start',90:'charge_stop|target_reached',180:'ac_off|profile|cpu_limit',
   300:'suspend',360:'resume|gap',510:'ac_on|charge_start|cpu_limit',610:'charge_stop|target_reached',660:'ac_off|discharge_start|cpu_limit'})[m]||null;
  rows.push({ts:at(m),until:at(m),resolution:0,samples:1,origin:'monitor',pct,first_pct:pct,low_pct:pct,high_pct:pct,
   full_mwh:48000,design_mwh:55000,health_pct:87.3,cycles:182,remaining_mwh:pct*480,voltage_mv:11620,rate_mw:charging?15600:plugged?0:8822,
   ac:Number(ac),charging:Number(charging),discharging:Number(!ac),saver:0,effective_mode:2,cpu_min:5,cpu_max:ac?90:65,cpu_max_ac:90,cpu_max_dc:65,
   cpu_max_1:null,freq_mhz:0,epp:40,boost:1,screen_s:300,sleep_s:1800,plan:'Ausbalanciert',target:80,target_source:'user',
   state:charging?'charging':plugged?'plugged':'discharging',eta_min:plugged?null:charging?Math.max(1,Math.round((80-pct)*1.5)):Math.round(pct*222/68),
   eta_source:plugged?null:'rolling',events});
 }
 const planId='{381b4222-f694-41f0-9685-ff5bb260df2e}';
 rows.forEach(r=>r.plan_id=planId);
 const template={plan:'Ausbalanciert',plan_id:planId,mw:9600,ms:7200000,count:5,lower_mw:7200,upper_mw:13500,monitor_ms:3000000,windows_count:3};
 const runtime={all:{...template,ms:21600000,count:8,mw:10367,windows_count:6,plan_id:null,plan:null},plans:[template,{...template,plan:'Energiesparmodus',plan_id:'{a1841308-3541-4fab-bc81-f71556f20b4a}',mw:7000,count:2,monitor_ms:0,windows_count:2},
  {...template,plan:'High',plan_id:'{8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c}',mw:14500,count:1,monitor_ms:0,windows_count:1},
  {...template,plan:'Noch nicht gemessen',plan_id:'c',mw:null,count:0,windows_count:0,monitor_ms:0,ms:0}],
  modes:[{...template,cpu_max:65,effective_mode:2,saver:0,windows_count:0,monitor_ms:7200000}]};
 window.withoutModes=()=>{runtime.modes=[]};
 window.withoutHistory=()=>{runtime.modes=[];runtime.plans=[];runtime.all=null};
 window.simulateChanges=()=>{
  const baseTime=at(720)-4*min;
  const start=rows.at(-1);
  while(rows.at(-1).ts>=baseTime)rows.pop();
  for(let i=0;i<6;i++){
   const ac=i%2,t=baseTime+i*6500;
   rows.push({...start,ac,events:ac?'ac_on|charge_start|cpu_limit':'ac_off|charge_stop|cpu_limit',
    state:ac?'charging':'discharging',pct:80,first_pct:80,ts:t,until:t,eta_source:'settling',eta_min:null,cpu_max:ac?90:65});
  }
  rows.push({...start,ac:1,events:'stable_target',state:'charging',charging:1,pct:80,first_pct:80,remaining_mwh:38400,eta_source:'stable_target',eta_min:null,rate_mw:120});
 };
 const history={...rows[0],origin:'windows_105',state:'transition',target:null,events:'ac_off',ts:at(-1440),until:at(-1440),eta_min:null};
 const trend=[45,21,16,6,2].map((n,i)=>({...rows[0],ts:at(-n*1440),until:at(-n*1440),full_mwh:49500-i*300}));
 let receive;
 const logs=[];
 window.testMessages=logs;
 const postMessage=msg=>{
  const [id,cmd,...numbers]=msg.split('|'),args=numbers.map(Number);
  logs.push(msg);if(id==='ready')return;
  let data=true;
  if(cmd==='snapshot'){
   const [from,to]=args;
   const source=[history,...rows].filter(r=>r.until>=from&&r.ts<to);
   data={runtime,now:at(720),data:source,latest:rows.at(-1),recent:rows.filter(r=>r.events).reverse(),trend,acer:true,service:true,cap:80,
    version:'test',stats:{oldest:at(-1440*50),newest:at(720),events:10,rows:1901,compacted:14,bytes:1094848,freeBytes:10240}};
  }else if(cmd==='exportPreview')data={rows:55,events:5,summaries:2,crossing:0};
  else if(cmd==='preview')data={affected:22,written:5,events:1,overlaps:1,earliest:at(-2000),latest:at(-1200),lastId:12};
  else if(cmd==='apply')data={affected:22};
  else if(cmd==='export')data={saved:true,bytes:5500};
  else if(cmd==='cpu')data={kind:'cpu',from:Date.now()-1e4,to:Date.now(),items:[{app:'synthetic.exe',pct:1.04}]};
  else if(cmd==='energy')data={kind:'windows',count:2,first:at(0),last:at(660),from:args[0],to:args[1],items:[{app:'reader.exe',pct:52}]};
  setTimeout(()=>receive({data:{id:Number(id),data}}),3);
 };
 window.chrome=window.chrome||{};
 window.chrome.webview={addEventListener:(_name,fn)=>receive=fn,postMessage};
};
(async()=>{
 const options={headless:true,args:['--disable-background-networking','--disable-extensions','--no-default-browser-check','--no-first-run']};
 if(process.env.WBM_EDGE)options.executablePath=process.env.WBM_EDGE;
 const browser=await chromium.launch(options);
 try{
  const errors=[];
  const p=await browser.newPage({viewport:{width:1024,height:770},locale:'de-DE'});
  p.on('pageerror',err=>errors.push(err.message));
  p.on('console',msg=>{if(msg.type()==='error')errors.push(msg.text())});
  p.setDefaultTimeout(5000);
  await p.route(/^https?:/,request=>{errors.push('network');return request.abort()});
  await p.addInitScript(fixture);
  await p.goto(local);
  const el=id=>p.locator('#'+id),val=id=>el(id).innerText(),click=id=>el(id).click();
  const tab=name=>p.locator('[data-tab='+name+']').click();
  const shot=async(name,fullPage=false)=>{
   await p.waitForTimeout(170);await p.screenshot({path:'build/ui-'+name+'.png',fullPage});
  };
  await p.locator('.spot').waitFor();
  assert.equal(await val('time'),'20:00');
  assert.match(await val('caption'),/68 %/);
  assert.match(await val('instant'),/3.*42/);
  assert.equal(await p.evaluate(()=>document.querySelectorAll('[id]').length===new Set([...document.querySelectorAll('[id]')].map(e=>e.id)).size),true);
  await shot('main');
  await click('compare');
  assert.match(await val('runtimeHeadline'),/3 h 42 min/);
  assert.match(await val('runtimeList'),/3 h 24 min/);
  assert.match(await val('runtimeList'),/Erste Schätzung/);
  assert.match(await val('runtimeList'),/Noch keine ausreichend/);
  await el('runtimeCharge').selectOption('target');
  await p.waitForFunction(()=>document.querySelector('#runtimeList').innerText.includes('4 h'));
  await el('runtimeCharge').selectOption('full');
  await p.waitForFunction(()=>document.querySelector('#runtimeList').innerText.includes('5 h'));
  await click('compareModes');
  assert.match(await val('runtimeList'),/CPU-Limit 65/);
  await el('runtimeCharge').selectOption('current');
  await click('comparePlans');await tab('verlauf');
  await click('quick');
  await p.waitForFunction(()=>document.querySelector('#time').innerText==='18:10');
  assert.match(await val('caption'),/Ladeziel/);
  assert.match(await val('detailGrid'),/90 %/);
  await shot('point');
  await click('home');await click('values');
  const box=await p.locator('.scrub').boundingBox();
  await p.mouse.click(box.x+10+(box.width-20)*330/720,box.y+box.height*.45);
  assert.equal(await val('state'),'Messpause');
  await p.keyboard.press('ArrowRight');assert.equal(await val('time'),'14:00');
  await click('prev');
  await p.waitForFunction(()=>document.querySelector('#caption').textContent.includes('Windows-Protokoll'));
  await click('prev');await el('emptyChart').waitFor({state:'visible'});
  await click('now');await p.locator('.spot').waitFor();
  for(const [w,h] of [[1024,770],[980,540],[700,730],[396,780]]){
   await p.setViewportSize({width:w,height:h});
   for(const name of ['verlauf','laufzeit','akku','diagnose','daten']){
    await tab(name);await p.waitForTimeout(150);
    const overflow=await p.evaluate(()=>[...document.querySelectorAll('button,h1,h2,.caption,input,select,.entry,.grid dd,.grid dt')].filter(n=>{
      const r=n.getBoundingClientRect();return r.width>0&&(r.right>innerWidth+2||r.left< -2||n.scrollWidth>n.clientWidth+3);
    }).map(n=>n.id||n.className||n.tagName));
    if(overflow.length)errors.push([w,name,overflow]);
    if([1024,396].includes(w)||name==='verlauf')await shot(name+w,name!=='verlauf');
   }
  }
  await p.setViewportSize({width:1024,height:760});
  await tab('diagnose');
  assert.match(await val('chargeSessions'),/Ziel erreicht/);
  assert.match(await val('powerGroups'),/CPU 65 %/);
  await click('cpu');
  await p.getByText('synthetic.exe').waitFor();
  await click('forget');await el('usageBox').waitFor({state:'hidden'});
  assert.equal(await el('withUsageWrap').isVisible(),false);
  await click('energy');await p.getByText('reader.exe').waitFor();
  await tab('daten');await click('all');
  await p.waitForFunction(()=>!document.querySelector('#export').disabled);
  await click('export');
  await p.waitForFunction(()=>document.querySelector('#notice').textContent.includes('gespeichert'));
  await click('preview');await el('apply').waitFor({state:'visible'});
  assert.match(await val('previewText'),/22 Einträge/);
  await el('resolution').selectOption('custom');
  await el('resMinutes').fill('7');
  await click('preview');await el('apply').waitFor({state:'visible'});
  assert.match(await val('previewText'),/Zeitraster 7 min/);
  await el('resMinutes').fill('0');
  assert.equal(await el('confirmation').isVisible(),false);
  await click('preview');
  await p.waitForFunction(()=>document.querySelector('#notice').textContent.includes('ganze Zahl'));
  assert.equal(await el('apply').isVisible(),false);
  await el('operation').selectOption('delete');assert.equal(await el('confirmation').isVisible(),false);
  assert.equal(await el('resMinutes').isVisible(),false);
  await click('preview');await el('apply').waitFor({state:'visible'});await click('apply');
  await p.waitForFunction(()=>window.testMessages.some(x=>x.includes('|apply|')));
  await p.waitForFunction(()=>document.querySelector('#confirmation').hidden);
  await p.evaluate(()=>{window.simulateChanges();document.querySelector('#home').click()});
  await el('switchLink').waitFor();
  assert.match(await val('caption'),/Ladestand stabil/);
  assert.match(await val('caption'),/beim Abziehen/);
  assert.match(await val('instant'),/4.*00/);
  assert.match(await val('estimateLink'),/Ausbalanciert/);
  await shot('ac');
  assert.match(await val('switchLink'),/6 schnelle Netzwechsel/);
  await click('switchLink');
  assert.match(await val('switches'),/6 Netzwechsel in 33 s/);
  assert.match(await val('switches'),/65 % \/ 90 %/);
  await p.getByText('Im Verlauf ansehen').click();
  await p.waitForFunction(()=>document.querySelector('#caption').textContent.includes('Leistung wird neu gemessen'));
  await p.evaluate(()=>{window.withoutModes();document.querySelector('#home').click()});
  await p.waitForFunction(()=>document.querySelector('#caption').textContent.includes('beim Abziehen'));
  await click('compare');await click('compareModes');
  await p.waitForFunction(()=>document.querySelector('#runtimeList').textContent.includes('eigene Akkumessungen'));
  await p.evaluate(()=>{window.withoutHistory();document.querySelector('#home').click()});
  await p.waitForFunction(()=>document.querySelector('#estimateLink').textContent.includes('Noch zu wenig'));
  await click('compare');assert.match(await val('runtimeHeadline'),/noch offen/);
  assert.deepEqual(errors,[]);
  console.log('PASS UI personal runtime, plan selection, AC/DC fallback, navigation, chart interaction, estimates, time gaps, sparse data, export and retention across four sizes');
 }finally{await browser.close()}
})().catch(err=>{console.error(err);process.exitCode=1});

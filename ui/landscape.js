// Draw once per size or daylight change. No animation loop, external tiles or images.
const skies=[
 {sky:['#314969','#668fb9','#c9ccd7','#ffe0c0','#f7a887'],ranges:['#9c8b9b','#667692','#3f5977','#253a57','#14213b'],glow:'#ffdeb6',sun:'#fff8d8',shadow:'#55819e',snow:'#ffe4d5'},
 {sky:['#1b436b','#427eba','#7ab7de','#d4e4ee','#ffedcf'],ranges:['#8da6b9','#56799d','#3b5f82','#224363','#193050'],glow:'#fee5c3',sun:'#fffbea',shadow:'#5c91ad',snow:'#f9ffff'},
 {sky:['#24274f','#5e5588','#c57790','#ffb18a','#ffdc9c'],ranges:['#b66b83','#815378','#513e68','#2c3158','#171f3b'],glow:'#ffc790',sun:'#fff4c8',shadow:'#584274',snow:'#ffc594'}
];
let signature='';
function paintLandscape(canvas,minutes){
 const w=canvas.clientWidth,h=canvas.clientHeight,period=minutes<360?2:minutes<665?0:minutes<990?1:2;
 if(!w||!h)return;
 const small=w<560,ratio=Math.min(2,window.devicePixelRatio||1),p=skies[period];
 const key=[w,h,period,ratio].join('-');if(key===signature)return;signature=key;
 canvas.width=Math.round(w*ratio);canvas.height=Math.round(h*ratio);
 const g=canvas.getContext('2d',{alpha:false,willReadFrequently:true});g.scale(ratio,ratio);
 let seed=1051705;
 const rand=()=>{seed=(1664525*seed+1013904223)>>>0;return seed/4294967296};
 const grad=(x,y,x2,y2,stops)=>{const a=g.createLinearGradient(x,y,x2,y2);stops.forEach(([at,col])=>a.addColorStop(at,col));return a};
 const rect=(c,x,y,ww,hh)=>{g.fillStyle=c;g.fillRect(x,y,ww,hh)};
 const disc=(cx,cy,r,col)=>{g.fillStyle=col;g.beginPath();g.arc(cx,cy,r,0,Math.PI*2);g.fill()};
 const poly=(c,path)=>{g.beginPath();g.moveTo(path[0][0],path[0][1]);path.slice(1).forEach(z=>g.lineTo(z[0],z[1]));g.closePath();g.fillStyle=c;g.fill()};
 const sx=(small?.773:.752)*w,sy=h*(small?.443:period===2?.372:period===0?.345:.303);
 const sunR=Math.min(w*.067,h*(period===2?.069:.055)),water=.655*h;
 rect(grad(0,0,0,h,[[0,p.sky[0]],[.16,p.sky[1]],[.34,p.sky[2]],[.49,p.sky[3]],[.63,p.sky[4]],[.78,p.shadow],[1,'#0d162a']]),0,0,w,h);
 const glow=g.createRadialGradient(sx,sy,0,sx,sy,h*.46);
 [[0,p.glow+'f6'],[.16,p.glow+'ac'],[.5,p.glow+'34'],[1,p.glow+'00']].forEach(z=>glow.addColorStop(...z));
 rect(glow,0,0,w,h);
 if(period===2)for(let k=0;k<88;k++){const x=w*rand(),y=h*.248*rand();g.globalAlpha=.12+rand()*.45;disc(x,y,.23+rand()*.74,'#fff5ee')}
 g.globalAlpha=1;
 disc(sx,sy,sunR,p.sun);
 for(let c=0;c<22;c++){
  const y=h*(.18+rand()*.35),x=w*(.12+rand()*.94),l=w*(.03+rand()*.21);
  const col=grad(x-l,y,x+l,y,[[0,p.snow+'00'],[.62,p.snow+'55'],[1,p.snow+'00']]);
  g.globalAlpha=rand()*.59+.07;
  for(let k=0;k<2+rand()*2;k++){const off=rand()*7,stretch=rand()*.5+.5;
   poly(col,[[x-l*stretch,y+off],[x-l*.1,y-2+off],[x+l,y+off-2],[x+l*.07,y+off+1.6]])}
 }
 g.globalAlpha=1;
 function rough(a,b,amp,arr){
  if(b[0]-a[0]<2.1){arr.push(a);return}
  const f=.42+rand()*.16;
  const mid=[a[0]+(b[0]-a[0])*f,a[1]+(b[1]-a[1])*f+amp*(rand()-.5)];
  rough(a,mid,amp*.61,arr);rough(mid,b,amp*.61,arr)
 }
 function ridge(profile,amp,clr,trees=0,roughness=1){
  const knots=profile.map(([x,y])=>[x*w,y*h+(small?Math.max(0,.64-y)*.24*h:0)]);
  const pts=[];
  for(let k=1;k<knots.length;k++)rough(knots[k-1],knots[k],amp*h,pts);
  pts.push(knots[knots.length-1]);
  poly(clr,[...pts,[pts[pts.length-1][0],h],[pts[0][0],h]]);
  if(trees){
   g.beginPath();
   for(let j=0;j<pts.length;j++){
    const [x,y]=pts[j];const high=trees*(.11+.95*rand()**2)*roughness;
    g.moveTo(x,y-high);for(let n=0;n<6;n++){const span=(n+1)*high*(.015+.009*rand()),yy=y-high+high*((n+1)*.172);g.lineTo(x+span,yy);g.lineTo(x+span*.43,yy-high*.045)}
    g.lineTo(x,y+3);
    for(let n=5;n>=0;n--){const span=(n+1)*high*(.015+.009*rand()),yy=y-high+high*((n+1)*.172);g.lineTo(x-span,yy);g.lineTo(x-span*.43,yy-high*.13)}
    g.closePath()
   }
   g.fillStyle=clr;g.fill()
  }
  return pts
 }
 ridge([[-.02,.36],[.25,.44],[.39,.31],[.46,.43],[.545,.28],[.61,.43],[.654,.4],[.697,.465],[.731,.418],[.77,.454],[.856,.32],[.98,.45],[1.02,.32]],.036,p.ranges[0]);
 function coords(v){return v.map(([x,y])=>[x*w,y*h+(small?Math.max(0,.64-y)*.24*h:0)])}
 const alpine=[[-.01,.36],[.13,.418],[.28,.32],[.382,.492],[.441,.381],[.472,.408],[.532,.313],[.555,.343],[.59,.396],[.619,.386],[.67,.452],[.729,.529],[.8,.46],[.848,.356],[.869,.38],[.941,.241],[1.01,.37]];
 const mtn=ridge(alpine,.032,p.ranges[1]);
 g.save();
 g.beginPath();mtn.forEach(([x,y],j)=>j?g.lineTo(x,y):g.moveTo(x,y));g.lineTo(w,h);g.lineTo(0,h);g.closePath();g.clip();
 const rock=grad(0,.26*h,0,.58*h,[[0,p.snow+'ed'],[.46,p.snow+'61'],[1,p.snow+'00']]);
 for(const [x,y,s] of [[.28,.32,1],[.441,.381,1],[.532,.313,1],[.619,.386,1],[.848,.356,-1],[.941,.241,-1]]){
   const face=[[x,y-.025],[x+s*.008,y+.045],[x+s*.003,y+.052],[x+s*.048,y+.151],[x+s*.038,y+.109],[x+s*.115,y+.196],[x+s*.07,y+.066],[x+s*.041,y+.005]];
   poly(rock,coords(face));
   for(let a=0;a<15;a++){
     const px=x+s*(rand()-.25)*.061,py=y+rand()*.053,span=(.021+rand()*.085);
     g.globalAlpha=.1+.43*rand();poly(rock,coords([[px,py],[px+span*s*.33,py+span*.74],[px+s*span*.44,py+span*.85],[px+s*span*.58,py+span*1.52],[px+s*span*.06,py+span*.47]]));
   }
   g.globalAlpha=1
 }
 g.restore();
 rect(grad(0,h*.45,0,h*.69,[[0,p.sky[3]+'00'],[.75,p.sky[3]+'63'],[1,p.sky[3]+'08']]),0,h*.45,w,h*.24);
 ridge([[-.01,.45],[.09,.375],[.17,.43],[.27,.409],[.376,.511],[.446,.468],[.55,.554],[.601,.541],[.678,.595],[.757,.583],[.81,.517],[.866,.504],[.95,.392],[1.03,.389]],.029,p.ranges[2],4);
 ridge([[-.01,.436],[.124,.503],[.23,.482],[.354,.573],[.51,.606],[.63,.651],[.71,.644],[.868,.559],[1.01,.472]],.017,p.ranges[3],7);
 rect(grad(0,water,0,h,[[0,p.shadow],[.3,p.ranges[3]],[1,'#0d162a']]),0,water,w,h-water);
 for(let y=0;y<130;y++){
   const pr=rand()**1.7,x=sx+(rand()-.5)*w*(.09+pr*.51),l=w*.05*(.03+rand()**2);
   g.globalAlpha=(1-pr)*.44*rand();
   rect(p.sky[3],x-l/2,water+pr*h*.29,l,.35+rand()*.85);
 }
 g.globalAlpha=1;
 ridge([[-.05,.406],[.073,.506],[.174,.527],[.24,.583],[.33,.625],[.426,.647],[.559,.69]],.021,p.ranges[4],h*.041);
 ridge([[.798,.673],[.89,.622],[.99,.53],[1.03,.508]],.012,p.ranges[4],h*.047);
 ridge([[-.03,.53],[.086,.582],[.128,.644],[.263,.684],[.331,.716]],.015,'#101b31',h*.066);
 ridge([[.865,.73],[.932,.674],[1.05,.6]],.012,'#101b31',h*.08);
 function tree(x,y,l,col){
  rect(col,x-l*.008,y-l,l*.016,l);
  for(let a=0;a<42;a++){
   const f=(a+1)/44,yy=y-l+f*l*.89,span=(.012+f*.132)*l*(.55+rand()*.55);
   for(const side of [-1,1]){
    const d=span*side*(.66+rand()*.55),lift=f*l*(.053+rand()*.064);
    poly(col,[[x,yy-l*.04],[x+d,yy+lift],[x+d*.4,yy+lift*.78],[x+d*.8,yy+lift+l*.029],[x,yy+l*.018]])
   }
  }
 }
 const ink='#101a2e';
 for(const [x,y,hgt] of [[.012,.656,.283],[.042,.651,.175],[.079,.667,.215],[.123,.677,.125],[.966,.715,.211],[.993,.708,.256],[.918,.732,.114]])tree(x*w,y*h,h*hgt*(small?.57:1),ink);
 const blanket=grad(0,0,w*.7,0,[[0,'#111a35c9'],[.41,'#15234190'],[.73,'#161c3c28'],[1,'#161d3b00']]);
 rect(blanket,0,0,w,h);
 rect(grad(0,0,0,h,[[0,'#07122952'],[.22,'#1a1b3400'],[.52,'#0d162a00'],[.635,'#0d162a32'],[.725,'#0d162a92'],[.94,'#0d162af9'],[1,'#0d162a']]),0,0,w,h);
 if(small)rect(grad(0,0,0,h*.54,[[0,'#0d1d362c'],[.75,'#0d1d364c'],[1,'#0d1d3600']]),0,0,w,h*.54);
 for(const [x,y,sk] of [[.662,.284,1],[.692,.263,.69],[.63,.312,.55]]){
   const d=sk*Math.min(w/110,8),xx=x*w,yy=(y+(small?.07:0))*h;
   g.beginPath();g.moveTo(xx-d,yy-d*.38);g.quadraticCurveTo(xx-d*.25,yy-d*.37,xx,yy+d*.18);g.quadraticCurveTo(xx+d*.3,yy-d*.56,xx+d,.0+yy-d*.58);g.strokeStyle='#363153d6';g.lineWidth=Math.max(1,d*.21);g.stroke()
 }

}

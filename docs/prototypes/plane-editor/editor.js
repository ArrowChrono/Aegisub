'use strict';
const $ = id => document.getElementById(id);
const stage = $('stage');
const icons = {
  lock:'M5 10h14v11H5zM8 10V7a4 4 0 1 1 8 0v3m-4 4v3',
  undo:'M9 4 3 10l6 6M3 10h11q7 0 7 10', redo:'M15 4l6 6-6 6m6-6H10q-7 0-7 10',
  reset:'M4 5v6h6M4 11a8 8 0 1 1 2 7', help:'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M9 9a3 3 0 1 1 4 3q-1 0-1 2m0 3v.1',
  grid:'M3 3h18v18H3zM9 3v18m6-18v18M3 9h18M3 15h18', eye:'M2 12Q12-3 22 12 12 27 2 12ZM15 12a3 3 0 1 1-6 0 3 3 0 1 1 6 0',
  panel:'M3 4h18v16H3zM15 4v16', quad:'M4 7v10m2 2h12m2-2V7m-2-2H6M2 3h4v4H2zM18 3h4v4h-4zM2 17h4v4H2zM18 17h4v4h-4z',
  target:'M3 9V3h6m6 0h6v6m0 6v6h-6m-6 0H3v-6M8 12a4 4 0 1 0 8 0 4 4 0 1 0-8 0', check:'M4 12l5 5L20 6',
  prev:'M5 5v14M19 5 9 12l10 7z',next:'M19 5v14M5 5l10 7-10 7z',play:'M6 4 19 12 6 20Z',pause:'M6 5h3v14H6zM15 5h3v14h-3z',
  loop:'M3 12V9q0-3 3-3h14m-4-4 4 4-4 4m5 2v3q0 3-3 3H4m4 4-4-4 4-4',close:'M6 6l12 12M18 6 6 18'
};
function icon(button, name, label='') {
  if (button.dataset.drawn===name+label) return;
  button.dataset.drawn=name+label;
  const fill=['play','pause'].includes(name)?'currentColor':'none';
  button.innerHTML='<svg viewBox="0 0 24 24" aria-hidden="true" fill="'+fill+'" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round" stroke-linecap="round"><path d="'+icons[name]+'"/></svg>';
  if(label) button.append(label);
  else button.setAttribute('aria-label',button.title);
}
document.querySelectorAll('[data-icon]').forEach(el=>icon(el,el.dataset.icon,el.textContent));
const swatches=[...document.querySelectorAll('[data-color]')];
const fps=24, last=143, drift=[76,100], baseFrame=24;
const initialBox=[[394,211],[852,231],[852,333],[394,313]];
const defaults=()=>({text:'海风车站',weight:'700',size:87,color:'#182f3b',fit:true,
  fixed:structuredClone(initialBox), moving:null, region:null,tracked:false,seed:baseFrame,
  repairs:{},range:null,clean:false});
let state=defaults(), frame=baseFrame, playing=false, loop=true, grid=false, guides=true;
let locked=false;
let selected='text', handle=-1, drawing=false, editing=false, preview=false, job=null, drag=null;
let history=[], future=[], noticeTimer, lastInput=null;
const pressed=(id,value)=>$(id).setAttribute('aria-pressed',String(value));
const clamp=(v,lo,hi)=>Math.max(lo,Math.min(v,hi));
const add=([x,y],[u,v])=>[x+u,y+v];
const sub=([x,y],[u,v])=>[x-u,y-v];
const mul=([x,y],s)=>[x*s,y*s];
const distance=(a,b)=>Math.hypot(...sub(a,b));
const shift=(q,d)=>q.map(p=>add(p,d));
const mid=(a,b)=>mul(add(a,b),.5);
function notice(text){
  clearTimeout(noticeTimer); $('notice').textContent=text; $('notice').hidden=false;
  noticeTimer=setTimeout(()=>$('notice').hidden=true,2400);
}
function remember(before=state){
  history.push(structuredClone(before)); if(history.length>80) history.shift();
  future=[]; lastInput=null;
}
function change(fn){remember();fn();render()}
function restoreHistory(from,to){
  if(!from.length || job) return;
  pause(); to.push(state); state=from.pop(); lastInput=null; preview=locked=false; chooseText();render();
}
function chooseText(){selected='text';drawing=editing=false;handle=-1}
function selectArea(){pause();chooseText();selected='region';guides=true;drawing=!state.region;render();stage.focus({preventScroll:true})}

// Same camera motion for artwork and tracked objects. Static coordinates stay in screen space.
function camera(t,stabilize=locked && state.tracked && !preview){
  if(stabilize) return new DOMMatrix();
  const u=(t-baseFrame)/last, angle=.093*u+.027*Math.sin(7*u), zoom=1+.11*u;
  const a=zoom*Math.cos(angle), b=zoom*Math.sin(angle);
  return new DOMMatrix([a,b,-b,a,112*u+33*Math.sin(6*u),30*Math.sin(8*u)]);
}
function map(point,m){const p=m.transformPoint(new DOMPoint(point[0]-640,point[1]-360));return [p.x+640,p.y+360]}
function world(p){return map(p,camera(frame).inverse())}
function screen(p){return map(p,camera(frame))}
function driftAt(t){return !state.clean && t>drift[0] && t<drift[1] ? (1-Math.abs(t-88)/12)*26 : 0}
function correction(t){
  const keys=Object.keys(state.repairs).map(Number).sort((a,b)=>a-b);
  const zero=initialBox.map(()=>[0,0]);
  if(!keys.length) return zero;
  const lo=keys.filter(k=>k<=t).at(-1), hi=keys.find(k=>k>=t);
  if(lo===undefined||hi===undefined) return zero;
  if(lo===hi) return state.repairs[lo];
  return zero.map((_,i)=>add(mul(state.repairs[lo][i],(hi-t)/(hi-lo)),mul(state.repairs[hi][i],(t-lo)/(hi-lo))));
}
function outline(t=frame){
  if(!state.tracked) return state.fixed;
  const delta=correction(t), m=camera(t);
  return state.moving.map((p,i)=>map(add(add(p,delta[i]),[0,driftAt(t)]),m));
}
function region(){return state.region?.map(screen)}
function valid(q){
  return q.every((p,i)=>{
    const [a,b]=sub(q[(i+1)%4],p),[c,d]=sub(q[(i+2)%4],p);
    return a*d-b*c>650 && Math.hypot(a,b)>22;
  });
}
// Project the text plane onto four independent corners using a unit-square homography.
function project(q){
  const [[x,y],[u,v],[r,s],[j,k]]=q;
  const a=u-r,b=j-r,c=v-s,d=k-s,det=a*d-b*c;
  const g=((x-u+r-j)*d-(y-v+s-k)*b)/det, h=((y-v+s-k)*a-(x-u+r-j)*c)/det;
  const X=u*(1+g)-x,Y=v*(1+g)-y,U=j*(1+h)-x,V=k*(1+h)-y;
  const scale=stage.clientWidth/1280;
  $('type').style.transform='matrix3d('+[X*scale/460,Y*scale/460,0,g/460,U*scale/114,V*scale/114,0,h/114,0,0,1,0,x*scale,y*scale,0,1]+')';
  return (i,l)=>[(x+i*X+l*U)/(1+g*i+h*l),(y+i*Y+l*V)/(1+g*i+h*l)];
}
function points(q){return [...q,...q.map((p,i)=>mid(p,q[(i+1)%4]))]}
function handles(q,kind,active){
  const color=kind==='region'?'#ffd24b':editing?'#ff913d':'#1a92ff';
  const unit=1280/stage.clientWidth;
  const dash=kind==='region'?'stroke-dasharray="8 5"':'';
  const p=q.join(' ');
  let s='<polygon points="'+p+'" stroke="#071a334f" stroke-width="3" vector-effect="non-scaling-stroke" fill="none" '+dash+'/>';
  s+='<polygon points="'+p+'" vector-effect="non-scaling-stroke" fill="'+color+'" fill-opacity="'+(kind==='region'?.12:.035)+'" stroke="'+color+'" stroke-width="'+(active?2:1.3)+'" '+dash+'/>';
  if(!active) return s;
  points(q).forEach(([x,y],i)=>{
    const r=(i<4?5:3.5)*unit;
    if(handle===i) s+='<circle cx="'+x+'" cy="'+y+'" r="'+10*unit+'" fill="none" stroke="'+color+'" stroke-width="'+unit*2+'"/>';
    s+='<rect x="'+(x-r)+'" y="'+(y-r)+'" width="'+2*r+'" height="'+2*r+'" rx="'+unit*1.5+'" fill="white" stroke="'+color+'" stroke-width="'+unit*2+'"/>';
  });
  return s;
}
function paint(){
  const scale=stage.clientWidth/1280, m=camera(frame);
  $('photo').style.transform='matrix('+[m.a,m.b,m.c,m.d,m.e*scale,m.f*scale]+')';
  const q=outline(), ok=valid(q), show=guides&&!preview;
  $('type').hidden=!ok;
  let svg='';
  if(ok){
    const point=project(q);
    if(show && grid){
      for(let i=1;i<6;i++) svg+='<path d="M'+point(i/6,0)+'L'+point(i/6,1)+'M'+point(0,i/6)+'L'+point(1,i/6)+'" stroke="#008affbb" vector-effect="non-scaling-stroke"/>';
    }
  }
  if(show && state.region) svg+=handles(region(),'region',selected==='region');
  if(show)svg+=handles(q,'text',selected==='text'&&!drawing);
  $('guide').innerHTML=svg;
  $('scope').textContent=preview?'成片预览':editing?'只修本行 · '+state.range.join('–')+' 帧':drawing?'拖动框选纹理':job?'模拟跟踪中 '+job.percent+'%':'';
  $('needle').style.left=(frame/last*100)+'%';
  $('clock').textContent='00:00:'+String(Math.floor(frame/fps)).padStart(2,'0')+':'+String(frame%fps).padStart(2,'0');
  $('frame').textContent='帧 '+frame;
  $('ruler').setAttribute('aria-valuenow',frame);
}
function render(){
  const q=outline(), hasTrack=!!state.moving, busy=!!job;
  const invalidKey=state.tracked && Object.keys(state.repairs).find(t=>!valid(outline(+t)));
  const invalid=!state.text.trim()?'请输入字幕':!valid(q)?'请拉开重叠或交叉的角点':invalidKey?'请修正第 '+invalidKey+' 帧的字框':'';
  $('type').hidden=false;
  const span=$('type').firstElementChild;
  span.textContent=state.text; span.style.fontWeight=state.weight;span.style.fontSize=state.size+'px';span.style.color=state.color;
  span.style.transform=state.fit?'scaleX('+Math.min(1.45,415/Math.max(1,span.offsetWidth))+')':'none';
  $('lineLabel').textContent='01　'+state.text;
  for(const [id,v] of Object.entries({caption:state.text,weight:state.weight,custom:state.color,size:state.size})) if($(id).value!==String(v)) $(id).value=v;
  $('sizeValue').value=state.size+' px';
  $('fitNote').textContent=state.fit?'更改译文时，文字自动适配当前宽度。':'保持字距和字号，长文本可能超出字框。';
  for(const el of swatches)el.setAttribute('aria-pressed',el.dataset.color===state.color);
  for(const [id,value] of Object.entries({fit:state.fit,keep:!state.fit,grid,eye:guides,loop,object:selected==='text',track:selected==='region',panel:!$('inspector').hidden,repair:editing,useTrack:state.tracked}))pressed(id,value);
  $('undo').disabled=!history.length||busy;$('redo').disabled=!future.length||busy;
  $('trackState').textContent=busy?'分析中':state.tracked?'跟随轨迹':hasTrack?'仅静态':state.region?'待跟踪':'未添加';
  $('trackNote').textContent=state.tracked?'拖动时间轴彩色条选择修正范围。调整译文会保留轨迹。':state.region?'黄色框只用于取样，拖动它不会移动字幕。':'要让字跟着站牌走？框选左侧的 07 图标，或试用建议区域。';
  $('suggest').hidden=!!state.region;$('regionTools').hidden=!state.region;
  $('issue').hidden=!state.tracked||state.clean;
  $('issue').textContent=Object.keys(state.repairs).length?'回看修正 · 第 88 帧':'查看漂移 · 第 88 帧';
  $('useTrack').hidden=!hasTrack||preview;
  $('useTrack').textContent=state.tracked?'跟随轨迹 ✓':'恢复跟随';
  $('useTrack').title=state.tracked?'按当前帧切换到静态贴字':'切回保留的运动轨迹';
  icon($('track'),'target',busy?'停止':drawing?'取消框选':state.region?hasTrack?'重新跟踪':'开始跟踪':'添加跟踪');
  icon($('apply'),'check',preview?'继续编辑':'应用');
  $('apply').disabled=busy||drawing||!!invalid;
  $('hint').textContent=invalid||(busy?'正在模拟镜头运动…':preview?'已应用 · 播放检查效果':drawing?'在 07 图标周围拉一个框':editing?'在选段内拖角，区间两端保持不动':selected==='region'?'拖动黄框调整取样位置':state.tracked?'拖动字框调整整段排版':'拖角调透视，拖框内移动');
  $('hint').classList.toggle('warn',!!invalid);
  $('summary').textContent=preview?'已应用 · 1 行':state.tracked?'跟随轨迹 · 1 行':'静态贴字 · 1 行';
  $('inspector').inert=preview||busy;
  $('inspector').classList.toggle('inactive',preview||busy);
  for(const id of ['prev','next','play'])$(id).disabled=busy;
  for(const id of ['grid','eye','object','useTrack','panel'])$(id).disabled=busy||preview;
  $('track').hidden=preview;
  $('lock').hidden=preview||!state.tracked||busy;
  pressed('lock',locked);
  $('repairTools').hidden=preview||!state.tracked||busy;
  $('interval').textContent=(state.range||drift).join('–')+' 帧';
  $('repair').textContent=editing?'结束修正':'只修本行';
  $('retrack').hidden=editing;
  $('coverage').hidden=!state.tracked;
  if(state.tracked){
    function band(tag,[a,b]){return '<'+tag+' style="left:'+a/last*100+'%;width:'+(b-a)/last*100+'%"></'+tag+'>'}
    $('coverage').innerHTML=(state.clean?'':band('b',drift))+(state.range?band('em',state.range):'')+
      [state.seed,...Object.keys(state.repairs)].map((t,i)=>'<span style="left:'+t/last*100+'%">'+(i?'◆':'●')+'</span>').join('');
    $('coverage').setAttribute('aria-valuetext',state.range?state.range.join(' 到 ')+' 帧':'未选段');
    $('coverage').setAttribute('aria-valuenow',state.range?.[0]||0);
  }
  paint();
}

function inside(q,p){
  return q.every(([x,y],i)=>{const [u,v]=q[(i+1)%4];return (u-x)*(p[1]-y)>(v-y)*(p[0]-x)});
}
function hit(p){
  const items={text:outline(),region:region()};
  const order=selected==='text'?['text','region']:['region','text'];
  for(const kind of order){
    if(!items[kind] || (editing&&kind!=='text'))continue;
    const ds=points(items[kind]).map(a=>distance(a,p));
    const closest=Math.min(...ds);
    if(closest<12*1280/stage.clientWidth)return {kind,index:ds.indexOf(closest)};
    if(inside(items[kind],p))return {kind,index:-1};
  }
}
function position(e){
  const box=stage.getBoundingClientRect();
  return [clamp((e.clientX-box.left)/box.width*1280,0,1280),clamp((e.clientY-box.top)/box.height*720,0,720)];
}
function rectangle(a,b){
  const x=Math.min(a[0],b[0]), y=Math.min(a[1],b[1]),u=Math.max(a[0],b[0]),v=Math.max(a[1],b[1]);
  return [[x,y],[u,y],[u,v],[x,v]];
}
function adjust(q,index,d,box){
  if(index<0)return shift(q,d);
  if(box){
    const a=q[0].slice(), b=q[2].slice();
    if([0,3,7].includes(index))a[0]=Math.min(a[0]+d[0],b[0]-24);
    if([0,1,4].includes(index))a[1]=Math.min(a[1]+d[1],b[1]-24);
    if([1,2,5].includes(index))b[0]=Math.max(b[0]+d[0],a[0]+24);
    if([2,3,6].includes(index))b[1]=Math.max(b[1]+d[1],a[1]+24);
    return rectangle(a,b);
  }
  const moved=index<4?[index]:[index-4,(index-3)%4];
  return q.map((p,i)=>moved.includes(i)?add(p,d):p);
}
function updateShape(q){
  if(selected==='region'){state.region=q.map(world);return}
  if(!state.tracked){state.fixed=q;return}
  const local=shift(q.map(world),[0,-driftAt(frame)]);
  if(editing){
    for(const end of state.range)state.repairs[end]=initialBox.map(()=>[0,0]);
    state.repairs[frame]=local.map((p,i)=>sub(p,state.moving[i]));
  }else{
    const delta=correction(frame);
    state.moving=local.map((p,i)=>sub(p,delta[i]));
  }
}
function editableFrame(){
  if(!editing || frame>state.range[0] && frame<state.range[1])return true;
  notice('请在两个固定帧之间调整');return false;
}
stage.onpointerdown=e=>{
  if(job||preview||drag||e.button!==0)return;
  pause();guides=true;stage.focus({preventScroll:true});
  const start=position(e), h=drawing?{kind:'region',index:-1}:hit(start);
  if(!h || !editableFrame()){render();return}
  selected=h.kind;handle=h.index;
  drag={start,id:e.pointerId,q:selected==='text'?outline():region(),before:structuredClone(state),changed:false};
  stage.setPointerCapture(e.pointerId);render();
};
stage.onpointermove=e=>{
  const p=position(e);
  if(!drag){
    const h=hit(p);
    stage.style.cursor=job||preview?'default':drawing?'crosshair':!h?'default':h.index<0?'move':['nwse','nesw','nwse','nesw','ns','ew','ns','ew'][h.index]+'-resize';return;
  }
  if(e.pointerId!==drag.id)return;
  const d=sub(p,drag.start);if(!drag.changed && Math.hypot(...d)<1)return;
  drag.changed=true;
  updateShape(drawing?rectangle(drag.start,p):adjust(drag.q,handle,d,selected==='region'));
  paint();
};
function finishGesture(cancel){
  if(!drag)return;
  const gesture=drag;drag=null;
  if(stage.hasPointerCapture(gesture.id))stage.releasePointerCapture(gesture.id);
  if(!cancel&&gesture.changed&&(!drawing||valid(state.region))){
    remember(gesture.before);drawing=false;
  }else{
    state=gesture.before;
    if(drawing&&!cancel)notice('取样区太小，请重新拉框');
  }
  render();
}
stage.onpointerup=e=>{if(drag?.id===e.pointerId){stage.onpointermove(e);finishGesture(false)}};
stage.onpointercancel=stage.onlostpointercapture=()=>finishGesture(true);
function nudge(e){
  const dir={ArrowLeft:[-1,0],ArrowRight:[1,0],ArrowUp:[0,-1],ArrowDown:[0,1]}[e.key];
  if(!dir||drawing||preview||job||drag)return;
  e.preventDefault();pause();if(!editableFrame())return;
  change(()=>updateShape(adjust(selected==='text'?outline():region(),handle,mul(dir,e.shiftKey?.1:e.altKey?10:1),selected==='region')));
}
stage.onkeydown=e=>{
  if(e.key==='Tab'&&!drawing&&!preview&&!job){
    const n=handle+(e.shiftKey?-1:1);
    if(n>=0&&n<8){e.preventDefault();handle=n;guides=true;render()}else{handle=-1;paint()}
  }else nudge(e);
};

let animation;
function pause(){playing=false;cancelAnimationFrame(animation);$('play').title='播放 (空格)';icon($('play'),'play')}
function seek(t){pause();frame=clamp(Math.round(t),0,last);render()}
function togglePlay(){
  if(job||drag)return;
  if(playing)return pause();
  if(frame===last)frame=0;
  playing=true;$('play').title='暂停 (空格)';icon($('play'),'pause');
  const start=performance.now(), first=frame;
  function tick(now){
    if(!playing)return;
    const t=first+Math.floor((now-start)*fps/1000);
    if(t>last&&!loop)return seek(last);
    const next=t%(last+1);if(next!==frame){frame=next;paint()}
    animation=requestAnimationFrame(tick);
  }
  animation=requestAnimationFrame(tick);
}
$('play').onclick=togglePlay;$('prev').onclick=()=>seek(frame-1);$('next').onclick=()=>seek(frame+1);
$('loop').onclick=()=>{loop=!loop;render()};
for(let i=0;i<6;i++){
  const tick=document.createElement('span');tick.style.left=i*100/6+'%';tick.textContent='00:0'+i;$('ticks').append(tick);
}
for(let i=0;i<16;i++){
  const tile=document.createElement('span');tile.style.backgroundPosition=(95-i*6)+'% 46%';$('film').append(tile);
}
function at(e){const r=$('ruler').getBoundingClientRect();return clamp(Math.round((e.clientX-r.left)/r.width*last),0,last)}
$('ruler').onpointerdown=e=>{if(!job){$('ruler').setPointerCapture(e.pointerId);seek(at(e))}};
$('ruler').onpointermove=e=>{if($('ruler').hasPointerCapture(e.pointerId))seek(at(e))};
$('ruler').onkeydown=e=>{
  const t={ArrowLeft:frame-1,ArrowRight:frame+1,Home:0,End:last}[e.key];
  if(t!==undefined){e.preventDefault();seek(t)}
};
function rangeAt(t){return [clamp(t-12,0,last-24),clamp(t+12,24,last)]}
function setRange(range){
  if(job||preview)return;
  editing=false; state.range=range;
  seek((range[0]+range[1])/2);
}
let startFrame;
$('coverage').onpointerdown=e=>{
  if(job||preview)return;
  pause(); startFrame=at(e);$('coverage').setPointerCapture(e.pointerId);
};
$('coverage').onpointermove=e=>{
  if(!$('coverage').hasPointerCapture(e.pointerId))return;
  const t=at(e); if(Math.abs(t-startFrame)>=2)setRange([Math.min(startFrame,t),Math.max(startFrame,t)]);
};
$('coverage').onpointerup=e=>{
  if(!$('coverage').hasPointerCapture(e.pointerId))return;
  const t=at(e);
  if(Math.abs(t-startFrame)<2)setRange(t>=76&&t<=100?drift:rangeAt(t));
  else setRange([Math.min(startFrame,t),Math.max(startFrame,t)]);
};
$('coverage').onkeydown=e=>{
  const d={ArrowLeft:-1,ArrowRight:1}[e.key];if(!d)return;
  e.preventDefault();const [a,b]=state.range||drift;
  setRange(e.shiftKey?[a,clamp(b+d,a+2,last)]:[clamp(a+d,0,b-2),b]);
};
$('issue').onclick=()=>setRange(drift);
$('repair').onclick=()=>{
  pause();if(editing){editing=false;render();return}
  const range=state.range||drift,keys=Object.keys(state.repairs).map(Number);
  if(keys.length&&(keys[0]!==range[0]||keys.at(-1)!==range[1])){
    setRange([keys[0],keys.at(-1)]);notice('已回到本行原修正段，撤销修正后可更改范围');return;
  }
  chooseText();guides=true;state.range=range;editing=true;
  if(frame<=range[0]||frame>=range[1])frame=Math.round((range[0]+range[1])/2);
  render();stage.focus({preventScroll:true});
};
function stopJob(){if(job)clearInterval(job.timer);job=null;render()}
function analyze(part){
  pause();chooseText();guides=true;
  const seed=frame, q=outline();
  if(!valid(q)){notice('请先修正字幕框');return}
  const range=state.range||drift;
  const fixes=Object.keys(state.repairs).map(Number);
  const replaceKeys=fixes.length && range[0]<=fixes[0] && range[1]>=fixes.at(-1);
  job={percent:0,timer:setInterval(()=>{
    job.percent+=5;
    if(job.percent<100){paint();return}
    stopJob();remember();
    if(!part){
      state.seed=seed;state.tracked=true;state.clean=false;
      state.moving=shift(q.map(world),[0,-driftAt(seed)]);
      state.range=null;
    }else{
      if(range[0]<=76&&range[1]>=100)state.clean=true;
      state.range=range;frame=Math.round((range[0]+range[1])/2);
    }
    if(!part||replaceKeys)state.repairs={};
    render();
    notice(part?'已重跟本行选段，区间外保持不变':'已模拟跟踪 144 帧，点击橙色区间检查漂移');
  },55)};render();
}
$('retrack').onclick=()=>{
  pause();
  const [a,b]=state.range||drift;
  if(!state.clean&&a<100&&b>76&&(a>76||b<100)){
    setRange(drift);notice('已选完整漂移段，再点重跟以保留两端位置');return;
  }
  const keys=Object.keys(state.repairs).map(Number);
  const replaces=keys.length && a<=keys[0] && b>=keys.at(-1);
  if(keys.length && !replaces && a<keys.at(-1) && b>keys[0]){
    setRange([Math.min(a,keys[0]),Math.max(b,keys.at(-1))]);notice('已扩展至完整修正段，请确认范围');return;
  }
  $('confirmText').textContent='第 1 行 · '+a+'–'+b+' 帧。两端固定，区间外保持不变。'+(replaces?'此段的手动修正将被替换。':'');
  $('confirmBox').returnValue='cancel';$('confirmBox').showModal();
};
$('confirmBox').onclose=()=>{if($('confirmBox').returnValue==='ok')analyze(true)};
$('track').onclick=()=>{
  if(job){stopJob();notice('已停止，原结果已保留');return}
  if(drawing){chooseText();render();return}
  if(!state.region)return selectArea();
  analyze(false);
};
$('suggest').onclick=()=>{remember();state.region=rectangle([248,218],[389,360]);selectArea()};
$('pick').onclick=selectArea;$('draw').onclick=()=>{selectArea();drawing=true;render()};
$('object').onclick=()=>{pause();chooseText();guides=true;render();stage.focus({preventScroll:true})};
$('useTrack').onclick=()=>{
  pause();chooseText();locked=false;change(()=>{if(state.tracked)state.fixed=outline();state.tracked=!state.tracked});
  notice(state.tracked?'已恢复运动轨迹':'整行改用当前字框，已保留原轨迹');
};
$('restore').onclick=()=>{
  pause();chooseText();change(()=>{
    if(state.tracked){state.moving=structuredClone(initialBox);state.repairs={}}
    else state.fixed=structuredClone(initialBox);
  });
};
$('apply').onclick=()=>{
  pause();chooseText();preview=!preview;
  if(preview){guides=true;notice('已应用到本页 · 点播放检查成片')}
  render();
};
$('undo').onclick=()=>restoreHistory(history,future);$('redo').onclick=()=>restoreHistory(future,history);
$('reset').onclick=()=>{
  pause();stopJob();remember();locked=false;state=defaults();frame=baseFrame;preview=false;guides=true;grid=false;loop=true;chooseText();$('notice').hidden=true;render();
};
$('panel').onclick=()=>{
  $('inspector').hidden=!$('inspector').hidden;
  $('workspace').classList.toggle('closed',$('inspector').hidden);render();
};
$('lock').onclick=()=>{locked=!locked;render();notice(locked?'视角已锁定，只影响预览':'已恢复镜头运动')};
$('grid').onclick=()=>{grid=!grid;if(grid)guides=true;render()};
$('eye').onclick=()=>{guides=!guides;render()};
$('help').onclick=()=>{pause();$('guideBox').showModal()};
for(const [id,key] of Object.entries({caption:'text',weight:'weight',size:'size',custom:'color'})){
  $(id).oninput=e=>{
    if(lastInput!==id)remember();lastInput=id;
    state[key]=id==='size'?Number(e.target.value):e.target.value;render();
  };
  $(id).onchange=$(id).onblur=()=>lastInput=null;
}
for(const el of swatches){el.style.backgroundColor=el.dataset.color;el.setAttribute('aria-label',el.title);el.onclick=()=>change(()=>state.color=el.dataset.color)}
$('fit').onclick=()=>change(()=>state.fit=true);$('keep').onclick=()=>change(()=>state.fit=false);
document.addEventListener('keydown',e=>{
  if(document.querySelector('dialog[open]')||e.target.matches('input,select,textarea')||e.isComposing)return;
  if(e.key==='Escape'){
    if(job)stopJob();else if(drag)finishGesture(true);else{preview=false;chooseText();render()}return;
  }
  if(drag||job)return;
  if(e.ctrlKey||e.metaKey){
    if(e.key.toLowerCase()==='z'){e.preventDefault();$(e.shiftKey?'redo':'undo').click()}return;
  }
  if(e.code==='Space'&&!e.target.closest('button')){e.preventDefault();if(!e.repeat)togglePlay()}
  if(e.key==='Enter'&&!e.target.closest('button'))$('apply').click();
  if(e.key.toLowerCase()==='g')$('grid').click();
  if(e.key.toLowerCase()==='h')$('eye').click();
});
window.addEventListener('blur',()=>{finishGesture(true);pause()});
new ResizeObserver(()=>{if(drag)finishGesture(true);paint()}).observe(stage);
render();

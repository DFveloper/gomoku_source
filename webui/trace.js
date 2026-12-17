// Only show observed root visits. Replay bursts across a short frame window
// instead of losing the intermediate squares between two network responses.
function createSearchLayer(overlay,boardMetrics,isEmpty){
const ink=overlay.getContext('2d');
let trace=null,frame=0;
function clearTrace(){
  cancelAnimationFrame(frame);
  frame=0;trace=null;
  ink.clearRect(0,0,overlay.width,overlay.height);
}
function acceptTrace({revision,search}){
  if(!search){clearTrace();return;}
  if(trace?.revision!==revision){
    clearTrace();
    trace={revision,seen:0,points:new Set(),pending:[],head:-1,flash:0};
  }
  const t=trace;
  t.best=search.best;
  t.current=search.current;
  t.policy=search.policy;
  if(search.count>t.seen){
    const skipped=search.count-t.seen;
    if(skipped>search.visits.length){t.points.clear();t.pending=[];}
    t.pending.push(...search.visits.slice(-skipped));
    t.seen=search.count;
    if(t.pending.length>384)t.pending=t.pending.slice(-384);
    t.until=performance.now()+100;
  }
  if(!frame)frame=requestAnimationFrame(animateTrace);
}
function animateTrace(now){
  frame=0;
  const t=trace;
  if(!t)return;
  if(t.pending.length){
    const steps=Math.max(1,Math.ceil((t.until-now)/16));
    const batch=t.pending.splice(0,Math.ceil(t.pending.length/steps));
    for(const at of batch){
      if(at===-1){t.points.clear();t.head=-1;continue;}
      t.points.add(at);t.head=at;t.flash=now+85;
    }
  }
  drawTrace(now);
  if(t.pending.length || now<t.flash)frame=requestAnimationFrame(animateTrace);
}
function dot(x,y,r,fill,stroke,width){
  ink.beginPath();ink.arc(x,y,r,0,Math.PI*2);ink.fillStyle=fill;ink.fill();
  if(stroke){ink.lineWidth=width;ink.strokeStyle=stroke;ink.stroke();}
}
function drawTrace(now=performance.now()){
  if(!trace)return;
  const {margin,cell,size}=boardMetrics();
  const ratio=Math.min(devicePixelRatio||1,2),pixels=Math.round(size*ratio);
  if(overlay.width!==pixels || overlay.height!==pixels)overlay.width=overlay.height=pixels;
  ink.setTransform(ratio,0,0,ratio,0,0);
  ink.clearRect(0,0,size,size);
  const center=i=>[margin+i%15*cell,margin+Math.floor(i/15)*cell];
  const free=i=>i>=0 && isEmpty(Math.floor(i/15),i%15);
  const {points,best,current,policy,head,flash}=trace;
  const active=now<flash?head:current;
  ink.save();
  // A fine white lattice builds only where neighbouring visits occurred.
  ink.beginPath();
  for(const i of points){
    if(!free(i))continue;
    const [x,y]=center(i);
    for(const j of [i+1,i+15]){
      if(j===i+1 && i%15===14)continue;
      if(points.has(j) && free(j)){ink.moveTo(x,y);ink.lineTo(...center(j));}
    }
  }
  ink.lineWidth=Math.max(1,cell*.039);ink.strokeStyle='rgba(255,255,255,.85)';ink.stroke();
  for(const i of points)if(free(i))dot(...center(i),Math.max(2.1,.095*cell),'white');
  if(free(best)){
    const [x,y]=center(best),d=cell*.23;
    ink.lineWidth=Math.max(1.6,cell*.054);ink.strokeStyle='#fff';
    ink.strokeRect(x-d,y-d,2*d,2*d);
    dot(x,y,cell*.13,'#ffe031','#ad6a00',1);
  }
  if(free(active)){
    const [x,y]=center(active);
    dot(x,y,cell*.27,'rgba(255,236,60,.38)','#fff',1.4);
    dot(x,y,cell*.155,'#ffed28','#96650b',1);
  }
  ink.font='bold '+Math.max(8,cell*.32)+'px Arial,sans-serif';
  ink.textAlign='center';ink.textBaseline='middle';ink.lineJoin='round';
  ink.lineWidth=Math.max(1.7,cell*.072);
  ink.strokeStyle='#ffe4ae';ink.fillStyle='#bd1010';
  for(const [i,p] of policy){
    if(!free(i))continue;
    const [x,y]=center(i);
    const label=p<.001?'<0.1%':(p*100).toFixed(p>=.1?0:1)+'%';
    ink.strokeText(label,x,y-cell*.34,cell*.94);
    ink.fillText(label,x,y-cell*.34,cell*.94);
  }
  ink.restore();
}
return {clear:clearTrace,accept:acceptTrace,resize:()=>drawTrace(),get active(){return !!trace;}};
}

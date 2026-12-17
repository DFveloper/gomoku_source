const el=id=>document.getElementById(id);
const boardCanvas=el('board'),boardCtx=boardCanvas.getContext('2d');
let state;
function resizeCanvas(canvas,ctx){const rect=canvas.getBoundingClientRect(),ratio=Math.min(devicePixelRatio||1,2),w=Math.max(1,Math.round(rect.width*ratio)),h=Math.max(1,Math.round(rect.height*ratio));if(canvas.width!==w||canvas.height!==h){canvas.width=w;canvas.height=h;}ctx.setTransform(ratio,0,0,ratio,0,0);return rect;}
function boardMetrics(){const rect=boardCanvas.getBoundingClientRect(),size=Math.min(rect.width,rect.height),margin=Math.max(18,size*.055);return{rect,size,margin,cell:(size-margin*2)/(state.size-1)};}
function circle(ctx,x,y,r,fill,stroke,width=1){ctx.beginPath();ctx.arc(x,y,r,0,Math.PI*2);ctx.fillStyle=fill;ctx.fill();if(stroke){ctx.lineWidth=width;ctx.strokeStyle=stroke;ctx.stroke();}}
function drawBoard(){if(!state)return;const rect=resizeCanvas(boardCanvas,boardCtx),{size,margin,cell}=boardMetrics(),ctx=boardCtx;ctx.clearRect(0,0,rect.width,rect.height);const gradient=ctx.createLinearGradient(0,0,size,size);gradient.addColorStop(0,'#f1c681');gradient.addColorStop(.55,'#ebbb72');gradient.addColorStop(1,'#dda55e');ctx.fillStyle=gradient;ctx.fillRect(0,0,size,size);ctx.strokeStyle='#563e28';ctx.lineWidth=1;for(let i=0;i<state.size;i++){const p=margin+i*cell;ctx.beginPath();ctx.moveTo(margin,p);ctx.lineTo(size-margin,p);ctx.stroke();ctx.beginPath();ctx.moveTo(p,margin);ctx.lineTo(p,size-margin);ctx.stroke();}if(state.heat)for(const[r,c,score]of state.heatmap)circle(ctx,margin+c*cell,margin+r*cell,Math.max(3,cell/4),`rgb(${230-score/2},${170+score/3},35)`);if(state.size>=13){const points=[3,Math.floor(state.size/2),state.size-4];for(const r of points)for(const c of points)circle(ctx,margin+c*cell,margin+r*cell,Math.max(3,size*.0047),'#4d3b25');}for(let r=0;r<state.size;r++)for(let c=0;c<state.size;c++){const stone=state.board[r][c];if(!stone)continue;const x=margin+c*cell,y=margin+r*cell,rad=Math.max(7,cell/2-3),shade=ctx.createRadialGradient(x-rad*.35,y-rad*.45,1,x,y,rad);if(stone===1){shade.addColorStop(0,'#414441');shade.addColorStop(.45,'#202220');shade.addColorStop(1,'#0b0c0b');}else{shade.addColorStop(0,'#fffef7');shade.addColorStop(.65,'#f2eee1');shade.addColorStop(1,'#c7c1b3');}circle(ctx,x,y,rad,shade,stone===1?'#080808':'#a09a8c');}if(state.forbidden){const[r,c]=state.forbidden;circle(ctx,margin+c*cell,margin+r*cell,Math.max(8,cell/2),'#b51618','#ffd0d0',2);}if(state.last?.[0]>=0){const[r,c]=state.last;circle(ctx,margin+c*cell,margin+r*cell,Math.max(9,cell/2),'transparent','#81b64c',3);}if(state.winLine){const[r1,c1,r2,c2]=state.winLine;ctx.beginPath();ctx.moveTo(margin+c1*cell,margin+r1*cell);ctx.lineTo(margin+c2*cell,margin+r2*cell);ctx.strokeStyle='#e02626';ctx.lineWidth=Math.max(5,cell/6);ctx.lineCap='round';ctx.stroke();ctx.lineCap='butt';}}
const layer=createSearchLayer(el('searchLayer'),boardMetrics,(r,c)=>state.board[r][c]===0);

function drawGraph(){
  const canvas=el('graph'),ctx=canvas.getContext('2d');
  const {width:w,height:h}=resizeCanvas(canvas,ctx);
  const n=state.moves.length;
  ctx.fillStyle='#31322f';ctx.fillRect(0,0,w,h/2);
  ctx.fillStyle='#e1e0d6';ctx.fillRect(0,h/2,w,h/2);
  for(const p of [.25,.5,.75]){
    ctx.beginPath();ctx.setLineDash(p===.5?[]:[4,4]);
    ctx.strokeStyle=p===.5?'#81b64c':'#878982';
    ctx.moveTo(0,p*h);ctx.lineTo(w,p*h);ctx.stroke();
  }
  ctx.setLineDash([]);
  ctx.beginPath();
  const first=state.rates.findIndex(v=>v!=null);
  if(first<0)return;
  const x=i=>5+(w-10)*(i-first)/Math.max(1,n-1-first);
  const y=v=>5+(h-10)*(1-v/100);
  let last=-1;
  state.rates.forEach((v,i)=>{
    if(v==null)return;
    ctx[last<0?'moveTo':'lineTo'](x(i),y(v));
    last=i;
  });
  ctx.lineWidth=3;ctx.lineJoin='round';ctx.strokeStyle='#f0b536';ctx.stroke();
  circle(ctx,x(last),y(state.rates[last]),4,'#f0b536','#31322f');
}
function winningLine(board,[r,c],color){
  for(const [dr,dc] of [[0,1],[1,0],[1,1],[1,-1]]){
    let a=0,b=0;
    while(board[r-(a+1)*dr]?.[c-(a+1)*dc]===color)a++;
    while(board[r+(b+1)*dr]?.[c+(b+1)*dc]===color)b++;
    if(a+b>=4)return [r-a*dr,c-a*dc,r+b*dr,c+b*dc];
  }
}
function render({moves=[],rates=[],winner,status='대국 대기',phase,attempt,blackModel,blackStrength}){
  const training=phase==='playing';
  if(phase==='won')winner=2;
  if(training)status='학습중';
  if(phase==='retrying')status='재연결 중';
  el('dots').hidden=!training;
  const alpha=blackModel==='AlphaGomoku MK26';
  el('player').textContent=alpha?'AlphaGomoku · 흑':!phase?'도전자 · 흑':blackStrength&&blackStrength<100?'RAPFI 5 '+blackStrength+'% · 흑':'RAPFI 5 · 흑';
  el('player').title=alpha?blackModel:phase && blackModel?'Rapfi '+blackModel:'';
  const n=moves.length,last=moves.at(-1);
  const board=Array.from({length:15},()=>Array(15).fill(0));
  moves.forEach(([r,c],i)=>board[r][c]=1+i%2);
  state={board,last,size:15,moves,rates,winLine:winner&&winningLine(board,last,winner)};
  el('main').classList.toggle('empty',n===0);
  drawBoard();
  el('moves').textContent=(attempt?'#'+attempt+' · ':'')+n+'수';
  el('status').textContent=winner?(winner===1?'흑 승리':'백 승리'):status;
  el('spinner').hidden=!status.includes('계산');
  updateRates(rates);
  const list=el('history');list.replaceChildren();
  moves.slice(-4).forEach(([r,c],i)=>{
    const item=document.createElement('span'),stone=document.createElement('i');
    stone.className='stone '+((Math.max(n-4,0)+i)%2?'white':'black');
    item.append(stone,'ABCDEFGHIJKLMNO'[c]+(15-r));list.append(item);
  });
}
function updateRates(rates){
  state.rates=rates;
  const n=state.moves.length;
  let last=n-1;
  while(last>=0 && rates[last]==null)last--;
  const pct=last<0?null:rates[last];
  // Round only once so the two displayed percentages always sum to 100.
  const black=pct==null?null:Math.round(pct*10);
  el('black').textContent=black==null?'—':(black/10).toFixed(1)+'%';
  el('white').textContent=black==null?'—':((1000-black)/10).toFixed(1)+'%';
  el('fill').style.width=(pct??50)+'%';
  const prior=rates[last-1];
  const delta=prior==null?0:Math.round((pct-prior)*10)/10;
  el('change').textContent=last<0?'평가 중':last<n-1?(last+1)+'수 평가':
    delta?(delta>0?'▲ ':'▼ ')+Math.abs(delta).toFixed(1)+'%p':'';
  const start=rates.findIndex(v=>v!=null);
  el('start').textContent=start<0?'':(start+1)+'수부터 평가';
  el('end').textContent=n?n+'수':'';
  drawGraph();
}
render({});
new ResizeObserver(()=>{drawBoard();drawGraph();layer.resize();}).observe(el('main'));
setInterval(()=>{
  const dots=el('dots');
  if(!dots.hidden)dots.textContent='.'.repeat(1+dots.textContent.length%3);
},410);
let previous='';
async function refresh(){
  try{
    const response=await fetch('api/broadcast',{cache:'no-store',signal:AbortSignal.timeout(3500)});
    if(!response.ok)throw Error();
    const data=await response.json();
    const key=data.revision??JSON.stringify(data);
    if(previous!==key){
      layer.clear();
      render(data);
      previous=key;
    }else if(data.rates && data.rates.at(-1)!==state.rates.at(-1)){
      updateRates(data.rates);
    }
    if(data.search)layer.accept(data);
    el('connection').textContent='LIVE';
    el('connection').classList.remove('off');
  }catch{
    layer.clear();
    el('connection').textContent='재연결 중';
    el('connection').classList.add('off');
  }finally{setTimeout(refresh,layer.active?95:300);}
}
refresh();

const $=selector=>document.querySelector(selector);
const board=$('#board'),ctx=board.getContext('2d');
const blackEngine=$('#blackEngine'),whiteEngine=$('#whiteEngine'),blackLevel=$('#blackLevel'),whiteLevel=$('#whiteLevel');
const randomPlies=$('#randomPlies'),pliesValue=$('#pliesValue'),rangeRow=$('#rangeRow'),undoOpening=$('#undoOpening');
const startButton=$('#start'),resetButton=$('#reset'),toastEl=$('#toast');
const appBasePath=new URL(document.currentScript.src).pathname.replace(/\/public_app\.js$/,'');
const DB_NAME='aeonthic-gomoku-match-browser',DB_STORE='matches',DB_KEY='current';
document.cookie='gomoku_match_storage=browser-only; Path=/gomoku_match; Max-Age=31536000; SameSite=Lax; Secure';

let state,capabilities={engines:[],threads:0},toastTimer,runToken=0;
function appUrl(path){return`${appBasePath}${path.startsWith('/')?path:`/${path}`}`;}
function toast(message){toastEl.textContent=message;toastEl.hidden=false;clearTimeout(toastTimer);toastTimer=setTimeout(()=>toastEl.hidden=true,2000);}
async function api(path,body={}){const response=await fetch(appUrl(path),{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)}),result=await response.json();if(!response.ok)throw new Error(result.error||'Request failed');return result;}
function openDb(){return new Promise((resolve,reject)=>{const req=indexedDB.open(DB_NAME,1);req.onupgradeneeded=()=>req.result.createObjectStore(DB_STORE);req.onsuccess=()=>resolve(req.result);req.onerror=()=>reject(req.error);});}
async function readRecord(){try{const db=await openDb();return await new Promise((resolve,reject)=>{const tx=db.transaction(DB_STORE,'readonly'),req=tx.objectStore(DB_STORE).get(DB_KEY);req.onsuccess=()=>resolve(req.result);req.onerror=()=>reject(req.error);});}catch{const raw=localStorage.getItem(DB_NAME);return raw?JSON.parse(raw):null;}}
async function writeRecord(value){try{const db=await openDb();await new Promise((resolve,reject)=>{const tx=db.transaction(DB_STORE,'readwrite');tx.objectStore(DB_STORE).put(value,DB_KEY);tx.oncomplete=resolve;tx.onerror=()=>reject(tx.error);});}catch{localStorage.setItem(DB_NAME,JSON.stringify(value));}}
function fresh(previous={}){return{version:1,size:15,moves:[],blackEngine:Number.isInteger(previous.blackEngine)?previous.blackEngine:2,whiteEngine:Number.isInteger(previous.whiteEngine)?previous.whiteEngine:1,blackLevel:previous.blackLevel||2,whiteLevel:previous.whiteLevel||2,openingMode:previous.openingMode||'random',randomPlies:Number.isInteger(previous.randomPlies)?previous.randomPlies:4,phase:'setup',message:'CONFIGURE THE MATCH',winner:0,thinkingPlayer:0,winLine:null,revision:(previous.revision||0)+1};}
function normalize(value){const base=fresh(value||{}),moves=Array.isArray(value?.moves)?value.moves.filter(m=>Number.isInteger(m?.r)&&Number.isInteger(m?.c)&&m.r>=0&&m.r<15&&m.c>=0&&m.c<15):[];return{...base,...value,size:15,moves,revision:Number(value?.revision)||1};}
function persist(){state.revision=(state.revision||0)+1;writeRecord(state);render();}
function movePairs(){return state.moves.map(move=>[move.r,move.c]);}
function fillSelects(){if(blackEngine.options.length)return;for(const engine of capabilities.engines)for(const select of[blackEngine,whiteEngine]){const option=document.createElement('option');option.value=engine.id;option.textContent=engine.name+(engine.available?'':' · runtime unavailable');option.disabled=!engine.available;select.append(option);}for(let level=1;level<=5;level++)for(const select of[blackLevel,whiteLevel]){const option=document.createElement('option');option.value=level;option.textContent=`Level ${level}`;select.append(option);}}
function resizeCanvas(){const rect=board.getBoundingClientRect(),ratio=Math.min(devicePixelRatio||1,2),w=Math.round(rect.width*ratio),h=Math.round(rect.height*ratio);if(board.width!==w||board.height!==h){board.width=w;board.height=h;}ctx.setTransform(ratio,0,0,ratio,0,0);return rect;}
function circle(x,y,r,fill,stroke,width=1){ctx.beginPath();ctx.arc(x,y,r,0,Math.PI*2);ctx.fillStyle=fill;ctx.fill();if(stroke){ctx.strokeStyle=stroke;ctx.lineWidth=width;ctx.stroke();}}
function metrics(){const rect=board.getBoundingClientRect(),size=Math.min(rect.width,rect.height),margin=Math.max(18,size*.055);return{rect,size,margin,cell:(size-margin*2)/14};}
function drawBoard(){if(!state)return;const rect=resizeCanvas(),{size,margin,cell}=metrics(),grid=Array.from({length:15},()=>Array(15).fill(0));state.moves.forEach(move=>grid[move.r][move.c]=move.p);ctx.clearRect(0,0,rect.width,rect.height);const wood=ctx.createLinearGradient(0,0,size,size);wood.addColorStop(0,'#f1c681');wood.addColorStop(.55,'#ebbb72');wood.addColorStop(1,'#dca35b');ctx.fillStyle=wood;ctx.fillRect(0,0,size,size);ctx.strokeStyle='#563e28';ctx.lineWidth=1;for(let i=0;i<15;i++){const p=margin+i*cell;ctx.beginPath();ctx.moveTo(margin,p);ctx.lineTo(size-margin,p);ctx.stroke();ctx.beginPath();ctx.moveTo(p,margin);ctx.lineTo(p,size-margin);ctx.stroke();}for(const r of[3,7,11])for(const c of[3,7,11])circle(margin+c*cell,margin+r*cell,Math.max(3,size*.0047),'#4d3b25');for(let r=0;r<15;r++)for(let c=0;c<15;c++){const stone=grid[r][c];if(!stone)continue;const x=margin+c*cell,y=margin+r*cell,rad=Math.max(7,cell/2-3),shade=ctx.createRadialGradient(x-rad*.35,y-rad*.45,1,x,y,rad);if(stone===1){shade.addColorStop(0,'#484b48');shade.addColorStop(.45,'#202220');shade.addColorStop(1,'#090a09');}else{shade.addColorStop(0,'#fffef8');shade.addColorStop(.65,'#f1ede0');shade.addColorStop(1,'#c4beaf');}circle(x,y,rad,shade,stone===1?'#050505':'#9e988a');}const last=state.moves.at(-1);if(last)circle(margin+last.c*cell,margin+last.r*cell,Math.max(9,cell/2),'transparent','#81b64c',3);if(state.winLine){const[r1,c1,r2,c2]=state.winLine;ctx.beginPath();ctx.moveTo(margin+c1*cell,margin+r1*cell);ctx.lineTo(margin+c2*cell,margin+r2*cell);ctx.strokeStyle='#e02b2b';ctx.lineWidth=Math.max(5,cell/6);ctx.lineCap='round';ctx.stroke();ctx.lineCap='butt';}}
function renderLog(){const log=$('#moveLog');log.innerHTML='';state.moves.forEach(move=>{const li=document.createElement('li'),col=String.fromCharCode(65+move.c);li.innerHTML=`<strong>${move.p===1?'B':'W'} ${col}${15-move.r}</strong>${move.opening?' · opening':watching?'':`<em>${move.ms}ms</em>`}`;log.append(li);});log.scrollTop=log.scrollHeight;}
function render(){if(!state)return;fillSelects();blackEngine.value=state.blackEngine;whiteEngine.value=state.whiteEngine;blackLevel.value=state.blackLevel;whiteLevel.value=state.whiteLevel;randomPlies.value=state.randomPlies;pliesValue.value=state.randomPlies;const setup=state.phase==='setup',custom=state.openingMode==='custom';for(const control of[blackEngine,whiteEngine,blackLevel,whiteLevel,randomPlies])control.disabled=!setup;document.querySelectorAll('[data-mode]').forEach(button=>{button.classList.toggle('selected',button.dataset.mode===state.openingMode);button.disabled=!setup;});rangeRow.hidden=custom;randomPlies.hidden=custom;undoOpening.hidden=!custom;undoOpening.disabled=!setup||!state.moves.length;startButton.disabled=!setup;startButton.hidden=!setup;resetButton.textContent=setup?'RESET':'RESET MATCH';board.classList.toggle('editable',setup&&custom);$('#openingHint').textContent=custom?(setup?'Left-click to place · right-click to undo':'Custom opening locked'):'Random opening is generated when the match starts.';$('#status').textContent=state.message;$('#moveCount').textContent=`${state.moves.length} MOVES`;$('#liveDot').classList.toggle('running',state.phase==='running');$('#blackState').textContent=state.thinkingPlayer===1?'CALCULATING…':state.winner===1?'WINNER':'';$('#whiteState').textContent=state.thinkingPlayer===2?'CALCULATING…':state.winner===2?'WINNER':'';const unavailable=capabilities.engines.filter(engine=>!engine.available).map(engine=>engine.name);$('#runtimeNote').textContent=`Current v3 threads: ${capabilities.threads||'auto'} · Browser-local match record · `+(unavailable.length?`Missing: ${unavailable.join(', ')}`:'all engines available');renderLog();drawBoard();}
function saveConfig(patch={}){if(state.phase!=='setup')return;state={...state,blackEngine:+blackEngine.value,whiteEngine:+whiteEngine.value,blackLevel:+blackLevel.value,whiteLevel:+whiteLevel.value,randomPlies:+randomPlies.value,...patch};persist();}
for(const select of[blackEngine,whiteEngine,blackLevel,whiteLevel])select.addEventListener('change',()=>saveConfig());randomPlies.addEventListener('input',()=>pliesValue.value=randomPlies.value);randomPlies.addEventListener('change',()=>saveConfig());document.querySelector('.segmented').addEventListener('click',event=>{const mode=event.target.dataset.mode;if(mode){state.moves=[];saveConfig({openingMode:mode});}});
async function addOpening(r,c){if(state.phase!=='setup'||state.openingMode!=='custom')return;try{await api('/api/public/match/validate-opening',{moves:movePairs(),r,c});const p=state.moves.length%2===0?1:2;state.moves.push({r,c,p,ms:0,opening:true});state.message=`CUSTOM OPENING · ${state.moves.length} PLIES`;persist();}catch(error){toast(error.message);}}
async function runMatch(token){while(token===runToken&&state.phase==='running'){const player=state.moves.length%2===0?1:2;state.thinkingPlayer=player;state.message=`${player===1?'BLACK':'WHITE'} CALCULATING`;persist();try{const result=await api('/api/public/match/move',{moves:movePairs(),blackEngine:state.blackEngine,whiteEngine:state.whiteEngine,blackLevel:state.blackLevel,whiteLevel:state.whiteLevel});if(token!==runToken)return;state.moves.push({r:result.move[0],c:result.move[1],p:result.player,ms:result.elapsed,opening:false});state.thinkingPlayer=0;state.winner=result.winner;state.winLine=result.winLine;if(result.gameOver){state.phase='finished';state.message=result.winner?`${result.winner===1?'BLACK':'WHITE'} WINS`:'DRAW';}else state.message=`MOVE ${state.moves.length}${result.recovered?' · ENGINE RECOVERED':''}`;persist();if(state.phase==='running')await new Promise(resolve=>setTimeout(resolve,240));}catch(error){if(token!==runToken)return;state.phase='finished';state.thinkingPlayer=0;state.message=error.message;persist();return;}}}
async function startMatch(){if(state.phase!=='setup')return;try{if(state.openingMode==='random'){const opening=await api('/api/public/match/opening',{plies:state.randomPlies});state.moves=opening.moves.map(([r,c],i)=>({r,c,p:i%2===0?1:2,ms:0,opening:true}));}state.phase='running';state.winner=0;state.winLine=null;state.message='MATCH STARTED';persist();const token=++runToken;runMatch(token);}catch(error){toast(error.message);}}
function resetMatch(){runToken++;const settings=state;state=fresh(settings);persist();}
undoOpening.addEventListener('click',()=>{if(state.phase==='setup'&&state.openingMode==='custom'){state.moves.pop();state.message=state.moves.length?`CUSTOM OPENING · ${state.moves.length} PLIES`:'BUILD A CUSTOM OPENING';persist();}});startButton.addEventListener('click',startMatch);resetButton.addEventListener('click',resetMatch);
board.addEventListener('pointerup',event=>{if(!state||state.phase!=='setup'||state.openingMode!=='custom')return;const{rect,margin,cell}=metrics(),c=Math.round((event.clientX-rect.left-margin)/cell),r=Math.round((event.clientY-rect.top-margin)/cell);if(r>=0&&c>=0&&r<15&&c<15)addOpening(r,c);});board.addEventListener('contextmenu',event=>{event.preventDefault();if(state?.phase==='setup'&&state.openingMode==='custom'){state.moves.pop();persist();}});
document.addEventListener('keydown',event=>{if(watching)return;if(event.target.matches('select,input'))return;const key=event.key.toLowerCase();if(key==='enter'&&state?.phase==='setup')startMatch();else if(key==='r')resetMatch();else if(key==='u'&&state?.phase==='setup'){state.moves.pop();persist();}else if(key==='q')toast('Public mode keeps the shared server running');});
new ResizeObserver(drawBoard).observe(document.querySelector('.arena'));
const siteTitle='SANGIN Gomoku';
const modelName='Lumen 4 Gomoku';
const series=location.hash==='#arena';
const alphaTraining=location.hash==='#alpha';
const alphaReplay=id=>id.startsWith('20261217145030.loss.');
const watching=series||alphaTraining||location.hash==='#rematch';
const link=document.createElement('a');
link.style.cssText='color:inherit;text-decoration:underline;text-underline-offset:3px';
link.textContent=watching?'MODEL MATCH ↗':siteTitle+' · REMATCH ↗';
link.href=watching?'./':'./#rematch';
link.target='_blank';
link.rel='noopener';
$('.kicker').replaceChildren(link);
if(!series){
  const arenaLink=link.cloneNode();
  arenaLink.href='./#arena';
  arenaLink.textContent='ARENA ↗';
  $('.kicker').append(' · ',arenaLink);
}

if(series){
  const trainingLink=link.cloneNode();
  trainingLink.href='./#alpha';
  trainingLink.textContent='ALPHA TRAINING ↗';
  $('.kicker').append(' · ',trainingLink);
}
const historyPath='/api/public/match/history';
const pageSize=25;
let layer;
let games=[],page=1,review=null,requestId=0,live=null;
const results=['무승부','흑승','백승'];
const dateFormat=new Intl.DateTimeFormat('sv-SE',{timeZone:'Asia/Seoul',year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit'});
async function getJSON(path){
  const response=await fetch(appUrl(path),{cache:'no-store'});
  if(!response.ok)throw Error();
  return response.json();
}
function showPage(number){
  const count=Math.max(1,Math.ceil(games.length/pageSize));
  page=Math.min(count,Math.max(1,Math.trunc(number)||1));
  $('#pageCount').textContent=count;
  $('#pageIndex').max=count;
  $('#pageIndex').value=page;
  $('#prevPage').disabled=page===1;
  $('#nextPage').disabled=page===count;
  const list=$('#gameList');
  list.replaceChildren();
  list.scrollTop=0;
  if(!games.length)list.textContent='완료된 대국이 없습니다.';
  for(const game of games.slice((page-1)*pageSize,page*pageSize)){
    const button=document.createElement('button');
    button.className='gameRow';
    button.dataset.id=game.id;
    button.setAttribute('aria-current',String(review?.id===game.id));
    const stamp=dateFormat.format(game.time);
    button.title=stamp+' KST';
    for(const value of ['#'+game.attempt,stamp.slice(5),results[game.winner],game.length]){
      const span=document.createElement('span');
      span.textContent=value;
      button.append(span);
    }
    button.onclick=()=>openGame(game);
    list.append(button);
  }
}
function sortGames(number=1){
  const field=$('#sortField').value,sign=Number($('#sortOrder').value);
  games.sort((a,b)=>sign*(a[field]-b[field]) || b.time-a.time || a.id.localeCompare(b.id));
  showPage(number);
}
async function loadGames(force=false){
  const reload=$('#reloadGames');
  if(reload.disabled)return;
  reload.disabled=true;
  try{
    const all=await getJSON(historyPath);
    const rows=alphaTraining?all.filter(([id])=>alphaReplay(id)):all;
    if(!force && rows.length===games.length && games.length)return;
    games=rows.map(([id,time,winner,length])=>({
      id,time,winner,length,attempt:id.split('.').at(-1),rating:winner===2?227:winner===0?226:length
    }));
    $('#archiveTotal').textContent=games.length.toLocaleString('ko-KR')+'판';
    sortGames(page);
  }catch{
    if(!games.length)$('#gameList').textContent='기보를 불러오지 못했습니다. ↻ 버튼으로 다시 시도하세요.';
    else toast('목록 새로고침 실패');
  }finally{reload.disabled=false;}
}
function setReview(game){
  layer.clear();
  review=game;
  $('#playback').hidden=!review;
  $('#backLive').classList.toggle('active',!review);
  $('#backLive').textContent=review?'● 실시간 관전으로 돌아가기':'● 실시간 관전 중';
  for(const row of document.querySelectorAll('#gameList button'))
    row.setAttribute('aria-current',String(row.dataset.id===review?.id));
}
function seek(ply){
  if(!review)return;
  const n=Math.min(review.length,Math.max(0,ply));
  state={...fresh(),phase:'watch',openingMode:'custom',blackEngine:4,whiteEngine:4,
    message:'복기 #'+review.attempt,winner:n===review.length?review.winner:0,
    moves:review.moves.slice(0,n).map(([r,c],i)=>({r,c,p:i%2+1}))};
  render();
  $('#moveCount').textContent=results[review.winner]+' · '+review.length+'수';
  $('#openingHint').textContent=series?pairing(review):dateFormat.format(review.time)+' KST · '+results[review.winner];
  $('#runtimeNote').textContent=series?pairing(review):alphaReplay(review.id)?'AlphaGomoku MK26 vs '+modelName:'Rapfi vs '+modelName;
  $('#seek').max=review.length;
  $('#seek').value=n;
  $('#plyCount').textContent=n+' / '+review.length;
  $('#prevPly').disabled=$('#firstPly').disabled=n===0;
  $('#nextPly').disabled=$('#lastPly').disabled=n===review.length;
}
async function openGame(game){
  const token=++requestId;
  try{
    const moves=await getJSON(historyPath+'/'+encodeURIComponent(game.id));
    if(token!==requestId)return;
    setReview({...game,moves});
    seek(game.length);
    if(matchMedia('(max-width:760px)').matches)window.scrollTo(0,0);
  }catch{if(token===requestId)toast('기보를 열지 못했습니다. 다시 선택해 주세요.');}
}
function showLive(){
  if(!live || review)return;
  if(!alphaTraining)layer.accept(live);
  const {phase,moves=[],attempt,ply,blackMs=4000,whiteMs=4000}=live;
  state={...fresh(),blackEngine:4,whiteEngine:4,blackLevel:5,whiteLevel:5,
    phase:'watch',openingMode:'custom',winner:phase==='won'?2:0,
    message:phase==='idle'?'대국 대기 중':phase==='won'?'백승':phase==='retrying'?'재시도 중':'LIVE #'+attempt,
    moves:moves.map(([r,c],i)=>({r,c,p:i%2+1,opening:i+1<ply}))};
  render();
  $('#openingHint').textContent=ply?`${ply}수째부터 재대국 · 흑 ${blackMs/1000}초 / 백 ${whiteMs/1000}초`:'';
  $('#runtimeNote').textContent=live.blackModel
    ? 'Rapfi '+live.blackModel+' ('+live.blackStrength+'/100) vs '+modelName
    : 'Rapfi vs '+modelName;
  if(alphaTraining){
    $('#runtimeNote').textContent='AlphaGomoku MK26 vs '+modelName;
    $('#openingHint').textContent='흑 AlphaGomoku · 백 '+modelName+' · '+ply+'수째부터 재대국 · 수당 '+whiteMs/1000+'초';
    if(phase==='won')$('#backLive').textContent='백승 · #'+attempt;
  }
  $('#liveDot').classList.toggle('running',phase==='playing');
}
async function watchRematch(){
  try{
    const next=await getJSON(alphaTraining?'/alpha-training.json':'/api/public/match/rematch');
    if(alphaTraining)next.revision=next.attempt+'-'+next.moves.length+'-'+next.phase;
    if(live && (live.attempt!==next.attempt || live.phase!==next.phase) && !review && page===1)loadGames();
    const sameTurn=next.revision!=null && live?.revision===next.revision;
    live=next;
    if(!sameTurn)showLive();
    else if(!review&&!alphaTraining)layer.accept(next);
  }catch{layer.clear();live=null;if(!review)$('#status').textContent='재연결 중';}
  finally{setTimeout(watchRematch,review?1200:alphaTraining?800:100);}
}
function pairing(game){
  const rival=game.rival===5?'AlphaGomoku':'XL / Niren';
  return game.sangin===1?'흑 '+modelName+' · 백 '+rival:'흑 '+rival+' · 백 '+modelName;
}
function showSeries(){
  const current=games.find(g=>g.phase==='playing')||games.at(-1);
  if(!current)return;
  const done=games.filter(g=>g.phase==='finished');
  const wins=done.filter(g=>g.winner===g.sangin).length;
  const draws=done.filter(g=>!g.winner).length;
  $('#archiveTotal').textContent=wins+'승 '+(done.length-wins-draws)+'패 '+draws+'무';
  $('#backLive').textContent=current.phase==='playing'?(review?'● 실시간 관전으로 돌아가기':'● 실시간 관전 중'):'시리즈 종료';
  $('#backLive').disabled=current.phase!=='playing';
  const list=$('#gameList');
  list.replaceChildren();
  for(const g of games){
    const row=document.createElement('button');
    row.className='gameRow';
    row.dataset.id=g.id;
    row.disabled=g.phase!=='finished'&&g.phase!=='playing';
    row.setAttribute('aria-current',String((review||current).id===g.id));
    const result=g.phase==='finished'?results[g.winner]:g.phase==='playing'?'LIVE':g.phase==='invalid'?'무효':'예정';
    for(const text of ['#'+g.attempt,g.rival===5?'AlphaGomoku':'XL / Niren',g.sangin===1?'흑':'백',result]){
      const item=document.createElement('span');
      item.textContent=text;
      row.append(item);
    }
    row.onclick=()=>{
      if(g.phase==='playing')return $('#backLive').click();
      setReview(g);
      seek(g.length);
      showSeries();
      if(matchMedia('(max-width:760px)').matches)window.scrollTo(0,0);
    };
    list.append(row);
  }
  if(review)return;
  const playing=current.phase==='playing';
  state={...fresh(),phase:'watch',openingMode:'custom',winner:current.winner,
    message:playing?'LIVE #'+current.attempt:current.phase==='invalid'?'무효':results[current.winner],
    moves:current.moves.map(([r,c],i)=>({r,c,p:i%2+1,opening:i<3}))};
  render();
  $('#openingHint').textContent=pairing(current)+' · 수당 '+current.ms/1000+'초';
  $('#runtimeNote').textContent=pairing(current);
  $('#liveDot').classList.toggle('running',playing);
}
async function watchSeries(){
  try{
    const data=await getJSON('/arena.json');
    games=data.map((g,i)=>({...g,length:g.moves.length,id:String(i+1),attempt:i+1}));
    if(!review&&!games.some(g=>g.phase==='playing')&&games.at(-1).phase==='finished'){
      setReview(games.at(-1));
      seek(review.length);
    }
    showSeries();
    if(!games.some(g=>g.phase==='playing'))return;
  }catch{if(!review)$('#status').textContent='재연결 중';}
  setTimeout(watchSeries,1000);
}
function initHistory(){
  const surface=document.createElement('div'),overlay=document.createElement('canvas');
  surface.style.position='relative';
  board.replaceWith(surface);
  overlay.style.cssText='position:absolute;inset:0;width:100%;height:100%;pointer-events:none';
  surface.append(board,overlay);
  layer=createSearchLayer(overlay,metrics,(r,c)=>!state.moves.some(m=>m.r===r && m.c===c));
  new ResizeObserver(()=>layer.resize()).observe(board);
  const content=$('#historyTemplate').content.cloneNode(true);
  $('.arena').classList.add('viewer');
  $('.arena').append(content.querySelector('.archive'));
  $('.board-wrap').append(content.querySelector('#playback'));
  $('#sortField').onchange=$('#sortOrder').onchange=()=>sortGames();
  $('#prevPage').onclick=()=>showPage(page-1);
  $('#nextPage').onclick=()=>showPage(page+1);
  $('#pageIndex').onchange=e=>showPage(e.target.valueAsNumber);
  $('#pageIndex').onkeydown=e=>{if(e.key==='Enter')e.target.blur();};
  $('#reloadGames').onclick=()=>loadGames(true);
  $('#backLive').onclick=()=>{
    ++requestId;
    setReview(null);
    if(series)return showSeries();
    showLive();
    loadGames();
    if(matchMedia('(max-width:760px)').matches)window.scrollTo(0,0);
  };
  $('#seek').oninput=e=>seek(e.target.valueAsNumber);
  $('#firstPly').onclick=()=>seek(0);
  $('#prevPly').onclick=()=>seek(state.moves.length-1);
  $('#nextPly').onclick=()=>seek(state.moves.length+1);
  $('#lastPly').onclick=()=>seek(review.length);
  document.addEventListener('keydown',e=>{
    if(!review || e.target.matches('input,select') || e.altKey || e.ctrlKey || e.metaKey)return;
    if(e.key==='ArrowLeft'||e.key==='ArrowRight'){
      e.preventDefault();
      seek(state.moves.length+(e.key==='ArrowLeft'?-1:1));
    }
  });
  setReview(null);
  if(series){
    for(const e of document.querySelectorAll('.order,.pages,#reloadGames'))e.remove();
    $('.archive-heading h2').firstChild.textContent='전적 ';
    $('.criteria').textContent='렌주 · 동일한 3수 시작 · 상대별 흑백 교대';
    $('.columnNames').replaceChildren(...['대국','상대','흑·백','결과'].map(t=>{
      const span=document.createElement('span');span.textContent=t;return span;
    }));
    return;
  }
  loadGames();
}
(async()=>{capabilities=await api('/api/public/match/capabilities');
if(watching){
  const section=series?'ARENA':alphaTraining?'ALPHA TRAINING':'REMATCH';
  document.title=siteTitle+' · '+section;
  $('h1').textContent=siteTitle;
  $('.kicker').append(' · '+section);
  for(const node of document.querySelectorAll('.primary-actions,.shortcuts,.control-panel > section:first-child'))node.style.display='none';
  initHistory();
  return series?watchSeries():watchRematch();
}
state=normalize(await readRecord());render();writeRecord(state);if(state.phase==='running'){const token=++runToken;runMatch(token);}})().catch(()=>$('#status').textContent='CONNECTION LOST');

import {readFileSync,writeFileSync,existsSync} from 'node:fs';
import {join} from 'node:path';
import {through} from './verify-through.mjs';

// Build a portable local viewer from an existing through recording. Nothing
// under the game's virtual file system is read by this tool.
const [trace,media]=process.argv.slice(2);
if(!trace||!media)throw Error('Usage: node tools/zone-report.mjs <through trace folder> <comparison folder>');
const files=['pass','transit','crossing'].map(k=>readFileSync(join(trace,'gamma-'+k+'.csv'),'utf8'));
const log=readFileSync(join(trace,'engine.log'),'utf8');
const result=through(log,files);
const movie=Number(log.match(/Gamma crossing: movie (\d+) frames/)?.[1]);
if(!movie||Math.abs(movie*.56-result.metres)>1)throw Error('Expected a through movie sampled at 0.56 m');
let last=null,length=0;
const samples=[],starts=[];
for(const data of files){
  starts.push(length);
  const rows=data.trim().split(/\r?\n/);
  const cols=rows.shift().split(',');
  for(const row of rows){
    const fields=row.split(','),p=['x','y','z'].map(k=>+fields[cols.indexOf(k)]);
    if(last)length+=Math.hypot(...p.map((x,i)=>x-last[i]));
    if(length>=samples.length*2)samples.push(p.map(x=>+x.toFixed(2)));
    last=p;
  }
}
const names=['Затон','Юпитер','Припять','Путепровод','X8','Насыпь'];
const photos=['01-Zaton','02-Jupiter','03-Pripyat','04-Underpass','05-X8','06-Trail'];
const read=name=>readFileSync(join(media,'Extreme 1440p','Extreme-'+name+'.csv'),'utf8')
  .trim().split(/\r?\n/).slice(1).map(s=>s.replaceAll('"','').split(','));
const before=read('before'),after=read('after');
for(const file of ['Zaton.jpg','Zaton-Yanov-Pripyat.mp4','pair-04.jpg','compare.mp4',...photos.concat('04-Underpass-before').map(n=>'Extreme 1440p/'+n+'.jpg')])
  if(!existsSync(join(media,file)))throw Error('Missing '+file);
const rows=names.map((name,i)=>{
  const b=before[i],a=after[i];
  if(a[0]!==b[0]||a[1]!==b[1]||a[2]!==b[2]||![b[3],...a.slice(3)].every(v=>Number.isFinite(+v)))throw Error('Mismatched timings');
  const values=[b[3],a[3],a[4],a[6]].map(x=>Number(x).toLocaleString('ru-RU'));
  return '<tr><td><a href="Extreme 1440p/'+photos[i]+'.jpg">'+name+' ↗</a></td>'+values.map(n=>'<td>'+n+'</td>').join('')+'</tr>';
}).join('');
const path=samples.map((p,i)=>(i?'L':'M')+(1000*i/(samples.length-1)).toFixed(1)+' '+(62-p[1])).join('');
const html=`<!doctype html><html lang="ru"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gamma-Ray · Затон — Припять</title>
<style>
*{box-sizing:border-box}body{background:#111715;color:#f0f1e8;margin:0 auto;max-width:1120px;padding:32px 4vw 68px;font:16px/1.55 "Segoe UI",sans-serif}
h1,h2{letter-spacing:-.035em;line-height:1.12}h1{font-size:clamp(30px,5vw,56px);margin:10px 0 20px}h2{margin-top:44px;font-size:28px}
a,small,output{color:#c5e4a6}small{letter-spacing:.16em;font-size:12px;font-weight:600}p{color:#aebcb3;max-width:80ch}
video,.wipe,img{display:block;width:100%;border-radius:6px;background:#080b0b}
nav,header{display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap}nav{margin:12px 0}
button{font:inherit;background:#26312c;color:#eaf0de;border:1px solid #45544a;cursor:pointer;border-radius:5px;padding:6px 12px}
button:hover,button[aria-current=true]{background:#c5e4a6;color:#142018}svg{display:block;width:100%;height:70px}
input{width:100%;accent-color:#c5e4a6;cursor:pointer;margin:0}output,table{font-variant-numeric:tabular-nums}
table{width:100%;border-collapse:collapse;text-align:right}th,td{border-bottom:1px solid #344038;padding:9px 4px}th{font-size:13px;color:#aebcb3}
td:first-child,th:first-child{text-align:left}td:nth-child(3){font-weight:600}td a{text-decoration:none}
.wipe{position:relative;aspect-ratio:16/9;overflow:hidden}.wipe img{position:absolute;inset:0}
#older{clip-path:inset(0 50% 0 0)}#rail{position:absolute;top:0;height:100%;left:50%;width:2px;background:#eee}
@media(max-width:600px){body{font-size:14px;padding-top:16px}th{font-size:11px}button{font-size:13px;padding:6px}nav{justify-content:flex-start}}
</style>
<header><small>GAMMA-RAY　 /　 R4 + HORIZON</small><a href="#test">Сравнение графики ↓</a></header>
<h1>Затон → Янов → Припять</h1>
<p>Один персонаж · ${Math.round(length)} м · 3 участка · ускоренная запись без звука</p>
<video id="walk" controls playsinline poster="Zaton.jpg" preload="metadata" src="Zaton-Yanov-Pripyat.mp4"></video>
<nav>${['Затон','Янов','Насыпь'].map((name,i)=>'<button data-m="'+starts[i]+'">'+name+'</button>').join('')}<output id="distance"></output></nav>
<svg viewBox="0 0 1000 72" preserveAspectRatio="none" aria-label="Высота маршрута">
<path fill="#2b4038" d="${path} L1000 72 L0 72Z"/><path fill="none" stroke="#94b8a2" stroke-width="2" d="${path}"/>
<path id="cursor" stroke="#fdda92" stroke-width="3" d="M0 0V72"/></svg>
<input id="seek" type="range" min="0" max="${length}" value="0" step="0.56" aria-label="Расстояние от старта">
<output id="xyz"></output>
<p>На графике показана высота. Метки и координаты рассчитаны по траектории с шагом около двух метров. Нажми на название участка или передвинь ползунок. Ролик записан в 720p для проверки непрерывности движения.</p>
<h2 id="test">Путепровод · 2560 × 1440</h2>
<p>Слева видна полоса света у камеры. Справа тот же проём после исправления. Передвинь границу для сравнения.</p>
<div class="wipe"><img alt="После" src="Extreme 1440p/04-Underpass.jpg"><img id="older" alt="До" src="Extreme 1440p/04-Underpass-before.jpg"><div id="rail"></div></div>
<input id="split" type="range" value="50" aria-label="Граница сравнения">
<h2>Extreme · MSAA 2× · DX11</h2>
<table><thead><tr><th>Кадр</th><th>FPS до</th><th>FPS после</th><th>P95, мс</th><th>&gt;16,67 мс</th></tr></thead><tbody>${rows}</tbody></table>
<p>Нажми на участок, чтобы открыть исходный кадр. Замеры охватывают весь цикл оптимизации. В каждой точке учтены 240 интервалов после 90 кадров прогрева без записи. Последние два столбца относятся к итоговому прогону.</p>
<h2>Базовый R4 и R4 с Horizon</h2>
<video controls playsinline preload="none" poster="pair-04.jpg" src="compare.mp4"></video>
<p>Раннее сравнение рассеяния света. Шесть разных ракурсов со склейками, фазы погоды могут различаться.</p>
<script>
const el=id=>document.getElementById(id),v=el('walk'),s=el('seek'),points=${JSON.stringify(samples)},max=Number(s.max);
const buttons=Array.from(document.querySelectorAll('button'));
function update(m){
 s.value=m;el('cursor').setAttribute('transform','translate('+(m/max*1000)+' 0)');
 el('distance').value=Math.round(m)+' / '+Math.round(max)+' м';
 const p=points[Math.min(points.length-1,Math.round(m/2))];
 el('xyz').value='X '+p[0]+'　 Y '+p[1]+'　 Z '+p[2];
 buttons.forEach((b,i)=>b.setAttribute('aria-current',m>=+b.dataset.m&&(!buttons[i+1]||m<+buttons[i+1].dataset.m)));
}
function jump(m){v.currentTime=m/(24*.56);update(m)}
buttons.forEach(b=>b.onclick=()=>jump(Number(b.dataset.m)));
s.oninput=()=>jump(Number(s.value));v.ontimeupdate=()=>update(Math.min(max,v.currentTime*24*.56));update(0);
el('split').oninput=e=>{const x=e.target.value;el('older').style.clipPath='inset(0 '+(100-x)+'% 0 0)';el('rail').style.left=x+'%'};
</script></html>`;
writeFileSync(join(media,'index.html'),html);

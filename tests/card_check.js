// Device card logic of the web page (main/web/index.html, block CARD-LOGIC): create, points, measurements, file, old cards, text for the AI.
// Run by tests/run.sh; reads the block from the page so the test follows the real code.
const fs=require('fs'),path=require('path');
const html=fs.readFileSync(path.join(__dirname,'..','main','web','index.html'),'utf8');
const m=html.match(/\/\*CARD-LOGIC-BEGIN\*\/([\s\S]*?)\/\*CARD-LOGIC-END\*\//);
if(!m){console.error('CARD-LOGIC block not found in index.html');process.exit(1)}
const K=new Function(m[1]+';return{cardNew,cardAddPoint,cardRenamePoint,cardMovePoint,cardRemovePoint,cardPtMeasCount,cardAddMeas,cardMigrate,cardFiles,cardOpenBuf,cardPtName,cardAiText,zipBytes,cardPoint,cardFileName,cardsFromOldHist,cardMeasDetail}')();
let bad=0,n=0;const ok=(name,c)=>{n++;if(!c){bad++;console.error('FAIL '+name)}};
const eq=(name,a,b)=>ok(name+' (got '+JSON.stringify(a)+', want '+JSON.stringify(b)+')',JSON.stringify(a)===JSON.stringify(b));
const keys=c=>c.points.map(p=>p.key);
(async()=>{
eq('motor horizontal points',keys(K.cardNew('motor',{})),['nde','de']);
eq('motor vertical points',keys(K.cardNew('motor',{orient:'v'})),['top','bottom']);
eq('motor with load adds a load point',keys(K.cardNew('motorload',{sub:'pump'})),['nde','de','load']);
eq('vertical motor with load',keys(K.cardNew('motorload',{sub:'gear',orient:'v'})),['top','bottom','load']);
eq('unit has one point by default',keys(K.cardNew('unit',{sub:'car'})),['unit:car']);
eq('unknown unit kind is "other"',keys(K.cardNew('unit',{sub:'x'})),['unit:other']);
eq('unknown load is "other"',K.cardNew('motorload',{sub:'zzz'}).sub,'other');
let threw=false;try{K.cardNew('compressor')}catch(e){threw=true}ok('compressor is not offered yet',threw);
// points
const c=K.cardNew('unit',{sub:'ac',name:'Кондиционер'});
const p=K.cardAddPoint(c,'  Левая панель ',0.25,0.5);
eq('custom point name trimmed',p.name,'Левая панель');eq('custom point id is new',p.id,'p2');ok('custom point is marked',p.custom===true);
threw=false;try{K.cardAddPoint(c,'   ')}catch(e){threw=true}ok('empty point name refused',threw);
K.cardRenamePoint(c,'p2','Правая панель');eq('rename',K.cardPoint(c,'p2').name,'Правая панель');
K.cardMovePoint(c,'p2',0.8,0.4);eq('move',[K.cardPoint(c,'p2').x,K.cardPoint(c,'p2').y],[0.8,0.4]);
eq('template name via translator',K.cardPtName(c,c.points[0],s=>'['+s+']'),'[Рама у компрессора]');
eq('load name mentions the load',K.cardPtName(K.cardNew('motorload',{sub:'fan'}),{key:'load'},s=>s),'Нагрузка: вентилятор');
// measurements
const a=K.cardAddMeas(c,{pid:'p1',s:'vib',v:2.2,t:'2026-11-05',dir:'vert',cond:'load'});
K.cardAddMeas(c,{pid:'p1',s:'vib',v:3.1,t:'2026-12-12',dir:'vert',cond:'load',note:'шум'});
K.cardAddMeas(c,{pid:'p2',s:'vib',v:1.1,t:'2026-12-12'});
eq('meas ids grow',c.meas.map(x=>x.id),[1,2,3]);ok('meas has uid',a.uid&&a.uid.length>8);
threw=false;try{K.cardAddMeas(c,{pid:'p9',s:'vib',v:1})}catch(e){threw=true}ok('measurement into a missing point refused',threw);
threw=false;try{K.cardAddMeas(c,{pid:'p1',s:'xyz',v:1})}catch(e){threw=true}ok('unknown sensor refused',threw);
threw=false;try{K.cardAddMeas(c,{pid:'p1',s:'vib',v:'abc'})}catch(e){threw=true}ok('bad value refused',threw);
eq('count of the point',K.cardPtMeasCount(c,'p2'),1);
// deleting a point: the user chooses; nothing disappears silently
const c1=JSON.parse(JSON.stringify(c)),c2=JSON.parse(JSON.stringify(c));
eq('drop removes the measurements',[K.cardRemovePoint(c1,'p2','drop'),c1.meas.length,c1.points.length],[1,2,1]);
eq('keep leaves them in the history',[K.cardRemovePoint(c2,'p2','keep'),c2.meas.length,c2.meas[2].pid],[1,3,null]);
eq('kept measurement remembers the point name',c2.meas[2].ptn,'Правая панель');
// the file: a second person opens it with nothing else
const ph=new Uint8Array([1,2,3,4,5]);c.photos=[{n:'a.jpg',bytes:ph}];
const parts=K.zipBytes(K.cardFiles(c));const buf=Buffer.concat(parts.map(x=>Buffer.from(x)));
const back=await K.cardOpenBuf(buf.buffer.slice(buf.byteOffset,buf.byteOffset+buf.length));
eq('file keeps uid',back.uid,c.uid);eq('file keeps points',back.points.length,2);eq('file keeps measurements',back.meas.length,3);
eq('file keeps the photo',Array.from(back.photos[0].bytes),[1,2,3,4,5]);eq('file keeps the measurement point link',back.meas[0].pid,'p1');
ok('file name is a zip name',/^kamerton_.+\.zip$/.test(K.cardFileName(c)));
// old cards and wrong files
const v2={v:2,uid:'u-1',name:'Насос',no:'SW-2',log:[],meas:[{uid:'m1',id:1,t:'2026-11-01',s:'vib',v:2.5,pt:'p1|вертикально'},{uid:'m2',id:2,t:'2026-12-01',s:'vib',v:3.5,pt:'p1|вертикально'},{uid:'m3',id:3,t:'2026-12-01',s:'vib',v:1.0,pt:'m2|вдоль вала'},{uid:'m4',id:4,t:'2026-12-01',s:'rpm',v:1450}]};
const mg=K.cardMigrate(JSON.parse(JSON.stringify(v2)));
eq('old card becomes v3',mg.v,3);eq('old card keeps its uid',mg.uid,'u-1');eq('old points are made from the old names',keys(mg),['legacy:p1','legacy:m2']);
eq('old measurement is linked to the point',[mg.meas[0].pid,mg.meas[0].dir,mg.meas[0].pt],['p1','vert',undefined]);
eq('old measurement without a point stays without',mg.meas[3].pid,undefined);
eq('old point name',K.cardPtName(mg,mg.points[0],s=>s),'Насос, у муфты');
threw=false;try{K.cardMigrate({v:9,meas:[]})}catch(e){threw=e.code==='newer'}ok('newer format refused',threw);
threw=false;try{K.cardMigrate({v:3})}catch(e){threw=e.code==='bad'}ok('card without measurements refused',threw);
threw=false;try{await K.cardOpenBuf(new ArrayBuffer(10))}catch(e){threw=true}ok('not a zip refused',threw);
// text for the AI
const prompt='ANSWER IN {LANG}\n{FORM}\n=== END OF INSTRUCTIONS ===';
const t=K.cardAiText(c,{prompt,lang:'English',today:'2026-12-24',heads:['1. Summary','2. Measured']});
ok('ai: prompt first',t.startsWith('ANSWER IN English\n1. Summary'));ok('ai: has data markers',t.includes('=== BEGIN CARD DATA')&&t.includes('=== END CARD DATA ==='));
ok('ai: series per point and direction',t.includes('### p1 frame at the compressor, vertical'));ok('ai: change +41%',t.includes('+41%'));
ok('ai: user note marked as untrusted',t.includes('<<<USER_NOTES')&&t.includes('user note: "шум"'));ok('ai: no photos included',t.includes('Photos: 1 in the original card; NOT included'));
const mixed=JSON.parse(JSON.stringify(c));mixed.meas[1].cond='bench';
ok('ai: mixed conditions flagged',K.cardAiText(mixed,{prompt,lang:'English',today:'2026-12-24',heads:[]}).includes('different conditions'));
const t2=K.cardAiText(c,{prompt,lang:'English',today:'2027-06-01',heads:[]});ok('ai: old measurement flagged',/last measurement is \d+ days old/.test(t2));
const t3=K.cardAiText(mg,{prompt,lang:'English',today:'2026-12-24',heads:[]});ok('ai: old card works too',t3.includes('pump, coupling end')||t3.includes('p1')&&t3.includes('legacy')||t3.includes('### p1'));
// the saved measurements of the old step-by-step test become cards
const old=[{t:Date.parse('2026-11-01T10:00:00Z'),pump:'P-101',kind:0,prof:{name:'P-101',kw:15,nom:1460,mains:50},v:3.1,walk:[{v:2.0},{v:3.1},null,{v:1.0}]},
  {t:Date.parse('2026-12-01T10:00:00Z'),pump:'P-101',kind:0,prof:{name:'P-101',kw:15,nom:1460},v:2.4,pt:2},{t:Date.parse('2026-12-02T10:00:00Z'),pump:'Unit A',kind:1,v:1.7,walk:[{v:1.7},{v:1.2}]},{t:0,v:9}];
const oc=K.cardsFromOldHist(old);
eq('old history: one card per pump name',oc.map(x=>x.name).sort(),['P-101','Unit A']);
const p1=oc.find(x=>x.name==='P-101');
eq('old history: passport taken',[p1.kw,p1.rpm,p1.hz],['15','1460','50']);
eq('old history: every number kept',p1.meas.map(m=>m.v),[2,3.1,1,2.4]);eq('old history: points of a pump',p1.points.map(q=>q.key),['legacy:m1','legacy:m2','legacy:p2']);
eq('old history: dates',p1.meas.map(m=>m.t),['2026-11-01','2026-11-01','2026-11-01','2026-12-01']);
eq('old history: unit points are named',oc.find(x=>x.name==='Unit A').points.map(q=>q.name),['Точка 1','Точка 2']);
eq('old history: a record without a time is skipped',oc.reduce((a,x)=>a+x.meas.length,0),6);
const ocf=await K.cardOpenBuf((()=>{const b=Buffer.concat(K.zipBytes(K.cardFiles(p1)).map(x=>Buffer.from(x)));return b.buffer.slice(b.byteOffset,b.byteOffset+b.length)})());eq('old history card saves and opens',ocf.meas.length,4);
// a real card made on an iPhone (air-conditioner, name empty, measurements with date, value, direction, condition only)
const real=fs.readFileSync(path.join(__dirname,'data','ac-card-2026-12-24.zip'));
const rc=await K.cardOpenBuf(real.buffer.slice(real.byteOffset,real.byteOffset+real.length));
eq('real card: opens',[rc.kind,rc.sub,rc.meas.length,rc.points.length],['unit','ac',2,1]);eq('real card: values',rc.meas.map(m=>m.v),[3.43,51.7]);
ok('real card: file name without a name is still a name',/^kamerton_karta_/.test(K.cardFileName(rc)));
rc.name='Кондиционер';ok('real card: the name goes to the file name',/^kamerton_Кондиционер_/.test(K.cardFileName(rc)));
const tr=K.cardAiText(rc,{prompt,lang:'English',today:'2026-12-24',heads:[]});
ok('real card: AI text says the zones are not a norm for a unit',tr.includes('NOT a norm or a limit'));ok('real card: old measurement has no invented details',!/measured by the Kamerton stick/.test(tr));
// what the stick reports is kept as it came, and nothing else is made up
const e=K.cardNew('motor',{name:'M'}),mm=K.cardAddMeas(e,{pid:'p1',s:'vib',v:2.4,ts:Date.parse('2026-12-24T10:15:00'),dur:10,u:'mm/s',by:'stick',fw:'0.5.1',x:{axes:[{n:'X',role:'V',v:2.4,fp:24.6,ku:3.1,cr:3.9},{n:'Y',v:1.1,fp:24.6,ku:2.9,cr:3.1},{n:'Z',v:0.7,fp:49,ku:3,cr:3}],peak:{hz:24.6,v:2.1},rpm:{hz:24.6,src:'auto',conf:.9,approx:false}}});
eq('stick data: kept',[mm.by,mm.fw,mm.dur,mm.u,mm.t],['stick','0.5.1',10,'mm/s','2026-12-24']);
const dd=K.cardMeasDetail(mm);ok('stick data: shown to the AI',/measured by the Kamerton stick \(firmware 0.5.1\)/.test(dd)&&dd.includes('main peak 24.6 Hz')&&dd.includes('speed used by the page 1476 rpm (source auto)')&&dd.includes('10 s long'));
const hm=K.cardAddMeas(e,{pid:'p2',s:'vib',v:2.0,by:'manual',inst:'Fluke 805',u:'mm/s'});ok('manual instrument: named',hm.inst==='Fluke 805'&&hm.man===1&&K.cardMeasDetail(hm).includes('instrument "Fluke 805"'));
const hn=K.cardAddMeas(e,{pid:'p2',s:'amp',v:5,by:'manual'});ok('manual without a name is said so',K.cardMeasDetail(hn).includes('name not given'));
const big=K.cardAddMeas(e,{pid:'p1',s:'snd',v:50,x:{a:'x'.repeat(3000)}});ok('too big extra data is dropped, the number stays',big.x===undefined&&big.v===50);
if(bad)process.exit(1);console.log('ok: '+n+' device-card cases');
})();

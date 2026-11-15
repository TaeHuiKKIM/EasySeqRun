import sys,pathlib,tempfile,time,subprocess,json,os
sys.path.insert(0,str(pathlib.Path('/src/tests')))
from mouse_check import Terminal
OUT=pathlib.Path('/src/tests/out/audit-2026-11-14');OUT.mkdir(parents=True,exist_ok=True)
results=[]
def shot(t,name):
 (OUT/(name+'.txt')).write_text(t.text())
 (OUT/(name+'.ansi')).write_text(t.tmux('capture-pane','-p','-e','-t',t.name))
def case(name,fn,cols=100,rows=30):
 with tempfile.TemporaryDirectory(prefix='esr-hard-') as work:
  pathlib.Path(work,'input.txt').write_text('a\nb\nc\n')
  pathlib.Path(work,'long.txt').write_text('L'*3000+'END_SENTINEL\n')
  t=Terminal(work,cols,rows)
  try:
   details=fn(t,pathlib.Path(work));results.append({'case':name,'result':'OBSERVED','details':details});print(name,details,flush=True)
  except Exception as e:
   results.append({'case':name,'result':'HARNESS_ERROR','error':str(e)});shot(t,name+'-harness-error');print(name,'HARNESS_ERROR',str(e),flush=True)
  finally:t.close()
def runedit(t,cmd):
 t.click('3 구성/실행');t.click('명령>');t.send('\x15'+cmd+'\r');t.expect('실행 판정:')
def fkey(t,key):t.tmux('send-keys','-t',t.name,key);t.drain()
def selected_search(t,w):t.send(w+'\r');t.click('[ 설명 읽기 ]')
def keyword_loss(t,w):
 t.send('이어 쓰기\r');t.expect('echo 추가한줄 >> memo.txt');shot(t,'keyword-search')
 t.click('[ 설명 읽기 ]');t.click('[ 이 명령 사용 ]');shot(t,'keyword-import')
 return {'original':'echo 추가한줄 >> memo.txt','actual':t.text().splitlines()[3].strip()}
def head_loss(t,w):
 runedit(t,'head -1 input.txt');t.click('1 찾기');t.click('검색어>');t.send('\x15head\r');t.click('[ 설명 읽기 ]');t.click('[ 옵션 선택 ]');shot(t,'head-numeric-import');t.click('[ 명령 확인 ]');shot(t,'head-numeric-applied')
 return {'original':'head -1 input.txt','actual':t.text().splitlines()[3].strip()}
def confirm_keys(t,w):
 cmd='cp input.txt one two three four five six seven eight nine ten eleven twelve thirteen'
 runedit(t,cmd);t.click('[ 실행하기 ]');t.expect('실행할까요?');shot(t,'confirm-before')
 before=t.text();fkey(t,'NPage');after=t.text();shot(t,'confirm-after-pgdn');t.mouse(30,10,65);wheel=t.text();shot(t,'confirm-after-wheel')
 t.click('[ 취소 ]')
 return {'pgdn_changed':before!=after,'wheel_changed':after!=wheel,'file_created':(w/'one').exists()}
def stale_flow(t,w):
 runedit(t,'cat input.txt | wc -l');t.click('[ 수정 ]');t.send('\x15pwd');t.click('4 연결 원리');shot(t,'stale-flow')
 return {'new_input':t.text().splitlines()[3].strip(),'old_pipeline_visible':'cat input.txt | wc -l' in t.text()}
def longoutput(t,w):
 def readall():
  seen=[];prev=''
  for i in range(25):
   text=t.text()
   if text==prev:break
   seen.append(text);prev=text;fkey(t,'NPage')
  return '\n'.join(seen)
 runedit(t,'cat long.txt');t.click('[ 실행하기 ]');t.expect('[실행 결과]')
 simple=readall();shot(t,'long-output-end');(OUT/'long-output-simple-all.txt').write_text(simple)
 t.click('[ 자세히 읽기 ]');detail=readall();shot(t,'long-output-detail-end');(OUT/'long-output-detail-all.txt').write_text(detail)
 return {'simple_has_end':'END_SENTINEL' in simple,'simple_truncation_notice':'출력 일부만' in simple,'detail_has_end':'END_SENTINEL' in detail}
def empty_search(t,w):
 t.send('복사\r');t.click('[ 다시 입력 ]');t.send('\x15\r');shot(t,'empty-search-old-results')
 return {'empty_input':t.text().splitlines()[3].strip(),'old_result_visible':'검색 결과: 복사' in t.text()}
def zerooptions(t,w):
 selected_search(t,'pwd');fkey(t,'F3');shot(t,'pwd-empty-options')
 return {'empty_option_dialog':'옵션 선택' in t.text(),'arg_editor_visible':'인자>' in t.text()}
def resize_matrix(t,w):
 log=[]
 states=['search','detail','run','flow','help','catalog','options']
 for state in states:
  t.send('\x1b');t.click('1 찾기');t.click('검색어>');t.send('\x15head\r')
  if state in ['detail','options']:t.click('[ 설명 읽기 ]')
  if state=='run':runedit(t,'head -n 2 input.txt')
  if state=='flow':runedit(t,'head -n 2 input.txt');t.click('4 연결 원리')
  if state=='help':t.open_help()
  if state=='catalog':fkey(t,'F2')
  if state=='options':t.click('[ 옵션 선택 ]');t.click('값:');t.send('\x157')
  for col,row in [(79,24),(80,23),(1,1),(40,10),(80,24),(100,30),(160,60),(80,24)]:
   t.resize(col,row)
   if col<80 or row<24:
    t.send('y\r');assert not (w/'copy.txt').exists()
   else:assert 'EasySeqRun' in t.text()
   log.append([state,col,row])
  shot(t,'resize-'+state)
  t.send('\x1b')
 return {'resizes':len(log),'details':log}
for name,fn,col,row in [('keyword_loss',keyword_loss,100,30),('head_loss',head_loss,100,30),('confirm_keys',confirm_keys,80,24),('stale_flow',stale_flow,100,30),('longoutput',longoutput,100,30),('empty_search',empty_search,100,30),('zerooptions',zerooptions,100,30),('resize_matrix',resize_matrix,100,30)]:case(name,fn,col,row)
(OUT/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2))

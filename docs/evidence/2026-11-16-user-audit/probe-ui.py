import sys,pathlib,tempfile,subprocess,json,os,time
sys.path.insert(0,'/src/tests')
from mouse_check import Terminal
OUT=pathlib.Path('/src/docs/evidence/2026-11-16-user-audit')
results=[]
def snap(t,name):
 s=t.text();(OUT/(name+'.txt')).write_text(s);return s
def key(t,k):t.tmux('send-keys','-t',t.name,k);t.drain()
def analyze(t,c):t.click('3 구성/실행');t.click('명령>');t.send('\x15'+c+'\r')
def detail(t,c):t.click('1 찾기');t.click('검색어>');t.send('\x15'+c+'\r');t.click('[ 설명 읽기 ]')
def probe(name,fn):
 with tempfile.TemporaryDirectory(prefix='esr-audit16-') as wd:
  w=pathlib.Path(wd);(w/'input.txt').write_text('apple\nbanana\ncarrot\n');(w/'fruits.txt').write_text('apple\nbanana\ncarrot\n');(w/'scores.txt').write_text('kim,90\nlee,80\n');t=Terminal(wd)
  try:
   result=fn(t,w);results.append({'case':name,'observed':result});print(name,result,flush=True)
  except Exception as e:results.append({'case':name,'probe_error':str(e)});print(name,'PROBE_ERROR',str(e).splitlines()[0],flush=True)
  finally:
   snap(t,name);t.send('\x03');t.close()
def paste(t,w):
 t.click('3 구성/실행');t.send('touch pasted.txt\n\ny\n');return {'file_created_without_separate_confirmation':(w/'pasted.txt').exists()}
def race(t,w):
 (w/'out.txt').write_text('old output\n');analyze(t,'cat < input.txt > out.txt');t.click('[ 실행하기 ]');t.expect('실행할까요?');snap(t,'race-before');(w/'out.txt').unlink();os.link(w/'input.txt',w/'out.txt');t.send('y');return {'input_after':(w/'input.txt').read_text()}
def cut(t,w):
 analyze(t,'cut -f 1 -f 2 scores.txt');detail(t,'cut');t.click('[ 옵션 선택 ]');t.click('[ 명령 확인 ]');s=t.text();return {'rewritten':next(x.strip() for x in s.splitlines() if '명령>' in x),'native':subprocess.run(['cut','-f','1','-f','2','scores.txt'],cwd=w,capture_output=True,text=True).returncode}
def grep_tutorial(t,w):
 detail(t,'grep');t.click('[ 이 명령 사용 ]');analyze(t,'grep zzz input.txt');t.click('[ 실행하기 ]');s=t.text();return {'tutorial_says_fix_error':'오류를 보고' in s,'not_error_explained':'오류가 아님' in s,'complete':'완료 |' in s}
def stale_detail(t,w):
 detail(t,'단어 수');t.click('[ 옵션 선택 ]');t.click('[ 인자 수정 ]');t.send('\x15fruits.txt\r');t.click('[ 명령 확인 ]');snap(t,'edited-option-command');t.click('2 설명');t.click('[ 옵션 선택 ]');t.click('[ 명령 확인 ]');return next(x.strip() for x in t.text().splitlines() if '명령>' in x)
def flow_fail(t,w):
 analyze(t,'cat missing.txt');t.click('[ 실행하기 ]');t.click('4 연결 원리');t.send('d');key(t,'NPage');return {'normal_exit_label':'정상 종료 (종료 코드 1)' in t.text()}
def option_guard(t,w):
 detail(t,'head');t.click('[ 옵션 선택 ]');t.click('값: 2');t.send('\x15abc\r');t.click('[ 명령 확인 ]');s=t.text();return {'invalid_number_allowed':'실행 판정: 가능' in s}
def stale_run(t,w):
 analyze(t,'cat input.txt');t.click('[ 실행하기 ]');t.click('[ 수정 ]');t.send('\x15pwd');return {'old_result_visible':'apple' in t.text(),'dirty_warning':'입력이 바뀜' in t.text()}
def resize(t,w):
 for col,row in [(80,24),(79,24),(80,23),(1,1),(160,50),(80,24),(100,30)]:t.resize(col,row)
 t.click('3 구성/실행');t.send('pwd\r');t.click('[ 실행하기 ]');return {'recovered':'종료 코드 0' in t.text()}
for name,fn in [('paste',paste),('race',race),('cut',cut),('grep-tutorial',grep_tutorial),('option-reopen',stale_detail),('flow-failure',flow_fail),('option-value',option_guard),('stale-result',stale_run),('extreme-resize',resize)]:probe(name,fn)
(OUT/'ui-results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2))

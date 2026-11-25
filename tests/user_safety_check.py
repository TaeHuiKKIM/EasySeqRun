#!/usr/bin/env python3
import pathlib,tempfile,subprocess,sys,os,json
from mouse_check import Terminal,ROOT
os.environ['LC_ALL']='C.UTF-8'
OUT=ROOT/'tests/out/user-safety';OUT.mkdir(parents=True,exist_ok=True)
def key(t,k):t.tmux('send-keys','-t',t.name,k);t.drain()
def analyze(t,c):t.click('2 구성/실행');t.click('명령>');t.send('\x15'+c+'\r')
def detail(t,c):t.click('1 찾기');t.click('검색어>');t.send('\x15'+c+'\r');t.click('[ 설명 보기 ]')
def paste(t,w):
 t.click('2 구성/실행');t.send('touch pasted.txt\n\ny\n');assert not (w/'pasted.txt').exists()
 t.send('\x1b');t.click('2 구성/실행');t.click('명령>');t.send('\x15\x1b[200~touch bracketed.txt\n\ny\n\x1b[201~');assert not (w/'bracketed.txt').exists()
 t.send('\x15\x1b[200~pwd');t.drain();t.send('\x1b[201~');assert '[실행 결과]' not in t.text();t.send('\r');t.click('[ 실행하기 ]');t.expect('실행을 마쳤습니다')
def modal_paste_quit(t,w):
 analyze(t,'echo hi > quit.txt');t.click('[ 실행하기 ]');t.expect('실행할까요?');t.send('\x1b[200~');t.send('\x03');t.confirm_exit();assert not (w/'quit.txt').exists()
def race(t,w):
 (w/'out.txt').write_text('old');analyze(t,'cat < input.txt > out.txt');t.click('[ 실행하기 ]');t.expect('실행할까요?');(w/'out.txt').unlink();os.link(w/'input.txt',w/'out.txt');t.send('y');assert (w/'input.txt').read_text()=='apple\nbanana\n'
def reopen(t,w):
 detail(t,'단어 수');t.click('[ 옵션 선택 ]');t.click('파일/인자>');t.send('\x15fruits.txt\r');t.click('[ 명령 확인 ]');t.expect('명령> wc -w fruits.txt');t.click('1 찾기');t.click('[ 옵션 선택 ]');t.click('[ 명령 확인 ]');t.expect('명령> wc -w fruits.txt')
 detail(t,'단어 수');t.click('[ 실행 준비 ]');analyze(t,'wc -w fruits.txt');t.click('1 찾기');t.click('[ 옵션 선택 ]');t.click('[ 명령 확인 ]');t.expect('명령> wc -w fruits.txt')
def duplicate(t,w):
 analyze(t,'cut -f 1 -f 2 scores.txt');detail(t,'cut');t.click('[ 옵션 선택 ]');assert '가져올 수 없습니다' in t.text();t.send('\x1b');t.click('2 구성/실행');t.expect('명령> cut -f 1 -f 2 scores.txt')
def no_match(t,w):
 t.click('[?] 도움말');t.send('g')
 detail(t,'grep');t.click('[ 실행 준비 ]');analyze(t,'grep zzz input.txt');t.click('[ 실행하기 ]');t.expect('일치하는 줄이 없습니다')
 t.expect('실행 결과를 확인한 뒤 [연결 원리]를 누르세요.')
def stale(t,w):
 analyze(t,'cat input.txt');t.click('[ 실행하기 ]');t.click('[ 수정 ]');t.send('\x15pwd');assert 'apple' not in t.text();t.expect('입력이 바뀌었습니다')
def failure(t,w):
 analyze(t,'cat missing.txt');t.click('[ 실행하기 ]');t.click('3 연결 원리');t.send('d');assert '정상 종료 (종료 코드 1)' not in t.text();t.expect('종료 코드 1')
def value(t,w):
 detail(t,'head');t.click('[ 옵션 선택 ]');t.click('값: 2');t.send('\x15abc\r');t.click('[ 명령 확인 ]');assert '×' in t.text();t.expect('숫자')
def preview(t,w):
 detail(t,'head');t.click('[ 옵션 선택 ]');t.click('파일/인자>');t.send('\x15'+'a'*120+' END\r');t.resize(80,24);t.expect('...')
failed=0
for name,fn in [(f.__name__,f) for f in (paste,modal_paste_quit,race,reopen,duplicate,no_match,stale,failure,value,preview)]:
 if len(sys.argv)>1 and name not in sys.argv[1:]:continue
 with tempfile.TemporaryDirectory(prefix='esr-safety-') as wd:
  w=pathlib.Path(wd)
  for file in ['input.txt','fruits.txt','scores.txt']:(w/file).write_text('apple\nbanana\n')
  t=Terminal(wd)
  try:fn(t,w);print('PASS',name,flush=True)
  except Exception as e:failed+=1;print('FAIL',name,str(e).splitlines()[0] if str(e) else 'assertion',flush=True);(OUT/(name+'.txt')).write_text(t.text())
  finally:t.send('\x03');t.close()
with tempfile.TemporaryDirectory(prefix='esr-cli-safety-') as wd:
 w=pathlib.Path(wd);(w/'input.txt').write_text('a,b\nc,d\n')
 for c in ['cut -d, -f1 input.txt','tail -n+2 input.txt','head -n-1 input.txt','echo input.txt > input.txt']:
  r=subprocess.run([str(ROOT/'esr'),'--explain',c],cwd=w,capture_output=True)
  if r.returncode:failed+=1;print('FAIL explain',c,flush=True)
  else:print('PASS explain',c,flush=True)
 r=subprocess.run([str(ROOT/'esr'),'--run','cat missing.txt','--raw','--strict'],cwd=w,capture_output=True)
 if r.returncode!=1 or b'cat:' not in r.stderr:failed+=1;print('FAIL strict',flush=True)
 else:print('PASS strict',flush=True)
r=subprocess.run([str(ROOT/'esr'),'--run','cat /dev/null > /dev/null','--yes','--raw','--strict'],capture_output=True)
if r.returncode:failed+=1;print('FAIL devnull',flush=True)
else:print('PASS devnull',flush=True)
print('Failures:',failed,flush=True);sys.exit(bool(failed))

#!/usr/bin/env python3
"""Regression checks for audited UI defects. Uses only temporary fixtures."""
import pathlib, tempfile, sys, re
from mouse_check import Terminal, ROOT
OUT=ROOT/'tests/out/hardening';OUT.mkdir(parents=True,exist_ok=True)

def key(t,k):t.tmux('send-keys','-t',t.name,k);t.drain()
def analyze(t,cmd):
 t.click('2 구성/실행');t.click('명령>');t.send('\x15'+cmd+'\r');assert any(label in t.text() for label in ('실행하기','실행 판정: 불가','다시 입력'))
def detail(t,name):
 t.click('1 찾기');t.click('검색어>');t.send('\x15'+name+'\r');t.click('[ 설명 보기 ]')
def pages(t):
 seen=[];prev=''
 for _ in range(30):
  text=t.text()
  if text==prev:break
  seen.append(text);prev=text;key(t,'NPage')
 return '\n'.join(seen)
def f03(t,w):
 (w/'long.txt').write_text('A'*3000+'END_SENTINEL\n')
 analyze(t,'cat long.txt');t.click('[ 실행하기 ]');t.expect('[실행 결과]')
 text=pages(t)
 # The sentinel can span two terminal rows. Remove only the screen's edge and padding.
 visible=''.join(row.rstrip().removesuffix('│').strip() for row in text.splitlines())
 assert 'END_SENTINEL' in visible,'F03 long stdout was silently truncated'
def f04(t,w):
 analyze(t,'head -12 input.txt');detail(t,'head');t.click('[ 옵션 선택 ]');t.click('[ 명령 확인 ]')
 t.expect('명령> head -n 12 input.txt');assert '[실행 결과]' not in t.text()
 # An unsupported command cannot silently replace the user's args with defaults.
 analyze(t,'head -Z input.txt');detail(t,'head');t.click('[ 옵션 선택 ]')
 assert '옵션 선택 ─' not in t.text(),'Invalid import should stay outside picker'
 assert '가져올 수 없습니다' in t.text(),'Missing import error'
 t.send('\x1b');t.click('2 구성/실행');t.expect('명령> head -Z input.txt')  # close the description popup first
def f05(t,w):
 analyze(t,'echo old')
 detail(t,'이어 쓰기');t.click('[ 옵션 선택 ]')
 assert '옵션 선택 ─' not in t.text(),'F05 selected search was replaced by a previous same-name command'
 assert '가져올 수 없습니다' in t.text()
 t.click('[ 실행 준비 ]');t.expect('명령> echo 추가한줄 >> memo.txt')
 assert not (w/'memo.txt').exists()
 t.click('[ 실행하기 ]');t.expect('실행할까요?');t.click('[ 취소 ]');assert not (w/'memo.txt').exists()
 # Catalog navigation resets the search-specific command, preserving normal examples.
 key(t,'F2');t.send('\x1bOH');t.send('\r');t.expect('명령어 ls');t.click('[ 실행 준비 ]');t.expect('명령> ls -a')
 analyze(t,'wc -l old.txt');detail(t,'단어 수');t.click('[ 옵션 선택 ]');t.click('[ 명령 확인 ]')
 t.expect('명령> wc -w input.txt')
def f06(t,w):
 analyze(t,'cp input.txt one two three four five six seven eight nine ten eleven twelve thirteen')
 t.click('[ 실행하기 ]');t.expect('실행할까요?');before=t.text();key(t,'NPage');after=t.text()
 assert before!=after,'F06 PageDown does not move confirmation'
 def first(text):return int(re.search(r'(\d+)-\d+ / \d+줄',text)[1])
 assert first(after)>first(before),'F06 confirmation range did not advance'
 key(t,'PPage');assert first(t.text())==first(before)
 t.send('\x1bOF');assert first(t.text())>first(before)
 t.resize(60,15);t.send('yY\r');assert not (w/'one').exists()
 t.resize(80,24);t.click('[ 취소 ]');assert not (w/'one').exists()
def f07(t,w):
 analyze(t,'cat input.txt | wc -l');t.click('[ 수정 ]');t.send('\x15pwd');t.click('3 연결 원리')
 text=t.text();assert 'cat input.txt | wc -l' not in text,'F07 old pipeline still shown beside new input'
 assert '입력이 바뀌었습니다' in text,'F07 missing stale-analysis notice'
 t.send('o');assert 'cat input.txt | wc -l' not in t.text()
 t.click('[ 결과 ]');t.send('\r');t.click('3 연결 원리');t.expect('│ pwd │')
def f11(t,w):
 t.send('복사\r');t.click('검색어>');t.send('\x15')
 t.expect('예: 줄 수')
 assert '검색 결과: 복사' not in t.text(),'F11 empty search kept old results'
 assert 'cp -v' not in t.text()
 t.send('ls\r');t.click('[ 설명 보기 ]');t.expect('명령어 ls')
def f12(t,w):
 detail(t,'pwd');key(t,'F3');assert '옵션 선택 ─' not in t.text(),'F12 pwd opened empty options'
 t.click('[ 실행 준비 ]');t.expect('명령> pwd')
def f13(t,w):
 t.click('2 구성/실행');t.send('a'*257);t.expect('최대 256바이트')
 t.send('\x15'+'가'*86);t.expect('최대 256바이트')
 t.send('\x15pwd\r');t.click('[ 실행하기 ]');t.expect('실행을 마쳤습니다')

cases={f.__name__:f for f in (f03,f04,f05,f06,f07,f11,f12,f13)}
failed=0
for name in sys.argv[1:] or cases:
 with tempfile.TemporaryDirectory(prefix='esr-regression-') as work:
  w=pathlib.Path(work);(w/'input.txt').write_text('a\nb\nc\n');t=Terminal(work,80 if name=='f06' else 100,24 if name=='f06' else 30)
  try:
   cases[name](t,w);t.send('\x03');t.confirm_exit();print('PASS',name,flush=True)
  except AssertionError as err:
   failed+=1;print('FAIL',name,str(err).splitlines()[0],flush=True)
   (OUT/(name+'-failed.txt')).write_text(t.text())
  finally:t.close()
print('UI hardening:',len(sys.argv[1:] or cases)-failed,'PASS',failed,'FAIL',flush=True)
sys.exit(1 if failed else 0)

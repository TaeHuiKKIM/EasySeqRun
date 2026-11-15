import sys,pathlib,tempfile,json
sys.path.insert(0,'/tmp/esr-recheck-53f175d/tests')
from mouse_check import Terminal
out=pathlib.Path('/tmp/esr-recheck-53f175d/tests/out/recheck-2026-11-15')
with tempfile.TemporaryDirectory(prefix='esr-merged-flow-') as work:
 pathlib.Path(work,'input.txt').write_text('a\nb\n')
 t=Terminal(work)
 try:
  t.click('3 구성/실행');t.send('cat input.txt | wc -l\r');t.click('[ 실행하기 ]');t.expect('종료 코드 0 (성공)')
  t.click('4 연결 원리');t.send('o');t.expect('연결 원리   명령:')
  (out/'merged-flow-detail.txt').write_text(t.text())
  (out/'merged-flow-detail.ansi').write_text(t.tmux('capture-pane','-p','-e','-t',t.name))
  pages=[];prev=''
  for _ in range(20):
   s=t.text()
   if s==prev:break
   pages.append(s);prev=s;t.tmux('send-keys','-t',t.name,'NPage');t.drain()
  alltext='\n'.join(pages)
  assert '[핵심 실행 순서]' in alltext
  for internal in ['결과 수집 통로','오류 통로','exec 보고 통로','runner.c']:assert internal not in alltext,internal
  t.send('o');t.expect('데이터는 어디로 이동할까요?')
  t.send('d');t.expect('연결 원리   명령:')
  t.send('d');t.expect('데이터는 어디로 이동할까요?')
  print('PASS merged flow detail: simplified content, hidden internal channels, o/d toggles')
  (out/'merged-flow-all.txt').write_text(alltext)
  t.send('\x03');t.wait_exit()
 finally:t.close()

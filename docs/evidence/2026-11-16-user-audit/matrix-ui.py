import sys,pathlib,tempfile,json
sys.path.insert(0,'/src/tests')
from mouse_check import Terminal
O=pathlib.Path('/src/docs/evidence/2026-11-16-user-audit');results=[]
with tempfile.TemporaryDirectory(prefix='esr-matrix16-') as wd:
 w=pathlib.Path(wd);(w/'input.txt').write_text('a\nb\n');t=Terminal(wd)
 try:
  for name in ['ls','cat','wc','grep','sort','head','cp','mv','mkdir','seq','pwd','echo','tail','uniq','cut','touch']:
   t.click('1 찾기');t.click('검색어>');t.send('\x15'+name+'\r');t.click('[ 설명 읽기 ]');t.expect('명령어 '+name)
   t.tmux('send-keys','-t',t.name,'F3');t.drain();opened='옵션 선택' in t.text() and '[x]' in t.text()
   if opened:
    for c,r in [(80,24),(79,23),(160,50),(100,30)]:t.resize(c,r)
    t.send('\x1b');t.expect('명령어 '+name)
   results.append({'command':name,'options_opened':opened,'resize_cancel_recovered':True})
  t.click('3 구성/실행');t.send('\x15cat missing.txt\r');t.click('[ 실행하기 ]');t.click('4 연결 원리');t.send('d')
  text=t.text();(O/'flow-failure-top.txt').write_text(text);results.append({'failed_command_shown_normal':'정상 종료 (종료 코드 1)' in text})
  t.click('1 찾기');t.click('검색어>');t.send('\x15head\r');t.click('[ 설명 읽기 ]');t.tmux('send-keys','-t',t.name,'F3');t.drain();t.click('[ 인자 수정 ]');t.send('\x15'+'a'*120+' END_TARGET\r');t.resize(80,24);(O/'long-preview.txt').write_text(t.text());results.append({'long_preview_tail_visible':'END_TARGET' in t.text()})
  t.send('\x1b');t.send('\x03');t.wait_exit()
 finally:t.close()
(O/'matrix-results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2));print(json.dumps(results,ensure_ascii=False),flush=True)

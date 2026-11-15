import sys,pathlib,tempfile,shutil,re,json
sys.path.insert(0,'/src/tests')
from mouse_check import Terminal
root=pathlib.Path('/src');out=root/'tests/out/audit-2026-11-14';res=[]
with tempfile.TemporaryDirectory(prefix='esr-allcmd-') as work:
 for f in (root/'sample').iterdir():
  if f.is_file():shutil.copyfile(f,pathlib.Path(work)/f.name)
 t=Terminal(work)
 try:
  names=re.findall(r'^\[command (.+)\]$',(root/'data/commands.txt').read_text(),re.M)
  for i,name in enumerate(names):
   t.tmux('send-keys','-t',t.name,'F2');t.drain();t.send('\x1bOH')
   if i:t.tmux('send-keys','-t',t.name,*(['Down']*i));t.drain()
   t.send('\r');t.expect('명령어 '+name)
   (out/(name+'-detail.txt')).write_text(t.text())
   hasopts='옵션 선택' in t.text()
   if hasopts:
    t.click('[ 옵션 선택 ]');t.expect('옵션 선택');t.click('[ 취소 ]');t.expect('명령어 '+name)
   t.click('[ 이 명령 사용 ]');t.expect('명령> '+name)
   assert '[실행 결과]' not in t.text()
   res.append({'command':name,'options_dialog':hasopts,'analyzed_without_execution':True})
  t.click('[ 수정 ]');t.send('\x15'+'a'*257)
  (out/'ascii-limit.txt').write_text(t.text());ascii_warn='최대 256바이트' in t.text()
  t.send('\x15'+'가'*86)
  (out/'hangul-limit.txt').write_text(t.text());hangul_warn='최대 256바이트' in t.text()
  res.append({'limit_ascii_warning':ascii_warn,'limit_hangul_warning':hangul_warn})
  t.send('\x03');t.wait_exit()
 finally:t.close()
(out/'all-command-results.json').write_text(json.dumps(res,ensure_ascii=False,indent=2));print(json.dumps(res,ensure_ascii=False))

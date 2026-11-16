import tempfile,pathlib,subprocess,json,os
r=[]
with tempfile.TemporaryDirectory(prefix='esr-permission16-') as wd:
 w=pathlib.Path(wd);(w/'secret.txt').write_text('fixture');(w/'secret.txt').chmod(0);(w/'locked').mkdir();(w/'locked').chmod(0o500)
 try:
  for c in ['cat secret.txt','echo hi > locked/out','cp secret.txt copy.txt','cat < secret.txt']:
   a=subprocess.run(['/src/esr','--run',c,'--yes','-t','1'],cwd=wd,capture_output=True,text=True,timeout=4)
   r.append({'command':c,'rc':a.returncode,'permission_error_visible':'Permission denied' in a.stdout,'process_reaped':'회수하지 않은 자식: 없음' in a.stdout})
 finally:(w/'secret.txt').chmod(0o600);(w/'locked').chmod(0o700)
print(json.dumps({'uid':os.getuid(),'results':r},ensure_ascii=False,indent=2))

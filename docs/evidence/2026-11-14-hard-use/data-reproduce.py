import pathlib,tempfile,subprocess,os,time,json,shlex
ROOT=pathlib.Path('/src');env=dict(os.environ,LC_ALL='C.UTF-8',TERM='xterm-256color');out=[]
with tempfile.TemporaryDirectory(prefix='esr-data-audit-') as td:
 w=pathlib.Path(td);data=w/'data';data.mkdir();(data/'allow.txt').write_bytes((ROOT/'data/allow.txt').read_bytes())
 base=(ROOT/'data/commands.txt').read_text()
 for name,text in [('empty',''),('keywordonly','[keyword test]\nalias = x\n'),('invalidutf','\udcff'),('duplicate-command',base+'\n[command ls]\nsummary = x\nusage = ls\n'),('bad-value',base.replace('reads_stdin = yes','reads_stdin = maybe',1))]:
  (data/'commands.txt').write_bytes(text.encode('utf-8','surrogateescape'))
  r=subprocess.run([str(ROOT/'esr'),'-d',str(data),'--check'],capture_output=True,text=True,env=env)
  out.append({'case':name,'returncode':r.returncode,'message':r.stdout+r.stderr})
 (data/'commands.txt').write_text('')
 name='esr_empty_audit_'+str(os.getpid())
 cmd=f"cd {shlex.quote(td)} && export LC_ALL=C.UTF-8 TERM=xterm-256color XDG_CONFIG_HOME={shlex.quote(td)}/config; /src/esr -d {shlex.quote(str(data))}; echo $? > exit; sleep 10"
 try:
  subprocess.run(['tmux','new-session','-d','-s',name,'-x','100','-y','30',cmd],check=True)
  time.sleep(1)
  status=(w/'exit').read_text() if (w/'exit').exists() else 'running'
  capture=subprocess.check_output(['tmux','capture-pane','-p','-t',name],text=True)
  if status=='running':
   subprocess.run(['tmux','send-keys','-t',name,'-l','\x1b2n'],check=True);time.sleep(.5)
   status=(w/'exit').read_text() if (w/'exit').exists() else 'running'
   capture=subprocess.check_output(['tmux','capture-pane','-p','-t',name],text=True)
  out.append({'case':'empty-data-tui','exit':status,'capture':capture})
 finally:subprocess.run(['tmux','kill-session','-t',name],capture_output=True)
print(json.dumps(out,ensure_ascii=False,indent=2))

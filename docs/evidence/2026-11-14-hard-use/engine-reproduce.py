# Reconstructed from the exact Python source previously executed via stdin.
# Saved after the run; this file itself has not been rerun.
import os, pathlib, subprocess, tempfile, time, signal, resource, json
resource.setrlimit(resource.RLIMIT_CORE, (0,0))
root='/src'
log=[]
def record(s):
 print(s, flush=True); log.append(s)
def run(args,cwd,limit=5,env=None):
 started=time.monotonic()
 p=subprocess.Popen([root+'/esr',*args],cwd=cwd,env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True,start_new_session=True)
 expired=False
 try: out,err=p.communicate(timeout=limit)
 except subprocess.TimeoutExpired:
  expired=True; os.killpg(p.pid,signal.SIGKILL);out,err=p.communicate(timeout=2)
 finally:
  try: os.killpg(p.pid,signal.SIGKILL)
  except ProcessLookupError: pass
 record(json.dumps({'args':args,'elapsed':round(time.monotonic()-started,3),'rc':p.returncode,'external_timeout':expired,'stdout':out,'stderr':err},ensure_ascii=False))
 return out
with tempfile.TemporaryDirectory(prefix='audit-engine-') as work:
 record('scratch='+work)
 pathlib.Path(work,'input.txt').write_text('original\n')
 os.mkfifo(work+'/fifo')
 run(['-t','1','--run','cat < fifo'],work,2.5)
 run(['--explain','< input.txt'],work)
 run(['--run','< input.txt'],work)
 pathlib.Path(work,'target.txt').write_text('PRESERVE_ME\n')
 run(['--yes','--run','> target.txt'],work)
 record('redirect_only_target_bytes='+str(pathlib.Path(work,'target.txt').stat().st_size))
 for args in [['-t','1junk','--check'],['--repeat','2junk','--check'],['-t','1.9','--check']]: run(args,work)
 helper=pathlib.Path(work,'audit_close.c')
 helper.write_text('#include <unistd.h>\nint main(void){close(1);close(2);sleep(3);return 0;}\n')
 subprocess.run(['gcc',str(helper),'-o',work+'/audit_close'],check=True,capture_output=True)
 allow=pathlib.Path(work,'allow.txt');allow.write_text('audit_close safe\n')
 env=dict(os.environ,PATH=work+':'+os.environ['PATH'])
 run(['-a',str(allow),'-t','1','--run','audit_close'],work,5,env)
pathlib.Path('/tmp/audit-engine.log').write_text('\n'.join(log)+'\n')

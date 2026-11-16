import pathlib,tempfile,subprocess,os,json
os.environ['LC_ALL']='C.UTF-8'
results=[]
with tempfile.TemporaryDirectory(prefix='esr-strict-') as wd:
 pathlib.Path(wd,'input').write_text('alpha\n')
 for cmd,flags,expected,diagnostic in [
 ('cat missing',[],0,False),('cat missing',['--strict'],1,True),
 ('grep zzz input',['--strict'],1,False),('cat missing | wc -l',['--strict'],1,True),
 ('echo hi',['--strict'],0,False),('cat /dev/null > /dev/null',['--yes','--strict'],0,False),
 ('seq 1 999999999 | wc -l',['--strict','-t','1'],124,True),
 ('cat input |',['--strict'],2,True),('echo hi > out',['--yes','--strict','--repeat','3'],0,False)]:
  r=subprocess.run(['/src/esr','--run',cmd,'--raw',*flags],cwd=wd,capture_output=True,text=True,timeout=6)
  assert r.returncode==expected,(cmd,r.returncode,r.stderr)
  if diagnostic:assert r.stderr,(cmd,'missing diagnostic')
  results.append({'command':cmd,'flags':flags,'rc':r.returncode,'stderr_present':bool(r.stderr)})
print(json.dumps(results,ensure_ascii=False,indent=2))

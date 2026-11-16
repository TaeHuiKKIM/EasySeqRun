import pathlib,tempfile,subprocess,json,os
O=pathlib.Path('/src/docs/evidence/2026-11-16-user-audit');r=[]
with tempfile.TemporaryDirectory(prefix='esr-cli16-') as wd:
 w=pathlib.Path(wd);(w/'input.txt').write_text('apple\nbanana\ncarrot\n');(w/'scores.txt').write_text('kim,90\nlee,80\n');(w/'dir').mkdir();(w/'link').symlink_to(w/'input.txt');os.link(w/'input.txt',w/'hard');(w/'empty').write_text('')
 cases=['',' ','|','> out','cat input.txt |','| wc','cat input.txt | wc | wc','cat input.txt && pwd','cat input.txt; pwd','cat "input.txt"','cat missing.txt','cat dir','cat link','cat input.txt > input.txt','cat input.txt >> input.txt','cat input.txt > hard','echo hi > link','echo hi > dir','echo hi > missing/out','cat < missing > out','cat < dir','echo input.txt > input.txt','echo hi > /dev/null','cat -n input.txt','head -n -1 input.txt','head -n-1 input.txt','head -n 0 input.txt','head -c 2 input.txt','head -n abc input.txt','head -n','tail -n +2 input.txt','tail -n+2 input.txt','cut -d , -f 1 scores.txt','cut -d, -f1 scores.txt','cut -f 1 -f 2 scores.txt','grep zzz input.txt','grep -n apple input.txt','uniq input.txt out','seq -1 2','seq 1 -1 -2','cp missing.txt out','cp input.txt input.txt','mv missing.txt out','mkdir dir','mkdir -p dir','touch -c missing','ls missing','wc empty','cat /dev/null','echo hi | wc -c']
 for i,c in enumerate(cases):
  cp=subprocess.run(['/src/esr','--run',c,'--yes','-t','1'],cwd=w,capture_output=True,text=True,timeout=4)
  (O/f'cli-{i:02}.txt').write_text(cp.stdout+cp.stderr)
  r.append({'command':c,'rc':cp.returncode,'allowed':'실행 판정: 가능' in cp.stdout or '실행 가능' in cp.stdout,'log':f'cli-{i:02}.txt'})
 for c in ['cat missing.txt','head -n abc input.txt','grep zzz input.txt']:
  cp=subprocess.run(['/src/esr','--run',c,'--raw','-t','1'],cwd=w,capture_output=True,text=True,timeout=4);r.append({'raw':c,'rc':cp.returncode,'stdout':cp.stdout,'stderr':cp.stderr})
(O/'cli-results.json').write_text(json.dumps(r,ensure_ascii=False,indent=2));print('CLI scenarios',len(r),flush=True)

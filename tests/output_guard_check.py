#!/usr/bin/env python3
import pathlib,tempfile,subprocess,os
ROOT=pathlib.Path(__file__).resolve().parents[1]
code=r"""
#include "parser.h"
#include "runner.h"
#include <assert.h>
#include <locale.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){
 assert(argc==3);assert(setlocale(LC_ALL,"C.UTF-8")); static CommandDB db;AllowList al; static Analysis a;char err[512];
 assert(!cmddb_load(&db,argv[1],err,sizeof err));assert(!policy_load(&al,argv[2],err,sizeof err));
 for(int mode=0;mode<5;mode++){
  unlink("out");FILE *f=fopen("input","w");fputs("keep\n",f);fclose(f);
  if(mode!=1){f=fopen("out","w");fputs("old\n",f);fclose(f);}
  analyze_command(&db,&al,"cat < input > out",&a);assert(a.can_run);
  unlink("out");
  if(mode==0)assert(!link("input","out"));
  if(mode==1||mode==2){f=fopen("replacement","w");fputs("replacement\n",f);fclose(f);assert(!rename("replacement","out"));}
  if(mode==3)assert(!symlink("input","out"));
  if(mode==4)assert(!mkfifo("out",0600));
  printf("CHECK mode %d\n",mode);fflush(stdout);RunResult r;assert(!runner_run(&a.plan,1,&r));assert(r.proc[0].exec_check==EXEC_FAILED);assert(r.proc[0].reaped);
  f=fopen("input","r");char b[64];assert(fgets(b,sizeof b,f));fclose(f);assert(!strcmp(b,"keep\n"));
  if(mode==1||mode==2){f=fopen("out","r");assert(fgets(b,sizeof b,f));fclose(f);assert(!strcmp(b,"replacement\n"));}
  runner_free(&r);printf("PASS output replacement mode %d\n",mode);
 }
 cmddb_free(&db);return 0;
}
"""
with tempfile.TemporaryDirectory(prefix='esr-output-guard-') as wd:
 w=pathlib.Path(wd);(w/'check.c').write_text(code)
 subprocess.run(['gcc','-std=c11','-D_DEFAULT_SOURCE','-D_XOPEN_SOURCE=600','-I'+str(ROOT/'src'),str(w/'check.c'),*[str(ROOT/'src'/f) for f in ['cmddb.c','policy.c','parser.c','util.c','runner.c']],'-o',str(w/'check')],check=True)
 subprocess.run([str(w/'check'),str(ROOT/'data/commands.txt'),str(ROOT/'data/allow.txt')],cwd=w,check=True,timeout=15)

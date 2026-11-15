#include "cmddb.h"
#include "builder.h"
#include "parser.h"
#include "policy.h"
#include <assert.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static CommandDB db; static AllowList al; static Analysis a;
static uint32_t rng=20261114;
static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
int main(void){
 setlocale(LC_ALL,"C.UTF-8");char err[256],out[257];
 assert(!cmddb_load(&db,"data/commands.txt",err,sizeof err));assert(!policy_load(&al,"data/allow.txt",err,sizeof err));
 unsigned combos=0,analyzed=0,unsafe=0;
 for(int c=0;c<db.ncmds;c++){
  const CommandInfo *ci=&db.cmds[c];
  for(unsigned mask=0;mask<(1u<<ci->nopts);mask++){
   CommandBuilder b;assert(!builder_init(&b,ci,ci->name));
   for(int i=0;i<ci->nopts;i++)if(mask&(1u<<i)){
    builder_select(&b,i,1);if(ci->opts[i].value_name)strcpy(b.values[i],!strcmp(ci->opts[i].name,"-d")?",":"2");
   }
   assert(!builder_build(&b,out,sizeof out,err,sizeof err));analyze_command(&db,&al,out,&a);combos++;analyzed++;
   if(a.can_run)for(int i=0;i<a.plan.ncmds;i++)assert(a.plan.nwords[i] > 0 && a.plan.words[i][0][0]);
   for(int i=0;i<ci->nopts;i++)builder_select(&b,i,0);
   assert(b.norder==0);assert(!builder_build(&b,out,sizeof out,err,sizeof err));assert(!strcmp(out,ci->name));
  }
 }
 const char *tokens[]={"ls","cat","echo","wc","cp","head","-n","-1","--all","input.txt","bad","|","<",">",">>",";","&&","\"","$HOME","*","한글"," ","","-"};
 unsigned accepted=0;
 for(int t=0;t<50000;t++){
  char in[300]="";unsigned count=rnd()%22;
  for(unsigned w=0;w<count;w++){
   const char *tok=tokens[rnd()%(sizeof tokens/sizeof tokens[0])];
   if(strlen(in)+strlen(tok)+2>=sizeof in)break;
   if(w)strcat(in," ");strcat(in,tok);
  }
  analyze_command(&db,&al,in,&a);analyzed++;
  if(a.can_run){
   accepted++;
   for(int i=0;i<a.plan.ncmds;i++)if(a.plan.nwords[i] == 0||!a.plan.words[i][0][0]){
    unsafe++;if(unsafe<=8)printf("EMPTY_EXEC_PLAN %s\n",in);break;
   }
  }
 }
 printf("AUDIT combos=%u randomized=50000 analyses=%u accepted_random=%u empty_command_violations=%u\n",combos,analyzed,accepted,unsafe);
 cmddb_free(&db);return 0;
}

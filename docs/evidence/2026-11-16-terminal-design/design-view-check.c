#include "view.h"
#include <assert.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static int find(Doc *d,const char *s) {for(int i=0;i<d->n;i++) if(strstr(d->lines[i].text,s))return i;return -1;}
int main(void) {
setlocale(LC_ALL, "C.UTF-8");
CommandDB db={0}; Analysis a={0}; RunResult r={0}; Doc d; doc_init(&d);
r.ncmds=1;r.proc[0].pid=1;r.proc[0].reaped=1;r.proc[0].exited=1;r.proc[0].exec_check=EXEC_OK;
strcpy(a.segs[0].name,"cat");strcpy(a.segs[0].display,"cat missing.txt");
char raw[]="  표준 출력\n  종료 상태 (waitpid로 확인)\n  안내\n(덧붙일 안내 없음)\n[4 연결 원리] 화면에서\n";
r.out.data=raw;r.out.len=r.out.total=strlen(raw);
view_tui_result(&d,&db,&a,&r,"/tmp");assert(find(&d,"실행을 마쳤습니다")>=0);assert(find(&d,"(덧붙일 안내 없음)")>=0);assert(find(&d,"[4 연결 원리] 화면에서")>=0);assert(find(&d,"종료 코드")==-1);
doc_clear(&d);r.proc[0].exit_code=1;char err[]="cat: missing.txt: No such file or directory\n";r.proc[0].err.data=err;r.proc[0].err.len=r.proc[0].err.total=strlen(err);view_tui_result(&d,&db,&a,&r,"/tmp");assert(find(&d,"찾을 수 없습니다")<find(&d,"표준 출력"));assert(find(&d,"cat: missing.txt:")>=0);
doc_clear(&d);memset(&r.proc[0].err,0,sizeof(Capture));strcpy(a.segs[0].name,"grep");view_tui_result(&d,&db,&a,&r,"/tmp");assert(find(&d,"일치하는 줄이 없습니다")>=0);assert(find(&d,"실패했습니다")==-1);
doc_clear(&d);r.timed_out=1;view_tui_result(&d,&db,&a,&r,"/tmp");assert(find(&d,"시간 초과")>=0);
doc_clear(&d);r.setup_failed=1;strcpy(r.setup_error,"test setup");view_tui_result(&d,&db,&a,&r,"/tmp");assert(find(&d,"실행 준비 오류: test setup")>=0);
doc_free(&d);puts("view harness PASS: raw heading literals, error order, stderr, grep, timeout, setup");return 0;
}

#include "cmddb.h"
#include "builder.h"
#include <assert.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    assert(argc == 2);
    assert(setlocale(LC_ALL, "C.UTF-8"));
    static CommandDB db;
    SearchOutput so;
    char err[256], out[MAX_INPUT_BYTES + 1];
    assert(cmddb_load(&db, argv[1], err, sizeof err) == 0);
    assert(cmddb_search(&db, "복", &so) && so.nmatch >= 2);
    assert(strncmp(so.matches[0].cmdline, "cp", 2) == 0);
    assert(cmddb_search(&db, "wc", &so) && !strcmp(so.matches[0].cmdline, "wc"));
    assert(cmddb_search(&db, "줄 수", &so) && !strcmp(so.matches[0].cmdline, "wc -l input.txt"));
    puts("PASS partial Korean search and exact-match ordering");
    assert(cmddb_search(&db, "붙", &so));
    assert(cmddb_search(&db, "수", &so));
    for (int i=0; i<so.nmatch; i++) for(int j=0;j<i;j++) assert(strcmp(so.matches[i].cmdline,so.matches[j].cmdline));
    assert(!cmddb_search(&db, "", &so));
    assert(!cmddb_search(&db, "고양이", &so));
    assert(!cmddb_search(&db, "파일을 복사하고 싶어요", &so));
    puts("PASS aliases, duplicate suppression, empty and unknown queries");
    CommandBuilder b;
    const CommandInfo *ls = cmddb_find_command(&db,"ls");
    assert(builder_init(&b,ls,"ls -ial 경로") == 0);
    assert(builder_build(&b,out,sizeof out,err,sizeof err) == 0);
    assert(strstr(out,"-a") && strstr(out,"-i") && strstr(out,"-l") && strstr(out,"경로"));
    assert(builder_init(&b,ls,"ls -Z") < 0);
    puts("PASS short clusters, UTF-8 operands, unknown option rejection");
    const CommandInfo *head=cmddb_find_command(&db,"head");
    assert(builder_init(&b,head,"head -n2 input.txt") == 0);
    assert(builder_build(&b,out,sizeof out,err,sizeof err) == 0 && !strcmp(out,"head -n 2 input.txt"));
    b.values[0][0]=0;
    assert(builder_build(&b,out,sizeof out,err,sizeof err) < 0);
    strcpy(b.values[0],"2 3");
    assert(builder_build(&b,out,sizeof out,err,sizeof err) < 0);
    puts("PASS attached values and missing/multiword value rejection");
    const char *bad[]={"input.txt | wc -l","a > b","a; echo bad","$HOME","*.txt","a\nb","a\\b"};
    for(size_t i=0;i<sizeof bad/sizeof bad[0];i++){
        assert(builder_init(&b,ls,"ls") == 0);
        strcpy(b.args,bad[i]);
        assert(builder_build(&b,out,sizeof out,err,sizeof err) < 0);
    }
    puts("PASS builder cannot introduce pipes/redirections/control characters");
    assert(builder_init(&b,ls,"ls") == 0);
    memset(b.args,'a',253);b.args[253]=0;
    assert(builder_build(&b,out,sizeof out,err,sizeof err) == 0 && strlen(out)==256);
    b.args[253]='a';b.args[254]=0;
    assert(builder_build(&b,out,sizeof out,err,sizeof err) < 0);
    strcpy(b.args,"a a a a a a a a a a a a a a a a");
    assert(builder_build(&b,out,sizeof out,err,sizeof err) < 0);
    puts("PASS byte and word count limits without truncating commands");
    assert(builder_init(&b,cmddb_find_command(&db,"cut"),"cut -d , -f 1 scores.txt") == 0);
    assert(builder_build(&b,out,sizeof out,err,sizeof err) == 0 && !strcmp(out,"cut -d , -f 1 scores.txt"));
    puts("PASS multiple value options preserve argument order");
    assert(builder_init(&b,cmddb_find_command(&db,"echo"),"echo hello -n") == 0);
    assert(builder_build(&b,out,sizeof out,err,sizeof err) == 0 && !strcmp(out,"echo hello -n"));
    assert(builder_init(&b,head,"head -c 3 -n 2 input.txt") == 0);
    assert(builder_build(&b,out,sizeof out,err,sizeof err) == 0 && !strcmp(out,"head -c 3 -n 2 input.txt"));
    puts("PASS option ordering and echo suffix operands retain their meaning");
    cmddb_free(&db);
    return 0;
}

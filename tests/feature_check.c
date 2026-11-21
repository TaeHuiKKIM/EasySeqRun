#include "cmddb.h"
#include "builder.h"
#include "pins.h"
#include <assert.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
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
    SearchSuggestion hints[MAX_SEARCH_SUGGESTIONS];
    assert(cmddb_suggest(&db, "\u3142", hints) == MAX_SEARCH_SUGGESTIONS);
    assert(!strcmp(hints[0].query, "\ubcf5\uc0ac"));
    assert(!strcmp(db.cmds[hints[0].cmd_index].name, "cp"));
    assert(cmddb_search(&db, hints[0].query, &so) &&
           !strcmp(so.matches[0].cmdline, "cp -v fruits.txt backup.txt"));
    assert(cmddb_suggest(&db, "\u1107\u1109", hints) > 0);
    assert(!strcmp(hints[0].query, "\ubcf5\uc0ac"));
    assert(cmddb_suggest(&db, "\u3148 \u3145", hints) > 0);
    assert(!strcmp(hints[0].query, "\uc904 \uc218"));
    assert(cmddb_suggest(&db, "\ubd99", hints) > 0);
    assert(!strcmp(hints[0].query, "\ub0b4\uc6a9 \ubcf4\uae30"));
    assert(cmddb_suggest(&db, "WC", hints) > 0 && !strcmp(hints[0].query, "wc"));
    /* A data file can define a keyword with the same normalized text as
     * a command. It should still occupy just one of the three slots. */
    assert(db.nkws < MAX_KEYWORDS);
    db.kws[db.nkws] = db.kws[0];
    db.kws[db.nkws++].word = "W C";
    assert(cmddb_suggest(&db, "wc", hints) == 1);
    db.nkws--;
    assert(!cmddb_suggest(&db, " ", hints));
    assert(!cmddb_suggest(&db, "\u314f", hints)); /* vowel, not an initial */
    assert(!cmddb_suggest(&db, "\xff", hints));  /* malformed UTF-8 */
    assert(!cmddb_suggest(&db, "xyzzynotfound", hints));
    puts("PASS live suggestions: three results, source examples, jamo and aliases");
    char config[] = "/tmp/esr-pins-test.XXXXXX";
    assert(mkdtemp(config));
    CommandPins pins, reloaded;
    assert(pins_load(&pins, &db, config) == 0 && pins.count == 0);
    int pin_wc = cmddb_command_index(&db, "wc");
    int pin_ls = cmddb_command_index(&db, "ls");
    int pin_cat = cmddb_command_index(&db, "cat");
    int pin_cp = cmddb_command_index(&db, "cp");
    assert(pins_toggle(&pins, &db, config, pin_wc) == 0);
    /* A second window may start with a stale, empty view of the file. */
    reloaded = (CommandPins){0};
    assert(pins_toggle(&reloaded, &db, config, pin_ls) == 0);
    assert(pins_toggle(&pins, &db, config, pin_cat) == 0);
    assert(pins.count == 3 && pins.command[0] == pin_wc &&
           pins.command[1] == pin_ls && pins.command[2] == pin_cat);
    int replaced = -1;
    assert(pins_toggle_with_replacement(&reloaded, &db, config, pin_cp, &replaced) == 0);
    assert(replaced == pin_wc);
    pins = reloaded;
    assert(pins.count == 3 && pins.command[0] == pin_ls &&
           pins.command[1] == pin_cat && pins.command[2] == pin_cp);
    assert(pins_toggle(&pins, &db, config, pin_cp) == 0);
    assert(pins_load(&reloaded, &db, config) == 0 && reloaded.count == 2 &&
           reloaded.command[0] == pin_ls && reloaded.command[1] == pin_cat);
    char setting[128];
    snprintf(setting, sizeof setting, "%s/pinned-commands", config);
    FILE *pinfile = fopen(setting, "r");
    assert(pinfile);
    char contents[64];
    size_t bytes = fread(contents, 1, sizeof contents - 1, pinfile);
    contents[bytes] = '\0';
    assert(fclose(pinfile) == 0 && !strcmp(contents, "ls\ncat\n"));
    assert(unlink(setting) == 0);
    snprintf(setting, sizeof setting, "%s/.pinned-commands.lock", config);
    assert(unlink(setting) == 0 && rmdir(config) == 0);
    assert(pins_toggle(&pins, &db, config, pin_wc) == -1 && pins.count == 2);
    puts("PASS pins survive restart, save only names and preserve concurrent updates");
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

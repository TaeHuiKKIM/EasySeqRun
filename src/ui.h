/*
 * ui.h - ncursesw 화면 (찾기 / 설명 / 구성,실행 / 연결 원리)
 */
#ifndef ESR_UI_H
#define ESR_UI_H

#include "cmddb.h"
#include "policy.h"

/* 화면을 띄우고 사용자가 끝낼 때까지 돌아오지 않는다. 종료 코드를 돌려준다. */
int ui_main(const CommandDB *db, const AllowList *al, int timeout_sec);

#endif

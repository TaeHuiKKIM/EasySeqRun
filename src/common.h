/*
 * common.h - 여러 모듈이 함께 쓰는 상수(제한 값)
 *
 * 매직 넘버를 코드 곳곳에 흩어 두지 않으려고 이곳에 모았다.
 * 값을 바꾸면 README의 "제한" 표도 함께 고친다.
 */
#ifndef ESR_COMMON_H
#define ESR_COMMON_H

#define ESR_VERSION "0.2 초안"

/* ---- 입력 제한 ---- */
#define MAX_INPUT_BYTES    256  /* 명령 한 줄의 최대 길이 (UTF-8 바이트) */
#define MAX_WORD_BYTES     (MAX_INPUT_BYTES + 1)
#define MAX_TOKENS         64   /* 한 줄을 나눈 조각(단어, 기호)의 최대 개수 */
#define MAX_WORDS_PER_CMD  16   /* 명령 하나의 단어 수 (명령어 이름 포함) */
#define MAX_PIPELINE_CMDS  2    /* 실행할 수 있는 명령 수 = 파이프 1개 */
#define MAX_SEGMENTS       8    /* 설명용으로 나눌 수 있는 명령 구간 수 */

/* ---- 실행 제한 ---- */
#define DEFAULT_TIMEOUT_SEC 10           /* 실행 시간 제한 (-t 로 변경) */
#define STDOUT_KEEP_MAX    (256 * 1024)  /* 표준 출력 중 메모리에 보관할 최대 바이트 */
#define STDERR_KEEP_MAX    (64 * 1024)   /* 명령별 표준 오류 보관 최대 바이트 */
#define READ_CHUNK         4096          /* read() 한 번에 읽을 크기 */
#define MAX_DISPLAY_LINES  2000          /* 화면에 보여 줄 출력 줄 수 상한 */

/* ---- 화면 ---- */
#define MIN_COLS 80
#define MIN_ROWS 24

#endif

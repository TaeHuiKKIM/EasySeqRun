/*
 * util.h - 메모리, 파일 읽기, UTF-8 문자열 도우미
 */
#ifndef ESR_UTIL_H
#define ESR_UTIL_H

#include <stddef.h>

/* 메모리를 얻지 못하면 메시지를 출력하고 종료한다.
 * 종료 전에 화면(ncurses)을 정리할 수 있도록 정리 함수를 등록할 수 있다. */
void  util_set_fatal_cleanup(void (*fn)(void));
void  fatal(const char *msg);
void *xmalloc(size_t n);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);

/* 파일 전체를 open/read/close로 읽어 '\0'으로 끝나는 버퍼를 돌려준다.
 * 성공 0, 실패 -1 (err에 이유). 버퍼는 호출한 쪽이 free 한다. */
int read_whole_file(const char *path, char **out, size_t *out_len,
                    char *err, size_t errlen);

/* 앞뒤 공백을 잘라 낸 문자열의 시작을 돌려준다 (원본을 고친다). */
char *trim_in_place(char *s);

/* 안전한 문자열 복사 (항상 '\0'으로 끝냄) */
void copy_str(char *dst, size_t dstsize, const char *src);

/* len 바이트가 올바른 UTF-8이면 1 */
int utf8_is_valid(const char *s, size_t len);

/* UTF-8 문자열이 터미널에서 차지하는 칸 수 (한글 1자 = 2칸).
 * 출력할 수 없는 글자는 1칸으로 센다. */
int display_width(const char *s);

/* 경로의 현재 상태를 짧은 한국어로 적는다. 예: "있음 (파일)", "없음" */
void describe_path_state(const char *path, char *buf, size_t bufsize);

/* 단조 증가 시계(밀리초). 시간 제한 계산에 쓴다. */
long long now_ms(void);

/* 이 프로세스가 지금 열고 있는 fd 개수 (/proc/self/fd 기준).
 * 실패하면 -1. 테스트에서 fd 누수를 확인하는 데 쓴다. */
int count_open_fds(void);

#endif

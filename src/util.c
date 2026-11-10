/*
 * util.c - 메모리, 파일 읽기, UTF-8 문자열 도우미
 */
#include "util.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

static void (*g_fatal_cleanup)(void) = NULL;

void util_set_fatal_cleanup(void (*fn)(void)) { g_fatal_cleanup = fn; }

void fatal(const char *msg)
{
    if (g_fatal_cleanup)
        g_fatal_cleanup();
    fprintf(stderr, "esr: 치명적 오류: %s\n", msg);
    exit(1);
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p)
        fatal("메모리를 할당하지 못했습니다");
    return p;
}

void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q)
        fatal("메모리를 할당하지 못했습니다");
    return q;
}

char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

int read_whole_file(const char *path, char **out, size_t *out_len,
                    char *err, size_t errlen)
{
    /* 기획안대로 표준 입출력 라이브러리(fopen) 대신 시스템 콜
     * open/read/close를 직접 사용한다. */
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        snprintf(err, errlen, "%s 열기 실패: %s", path, strerror(errno));
        return -1;
    }

    size_t cap = 4096, len = 0;
    char *buf = xmalloc(cap);
    for (;;) {
        if (len + 1 >= cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
        ssize_t n = read(fd, buf + len, cap - len - 1);
        if (n < 0) {
            if (errno == EINTR)
                continue; /* 시그널 때문에 중단되었으면 다시 읽는다 */
            snprintf(err, errlen, "%s 읽기 실패: %s", path, strerror(errno));
            free(buf);
            close(fd);
            return -1;
        }
        if (n == 0)
            break; /* 파일 끝 */
        len += (size_t)n;
    }
    close(fd);
    buf[len] = '\0';
    *out = buf;
    if (out_len)
        *out_len = len;
    return 0;
}

char *trim_in_place(char *s)
{
    while (*s && isspace((unsigned char)*s))
        s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
    return s;
}

void copy_str(char *dst, size_t dstsize, const char *src)
{
    if (dstsize == 0)
        return;
    snprintf(dst, dstsize, "%s", src);
}

int utf8_is_valid(const char *s, size_t len)
{
    mbstate_t st;
    memset(&st, 0, sizeof st);
    size_t i = 0;
    while (i < len) {
        wchar_t wc;
        size_t r = mbrtowc(&wc, s + i, len - i, &st);
        if (r == (size_t)-1 || r == (size_t)-2)
            return 0;
        if (r == 0)
            r = 1; /* 중간의 '\0' */
        i += r;
    }
    return 1;
}

int display_width(const char *s)
{
    mbstate_t st;
    memset(&st, 0, sizeof st);
    size_t len = strlen(s), i = 0;
    int width = 0;
    while (i < len) {
        wchar_t wc;
        size_t r = mbrtowc(&wc, s + i, len - i, &st);
        if (r == (size_t)-1 || r == (size_t)-2) {
            memset(&st, 0, sizeof st);
            width += 1;
            i += 1;
            continue;
        }
        int w = wcwidth(wc);
        width += (w < 0) ? 1 : w;
        i += r;
    }
    return width;
}

void describe_path_state(const char *path, char *buf, size_t bufsize)
{
    struct stat sb;
    if (lstat(path, &sb) != 0) {
        if (errno == ENOENT)
            snprintf(buf, bufsize, "없음");
        else
            snprintf(buf, bufsize, "확인 불가 (%s)", strerror(errno));
        return;
    }
    if (S_ISDIR(sb.st_mode))
        snprintf(buf, bufsize, "있음 (디렉터리)");
    else if (S_ISREG(sb.st_mode))
        snprintf(buf, bufsize, "있음 (파일, %lld바이트)", (long long)sb.st_size);
    else if (S_ISLNK(sb.st_mode))
        snprintf(buf, bufsize, "있음 (심볼릭 링크)");
    else
        snprintf(buf, bufsize, "있음 (특수 파일)");
}

long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int count_open_fds(void)
{
    DIR *d = opendir("/proc/self/fd");
    if (!d)
        return -1;
    int count = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        count++;
    }
    closedir(d);
    return count - 1; /* opendir 자신이 연 fd 하나는 빼고 센다 */
}

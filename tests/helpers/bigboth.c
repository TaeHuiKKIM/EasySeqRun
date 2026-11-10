/*
 * bigboth.c - 테스트 도우미: 표준 오류에 먼저 200000바이트를 쓰고,
 * 그다음 표준 출력에 200000바이트를 쓴다.
 *
 * 부모가 표준 출력만 먼저 끝까지 읽는 방식이면, 표준 오류 파이프(보통 64KiB)가
 * 가득 차서 이 프로그램이 쓰기에서 멈추고 부모도 기다리기만 하는 교착 상태가 된다.
 * ESR이 poll로 두 통로를 함께 비워 이 상황을 피하는지 확인한다.
 */
#include <string.h>
#include <unistd.h>

#define TOTAL 200000
#define LINE 100

static int write_all(int fd, char fill)
{
    char line[LINE];
    memset(line, fill, sizeof line);
    line[LINE - 1] = '\n';
    for (int done = 0; done < TOTAL; done += LINE) {
        const char *p = line;
        size_t left = sizeof line;
        while (left > 0) {
            ssize_t n = write(fd, p, left);
            if (n < 0)
                return 1;
            p += n;
            left -= (size_t)n;
        }
    }
    return 0;
}

int main(void)
{
    if (write_all(STDERR_FILENO, 'E'))
        return 1;
    if (write_all(STDOUT_FILENO, 'O'))
        return 1;
    return 0;
}

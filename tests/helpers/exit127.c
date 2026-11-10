/*
 * exit127.c - 테스트 도우미: 아무것도 하지 않고 종료 코드 127로 끝난다.
 *
 * "exec 실패(ESR 자식이 _exit(127))"와 "exec는 성공했지만 프로그램 자체가
 * 127로 끝난 경우"를 ESR이 구별하는지 확인하는 데 쓴다.
 * 테스트용 허용 목록(tests/allow_test.txt)에만 들어 있다.
 */
int main(void)
{
    return 127;
}

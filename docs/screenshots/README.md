# 실제 실행 화면

2026-11-15, 수정된 C 실행 파일(`/src/esr`)을 Ubuntu 24.04.5에서 실행하고 ttyd/xterm.js 터미널로 조작한 화면을 브라우저에서 직접 JPEG 캡처했다.
사진의 내용은 sample 연습 파일과 실제 ncursesw 출력이다. ANSI 셀을 별도 그림으로 다시 그린 이미지나 생성 목업을 사용하지 않았다.

| 파일 | 실제 조작 |
| --- | --- |
| [search.jpg](search.jpg) | `복` 부분 검색 후 결과 확인 |
| [options.jpg](options.jpg) | head 설명 → 옵션 선택, -n 값/파일명/미리 보기 확인 |
| [run.jpg](run.jpg) | `cat input.txt | wc -l` 확인 후 실행, 출력 6과 두 종료 코드 0 확인 |

캡처 소스 기준은 53f175d + 이 사진을 포함한 14항목 수정 작업 상태다. [해시/원본 정보](metadata.json)를 보관한다.
캡처 도구와 큰 터미널 글꼴은 QA 환경 설정이며 ESR의 설치 의존성에는 추가하지 않았다. 실제 Ubuntu 데스크톱 IME 조합 과정 검증과 구분한다.
캡처용 localhost 서버·임시 컨테이너·이미지는 촬영 후 정리한다.

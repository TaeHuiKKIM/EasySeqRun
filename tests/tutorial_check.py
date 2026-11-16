#!/usr/bin/env python3
"""Learn by performing real actions; never execute on the user's behalf."""
import pathlib
import tempfile
from mouse_check import Terminal

with tempfile.TemporaryDirectory(prefix='esr-tutorial-') as work:
    pathlib.Path(work, 'fruits.txt').write_text('apple\nbanana\ncarrot\n')
    pathlib.Path(work, 'input.txt').write_text('apple\nbanana\ncarrot\n')
    t = Terminal(work)
    try:
        t.expect('1/4')
        t.send('없는검색어\r')
        t.expect('1/4')
        t.click('검색어>'); t.send('\x15줄 수\r')
        t.expect('2/4')
        t.click('4 연결 원리'); t.expect('[1 찾기]에서 명령')
        t.click('1 찾기')
        t.click('[ 설명 읽기 ]'); t.expect('3/4')
        t.click('[ 이 명령 사용 ]'); t.expect('4/4')
        t.expect('명령> wc -l input.txt')
        assert '[실행 결과]' not in t.text(), 'Tutorial executed automatically'
        t.click('[ 실행하기 ]'); t.expect('실행을 마쳤습니다');assert '4/4' not in t.text()
        t.expect('실행을 마쳤습니다')
        t.snapshot('tutorial-complete-100x30')
        t.click('[ 종료 ]'); t.wait_exit()
        print('PASS real search/select/load/run advances tutorial without auto-execution')
    finally: t.close()
    t = Terminal(work)
    try:
        assert '1/4' not in t.text(), 'Completed tutorial repeated on next launch'
        t.send('wc\r'); t.click('[ 설명 읽기 ]'); t.click('[ 자세히 읽기 ]')
        t.click('[ 안내 ]'); t.expect('1/4')
        t.click('건너뛰기')
        assert '1/4' not in t.text()
        t.click('[ 종료 ]'); t.wait_exit()
        print('PASS completion persists and hidden replay/skip remain available')
    finally: t.close()

with tempfile.TemporaryDirectory(prefix='esr-tutorial-error-') as work:
    t = Terminal(work)
    try:
        t.click('3 구성/실행'); t.send('cat missing.txt\r')
        t.expect('4/4'); t.click('[ 실행하기 ]')
        t.expect('오류를 보고 [수정]')
        assert '완료 |' not in t.text(), 'Failed command completed the lesson'
        assert not pathlib.Path(work, '.config/easyseqrun/tutorial-done').exists()
        t.click('건너뛰기')
        t.click('[ 종료 ]'); t.wait_exit()
        print('PASS failed command does not complete tutorial')
    finally: t.close()

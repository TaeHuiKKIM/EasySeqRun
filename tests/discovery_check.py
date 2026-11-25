#!/usr/bin/env python3
"""Actual CLI and terminal acceptance checks for discovery and construction."""
import pathlib, subprocess, tempfile, sys
from mouse_check import Terminal, ROOT

def search():
    r=subprocess.run([str(ROOT/'esr'),'--search','복'],text=True,capture_output=True)
    assert r.returncode==0 and 'cp' in r.stdout and 'mv' in r.stdout, r.stdout
    print('PASS partial Korean keyword search')

def catalog():
    with tempfile.TemporaryDirectory(prefix='esr-catalog-') as work:
        t=Terminal(work)
        try:
            t.click('[ 전체 명령 보기 ]')
            t.expect('전체 명령 보기')
            t.expect('ls  |')
            t.snapshot('catalog-100x30')
            t.click('2 구성/실행')
            t.expect('ls  |')  # background tabs stay blocked
            t.click('ls  |')
            t.expect('명령어 ls')
            t.send('\x1b'); t.expect('ls  |'); t.click('ls  |')  # Esc returns to the catalog
            t.expect('명령어 ls')
            assert '[실행 결과]' not in t.text()
            t.send('\x1b'); t.expect('ls  |'); t.send('\x1b')
            t.click('[ 종료 ]');t.confirm_exit()
            print('PASS catalog selects command without execution')
        finally:t.close()

def options():
    with tempfile.TemporaryDirectory(prefix='esr-options-') as work:
        pathlib.Path(work,'input.txt').write_text('a\nb\nc\n')
        t=Terminal(work)
        try:
            t.send('ls\r');t.click('[ 설명 보기 ]');t.click('[ 옵션 선택 ]')
            t.expect('[x] -a')
            t.click('[ ] -l')
            t.expect('ls -a -l')
            t.snapshot('options-ls-100x30')
            t.click('[ 명령 확인 ]')
            t.expect('명령> ls -a -l')
            assert '[실행 결과]' not in t.text()
            t.click('[ 실행하기 ]');t.expect('실행을 마쳤습니다')
            t.click('1 찾기');t.click('검색어>');t.send('\x15head\r')
            t.click('[ 설명 보기 ]');t.click('[ 옵션 선택 ]')
            t.click('값:')
            t.send('\x152\r')
            t.click('파일/인자>');t.send('\x15input.txt\r')
            t.click('[ 명령 확인 ]');t.expect('명령> head -n 2 input.txt')
            t.click('[ 실행하기 ]');t.expect('실행을 마쳤습니다')
            t.click('1 찾기');t.click('검색어>');t.send('\x15cp\r')
            t.click('[ 설명 보기 ]');t.click('[ 옵션 선택 ]')
            t.click('파일/인자>');t.send('\x15input.txt copy.txt\r')
            t.click('[ 명령 확인 ]')
            assert not pathlib.Path(work,'copy.txt').exists()
            t.click('[ 실행하기 ]');t.expect('실행할까요?')
            t.click('[ 취소 ]')
            assert not pathlib.Path(work,'copy.txt').exists()
            t.click('[ 종료 ]');t.confirm_exit()
            print('PASS options flags/values/operands and existing file confirmation')
        finally:t.close()

def keyboard():
    with tempfile.TemporaryDirectory(prefix='esr-discovery-keys-') as work:
        t=Terminal(work,80,24)
        try:
            t.tmux('send-keys','-t',t.name,'F2');t.expect('전체 명령 보기')
            t.send('\x1bOF');t.expect('touch  |')
            t.snapshot('catalog-80x24')
            t.send('\x1bOH');t.expect('ls  |')
            t.send('\r');t.expect('명령어 ls')
            t.tmux('send-keys','-t',t.name,'F3');t.expect('옵션 선택')
            t.send(' ');t.expect('[ ] -a')
            t.send('\t');t.send('input.txt > bad\r')
            t.expect('연결 기호')
            t.tmux('send-keys','-t',t.name,'F10');t.drain()
            t.expect('옵션 선택')
            assert not pathlib.Path(work,'bad').exists()
            t.send('\x1b');t.expect('명령어 ls')
            t.send('\x1b');t.expect('전체 명령 보기');t.send('\x1b')  # popup -> catalog -> closed
            t.click('1 찾기');t.click('검색어>');t.send('\x15head\r')
            t.click('[ 설명 보기 ]');t.click('[ 옵션 선택 ]')
            t.send('v');t.send('\x15\r')
            t.click('[ 명령 확인 ]');t.expect('공백 없는 한 단어')
            t.click('값:');t.send('3\r')
            t.snapshot('options-head-80x24')
            t.tmux('send-keys','-t',t.name,'F10');t.expect('명령> head -n 3 fruits.txt')
            assert '[실행 결과]' not in t.text()
            t.click('[ 종료 ]');t.confirm_exit()
            print('PASS 80x24 keyboard, scrolling, validation, cancel and no auto-execution')
        finally:t.close()

cases={'search':search,'catalog':catalog,'options':options,'keyboard':keyboard}
for name in sys.argv[1:] or cases: cases[name]()

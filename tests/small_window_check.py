#!/usr/bin/env python3
"""Real-terminal small-window exits and invisible confirmation safety."""
import pathlib
import tempfile
from mouse_check import Terminal

def prepare(t, state):
    if state == 'help': t.open_help()
    if state == 'catalog': t.click('[ 전체 명령 보기 ]')
    if state == 'options':
        t.send('head\r'); t.click('[ 설명 읽기 ]'); t.click('[ 옵션 선택 ]')
    if state == 'confirm':
        t.click('3 구성/실행')
        t.send('cp input.txt copy.txt\r')
        t.expect('실행하기')
        t.click('[ 실행하기 ]')
        t.expect('실행할까요?')

def run():
    for state in ['confirm', 'search', 'help', 'catalog', 'options']:
        for key in ['q', 'Q', '\x03']:
            with tempfile.TemporaryDirectory(prefix='esr-small-') as work:
                pathlib.Path(work, 'input.txt').write_text('original\n')
                t = Terminal(work)
                try:
                    prepare(t, state)
                    t.resize(60, 15)
                    t.expect('터미널이 작습니다')
                    t.send(key)
                    t.confirm_exit()
                    assert not pathlib.Path(work, 'copy.txt').exists()
                    print('PASS small window exit', state, repr(key), 'and terminal restored')
                finally: t.close()
    with tempfile.TemporaryDirectory(prefix='esr-small-safe-') as work:
        pathlib.Path(work, 'input.txt').write_text('original\n')
        t = Terminal(work)
        try:
            prepare(t, 'confirm')
            t.resize(60, 15)
            t.send('q'); t.expect('프로그램을 종료할까요?')
            t.resize(30, 6); t.expect('y: 종료')
            t.send('\x1b[200~y\x1b[201~'); t.expect('y: 종료')
            t.send('\r'); t.expect('터미널이 작습니다')
            t.send('yY\r')
            assert not pathlib.Path(work, 'copy.txt').exists(), 'Invisible confirmation executed'
            t.resize(100, 30)
            t.expect('실행할까요?')
            t.click('[ 취소 ]')
            t.click('[ 종료 ]')
            t.confirm_exit()
            print('PASS invisible confirmation ignores execute keys and survives resize')
        finally: t.close()

if __name__ == '__main__': run()

#!/usr/bin/env python3
"""Real ncursesw terminal integration: Ubuntu packages tmux and python3.
Run after make: python3 tests/mouse_check.py. No network or user files are used.
"""
import os
import pathlib
import subprocess
import tempfile
import time
import unicodedata
import shlex

ROOT = pathlib.Path(__file__).resolve().parents[1]

def width(s):
    return sum(0 if unicodedata.combining(c) else 2 if unicodedata.east_asian_width(c) in 'WF' else 1 for c in s)

class Terminal:
    """Use tmux's actual terminal grid for reliable Korean wide-cell captures."""
    def __init__(self, cwd, cols=100, rows=30, data_dir=None):
        self.name = 'esr_mouse_' + str(os.getpid())
        self.cwd = pathlib.Path(cwd)
        data_arg = ' -d ' + shlex.quote(str(data_dir)) if data_dir else ''
        self.tmux('new-session', '-d', '-s', self.name, '-x', str(cols), '-y', str(rows),
            f"cd '{cwd}' && export LC_ALL=C.UTF-8 TERM=xterm-256color XDG_CONFIG_HOME='{cwd}/.config'; stty -g > before; '{ROOT}/esr'{data_arg}; echo $? > exit; stty -g > after; sleep 60")
        self.drain()
        self.expect('검색어>')  # wait for app readiness, not an arbitrary startup delay
    def tmux(self, *args):
        return subprocess.check_output(['tmux', *args], text=True)
    def drain(self):
        time.sleep(.25)
    def send(self, text):
        self.tmux('send-keys', '-t', self.name, '-l', text)
        self.drain()
    def text(self):
        return self.tmux('capture-pane', '-p', '-t', self.name)
    def expect(self, text):
        end = time.monotonic() + 5
        while text not in self.text() and time.monotonic() < end:
            self.drain()
        assert text in self.text(), f'Missing {text!r}\n{self.text()}'
    def locate(self, text):
        for y, row in enumerate(self.text().splitlines()):
            if text in row:
                return width(row[:row.index(text)]), y
        raise AssertionError(f'No clickable text {text!r}\n{self.text()}')
    def mouse(self, x, y, button=0, double=False):
        seq = f'\x1b[<{button};{x+1};{y+1}M'
        if button < 64:
            seq += f'\x1b[<{button};{x+1};{y+1}m'
        self.tmux('send-keys', '-t', self.name, '-l', seq * (2 if double else 1))
        time.sleep(.3)
        self.drain()
    def click(self, text, double=False):
        # Numbered destinations are available from the optional navigation menu.
        if text in {'1 찾기', '2 구성/실행', '3 연결 원리'}:
            row = self.text().splitlines()[1]
            if '│ × │' in self.text() or ' 도움말 ─' in self.text():
                self.mouse(2, 0)  # Outside the modal, where a header click must have no effect.
                return
            if text not in row:
                x, y = self.locate('화면 이동')
                self.mouse(x, y)
                row = self.text().splitlines()[1]
            if text not in row:
                assert '×' in self.text(), 'Navigation must open unless blocked by a modal'
                return
            self.mouse(width(row[:row.index(text)]), 1, double=double)
            return
        if text == '[ 종료 ]':
            row = self.text().splitlines()[1]
            self.mouse(width(row[:row.index('종료')]), 1, double=double)
            return
        if text.startswith('[ ') and text.endswith(' ]'):
            # Real framed action labels have no decorative brackets.
            # Home shortcuts retain their literal brackets.
            if text not in self.text():
                label = text[2:-2]
                rows = self.text().splitlines()
                found = [(width(row[:row.index(label)]), y) for y, row in enumerate(rows)
                         if y == len(rows) - 4 and label in row]
                if found:
                    x, y = found[-1]
                else:
                    framed = [(width(row[:row.index(label)]), y) for y, row in enumerate(rows)
                              if label in row and '│' in row]
                    x, y = framed[-1] if framed else self.locate(label)
            else:
                x, y = self.locate(text)
        else:
            x, y = self.locate(text)
        self.mouse(x, y, double=double)
    def open_help(self):
        self.send('\x1b')
        self.send('?')
        self.expect(' 도움말 ─')
    def snapshot(self, name):
        dest = ROOT / 'tests' / 'out' / 'mouse'
        dest.mkdir(parents=True, exist_ok=True)
        (dest / (name + '.txt')).write_text(self.text(), encoding='utf-8')
        (dest / (name + '.ansi')).write_text(self.tmux('capture-pane', '-p', '-e', '-t', self.name), encoding='utf-8')
    def resize(self, cols, rows):
        self.tmux('resize-window', '-t', self.name, '-x', str(cols), '-y', str(rows))
        self.drain()
    def confirm_exit(self):
        self.expect('프로그램을 종료할까요?')
        self.send('y')
        self.wait_exit()
    def wait_exit(self):
        end = time.monotonic() + 5
        while not (self.cwd / 'after').exists() and time.monotonic() < end:
            self.drain()
        assert (self.cwd / 'exit').exists(), 'Program did not exit'
        assert (self.cwd / 'after').exists(), 'Terminal restore was not recorded'
        assert (self.cwd / 'exit').read_text().strip() == '0'
        assert (self.cwd / 'before').read_text() == (self.cwd / 'after').read_text(), 'Terminal settings were not restored'
    def close(self):
        subprocess.run(['tmux', 'kill-session', '-t', self.name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def run():
    with tempfile.TemporaryDirectory(prefix='esr-mouse-') as work:
        pathlib.Path(work, 'input.txt').write_text('apple\nbanana\ncarrot\n')
        pathlib.Path(work, 'literal.txt').write_text('종료 상태 (waitpid\n(덧붙일 안내 없음)\n[3 연결 원리] 화면에서\nOUTPUT_SENTINEL\n')
        t = Terminal(work)
        try:
            t.expect('검색어>')
            t.snapshot('home-100x30')
            t.send('줄 수\r')
            t.expect('검색 결과: 줄 수')
            print('PASS minimal search input')
            t.click('2 구성/실행')
            t.expect('명령>')
            print('PASS mouse tab navigation while editing')
            t.send('cat input.txt | wc -l')
            t.click('[ 명령 확인 ]')
            t.expect('실행하기')
            t.click('[ 실행하기 ]')
            t.expect('[실행 결과]')
            t.expect('실행을 마쳤습니다')
            t.snapshot('run-100x30')
            t.click('3 연결 원리')
            t.click('[ 프로세스 정보 보기 ]')
            t.expect('자식 1: cat input.txt')
            t.expect('execvp()')
            t.send('\x1bOF')
            t.expect('[실행 기록]')
            t.expect('읽기 끝 fd')
            flow_txt = t.text()
            for internal_term in ('결과 수집 통로', '오류 통로', 'exec 보고 통로', 'runner.c', '[일반 원리]'):
                assert internal_term not in flow_txt, f'Internal detail leaked: {internal_term}'
            t.click('[ 그림만 보기 ]')
            t.expect('데이터 흐름')
            t.expect('3줄')
            assert 'execvp()' not in t.text(), 'Simple view must hide fork/exec details'
            t.click('2 구성/실행')
            print('PASS mouse analyze, execute, and simplified flow detail')
            t.click('명령>')
            t.send('\x15cat literal.txt')
            t.click('[ 명령 확인 ]')
            t.click('[ 실행하기 ]')
            t.expect('종료 상태 (waitpid')
            t.expect('(덧붙일 안내 없음)')
            t.expect('[3 연결 원리] 화면에서')
            t.expect('OUTPUT_SENTINEL')
            print('PASS literal command output is never treated as UI headings')
            t.click('1 찾기')
            t.click('검색어>')
            t.send('\x15복사')
            t.send('\r')
            t.expect('cp -v fruits.txt backup.txt')
            t.snapshot('search-100x30')
            t.click('mv |')
            t.expect('mv -v memo.txt memo_old.txt')
            t.click('[ 설명 보기 ]')
            t.expect(' 명령 설명 ')
            t.expect('명령어 mv')
            t.snapshot('detail-popup-100x30')
            t.click('[ 실행 준비 ]')
            t.expect('명령> mv -v memo.txt memo_old.txt')
            print('PASS search result description popup and run preparation')
            t.click('1 찾기')
            t.click('cp |', double=True)
            t.expect('명령> cp -v fruits.txt backup.txt')
            print('PASS wrapped search selection and double click go straight to run preparation')
            # Replace example with a fixture that exists; preserve confirm path.
            t.click('명령>')
            t.send('\x15cp input.txt copy.txt')
            t.click('[ 명령 확인 ]')
            t.click('[ 실행하기 ]')
            t.expect('실행할까요?')
            t.click('1 찾기')  # modal must prevent tab navigation
            t.expect('실행할까요?')
            t.click('[ 취소 ]')
            t.expect('실행을 취소했습니다')
            assert not pathlib.Path(work, 'copy.txt').exists()
            t.click('[ 실행하기 ]')
            t.click('[ 파일 변경 실행 ]')
            t.expect('실행을 마쳤습니다')
            assert pathlib.Path(work, 'copy.txt').read_text() == 'apple\nbanana\ncarrot\n'
            print('PASS modal blocks background; cancel and confirm preserve files')
            t.click('1 찾기')
            t.click('[ 설명 보기 ]')
            t.expect(' 명령 설명 ')
            t.click('[ 설명 펼치기 ]')
            before = t.text()
            t.mouse(30, 15, button=65)
            assert before != t.text(), 'Wheel down did not scroll the description popup'
            t.snapshot('detail-100x30')
            t.open_help()  # Esc closes the description popup first
            t.expect('도움말')
            t.mouse(30, 15, button=65)
            t.click('[ 닫기 ]')
            print('PASS detail and help wheel scrolling')
            # Real terminal resize, narrow wrapping and mouse result hit testing.
            t.resize(80, 24)
            t.drain()
            t.click('1 찾기')
            t.click('검색어>')
            t.send('\x15복사\r')
            t.expect('cp -v fruits.txt backup.txt')
            t.mouse(30, 10, button=65)
            t.click('[ 설명 보기 ]')
            t.expect('명령어 cp')
            t.snapshot('detail-80x24')
            t.send('\x1b')
            print('PASS 80x24 resize and search wheel action')
            t.resize(60, 15)
            t.drain()
            t.expect('터미널이 작습니다')
            t.mouse(3, 2)
            t.resize(100, 30)
            t.drain()
            t.click('[ 종료 ]')
            t.confirm_exit()
            print('PASS small terminal recovery and mouse quit')
        finally:
            t.close()


def check_home_pins():
    with tempfile.TemporaryDirectory(prefix='esr-home-pins-') as work:
        config = pathlib.Path(work, '.config', 'easyseqrun')
        config.mkdir(parents=True)
        pins = config / 'pinned-commands'
        pins.write_text('grep\ncat\npwd\n', encoding='utf-8')
        t = Terminal(work, cols=80, rows=24)
        try:
            def expect_selected(label):
                assert any(row.startswith('>') and label in row
                           for row in (line.strip() for line in t.text().splitlines())), t.text()

            home = t.text()
            assert home.index('고정한 작업') < home.index('예시 작업')
            t.expect('파일 복사')
            t.click('파일 복사', double=True)
            t.expect('명령> cp')  # a home example goes straight to run preparation
            t.click('찾기로')
            t.expect('고정한 작업')
            t.send('복사\r')
            t.expect('cp -v fruits.txt backup.txt')
            t.click('[ 고정 ]')
            t.expect('grep 대신 cp을(를) 고정했습니다.')
            assert pins.read_text() == 'cat\npwd\ncp\n'
            t.click('[ 고정 해제 ]')
            # Restore the fixture through another window before reopening.
            t.close()
            pins.write_text('grep\ncat\npwd\n')
            t = Terminal(work, cols=80, rows=24)
            expect_selected('줄 수 세기')
            assert '고정 해제하기' not in t.text(), 'Unpin must be hidden for an example task'
            assert pins.read_text(encoding='utf-8') == 'grep\ncat\npwd\n'

            t.click('cat')
            expect_selected('cat')
            t.click('[ 고정 해제하기 ]')
            assert pins.read_text(encoding='utf-8') == 'grep\npwd\n'
            expect_selected('줄 수 세기')
            assert '고정 해제하기' not in t.text(), 'Unpin must be hidden for an example task'
            assert pins.read_text(encoding='utf-8') == 'grep\npwd\n'

            t.tmux('send-keys', '-t', t.name, 'Up')
            t.drain()
            expect_selected('pwd')
            t.send('\r')
            t.expect('명령> pwd')  # a pinned task goes straight to run preparation
            t.click('찾기로')
            t.expect('고정한 작업')
            expect_selected('pwd')
            t.click('파일 보기')
            expect_selected('파일 보기')
            assert '고정 해제하기' not in t.text(), 'Unpin must be hidden for an example task'
            assert pins.read_text(encoding='utf-8') == 'grep\npwd\n'
            t.send('wc')
            t.expect('추천 검색어')
            assert '고정 해제하기' not in t.text()
        finally:
            t.close()

        t = Terminal(work, cols=80, rows=24)
        try:
            t.expect('고정한 작업')
            assert 'cat' not in t.text()
            t.click('grep')
            t.click('[ 고정 해제하기 ]')
            t.click('pwd')
            t.click('[ 고정 해제하기 ]')
            assert pins.read_text(encoding='utf-8') == ''
            assert '고정한 작업' not in t.text()
            t.expect('예시 작업')
            assert '고정 해제하기' not in t.text(), 'Unpin must be hidden without pinned tasks'
            expect_selected('줄 수 세기')
        finally:
            t.close()
    print('PASS pinned tasks above examples, focus-aware unpin, restart, and empty state at 80x24')

if __name__ == '__main__':
    run()
    check_home_pins()

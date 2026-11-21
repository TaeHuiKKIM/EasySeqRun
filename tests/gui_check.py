#!/usr/bin/env python3
"""Fixed GUI shell, modal safety, and bounded highlight regression."""
import os
import tempfile
import re
from mouse_check import Terminal, width

def check_highlight(t, *buttons):
    # Inspect real terminal SGR backgrounds, not implementation constants.
    raw = t.tmux('capture-pane', '-p', '-e', '-t', t.name).splitlines()
    bg = None
    fg = None
    cells = {}
    warm = set()
    for y, line in enumerate(raw):
        x = 0
        for part in re.split(r'(\x1b\[[0-9;]*m)', line):
            if part.startswith('\x1b['):
                codes = [int(v or 0) for v in part[2:-1].split(';')]
                i = 0
                while i < len(codes):
                    c = codes[i]
                    if c == 0: bg = None; fg = None
                    elif c == 49: bg = None
                    elif c == 39: fg = None
                    elif 30 <= c <= 37: fg = c - 30
                    elif c == 38 and i + 2 < len(codes) and codes[i+1] == 5:
                        fg = codes[i+2]; i += 2
                    elif c == 48 and i + 2 < len(codes) and codes[i+1] == 5:
                        bg = codes[i+2]; i += 2
                    elif 40 <= c <= 47: bg = c - 40
                    i += 1
            else:
                for ch in part:
                    w = width(ch)
                    for n in range(w): cells[x+n, y] = (fg, bg, ch)
                    if bg == 209: warm.update((x + n, y) for n in range(w))
                    x += w
    expected = set()
    expected_edges = set()
    rows = t.text().splitlines()
    for label, button_width in buttons:
        for y, row in enumerate(rows):
            if label not in row or y == 0:
                continue
            left = width(row[:row.rindex(label)]) - (button_width - width(label)) // 2
            if cells.get((left, y - 1)) == (209, None, '▗'):
                break
        else:
            raise AssertionError(f'No orange outline for {label!r}\n{t.text()}')
        right = left + button_width - 1
        edges = [(left, y - 1, '▗'), (right, y - 1, '▖'),
                 (left, y + 1, '▝'), (right, y + 1, '▘'),
                 (left, y, '▐'), (right, y, '▌')]
        edges += [(x, row, glyph) for row, glyph in ((y - 1, '▄'), (y + 1, '▀'))
                  for x in range(left + 1, right)]
        for x, row, glyph in edges:
            assert cells[x, row] == (209, None, glyph), (label, x, row, cells[x, row])
            expected_edges.add((x, row))
        expected.update((x, y) for x in range(left + 1, right))
    assert warm == expected, (warm - expected, expected - warm)
    actual_edges = {pos for pos, (fg, _, ch) in cells.items() if fg == 209 and ch in '▄▀▐▌▗▖▝▘'}
    assert actual_edges == expected_edges, (actual_edges - expected_edges, expected_edges - actual_edges)

def run():
    with tempfile.TemporaryDirectory(prefix='esr-gui-') as work:
        t = Terminal(work)
        try:
            home = t.text()
            assert '명령 찾기' in home and '예: 줄 수' in home
            assert '3 구성/실행' not in home
            assert not any(word in home for word in ['어떤 작업', '바로 시작하기', '사용 순서'])
            assert home.splitlines()[-2].rstrip().endswith('[?] 도움말')
            check_highlight(t, ('줄 수 세기 열기', 20))
            t.click('화면 이동')
            check_highlight(t, ('1 찾기', 18), ('줄 수 세기 열기', 20))
            t.click('1 찾기')
            t.click('[ 전체 명령 보기 ]')
            check_highlight(t, ('설명 읽기', 20))
            t.click('×')
            print('PASS home, navigation and catalog use bounded highlights')
            def footer_pos(label):
                rows = t.text().splitlines()
                row = rows[-4]
                return width(row[:row.index(label)]), len(rows) - 4
            quit_pos = t.locate('종료')
            t.click('3 구성/실행')
            assert t.locate('종료') == quit_pos, 'Quit button moved between pages'
            os.mkfifo(os.path.join(work, 'wait.fifo'))
            t.click('명령>'); t.send('cat wait.fifo\r')
            check_highlight(t, ('실행하기', 20))
            t.click('[ 실행하기 ]')
            check_highlight(t, ('중지', 20))
            t.click('[ 중지 ]')
            t.expect('실행을 중지했습니다.')
            t.click('[?] 도움말')
            t.expect('도움말')
            assert ' 도움말 ─' in t.text(), 'Help is not a closeable popup'
            t.click('1 찾기')
            assert ' 도움말 ─' in t.text(), 'Background navigation dismissed popup'
            check_highlight(t, ('닫기', 20))
            t.snapshot('gui-help-100x30')
            t.click('[ 닫기 ]')
            t.click('1 찾기')
            t.click('검색어>'); t.send('복사\r')
            assert t.locate('종료') == quit_pos, 'Quit moved after search'
            t.snapshot('gui-search-100x30')
            check_highlight(t, ('설명 읽기', 20))
            assert '전체 명령 보기' not in t.text().splitlines()[-4]
            print('PASS primary color and outline stay within the search button')
            t.click('[ 설명 읽기 ]')
            check_highlight(t, ('실행 준비', 20))
            t.click('[ 설명 펼치기 ]')
            t.send('\x1bOF')  # xterm application-mode End, matching the PTY TERM
            assert '프로그램 사용 안내' not in t.text()
            assert '실제 한글 입력 전환' not in t.text()
            t.click('[?] 도움말')
            t.send('\x1bOF')
            t.expect('실제 한글 입력 전환')
            t.click('[ 닫기 ]')
            print('PASS common guidance is in help and expanded command detail stays separate')
            # Scroll leaves the fixed header and action bar at the same coordinates.
            rows = t.text().splitlines()
            top, footer = rows[:4], rows[-5:]
            t.mouse(30, 15, button=65)
            after = t.text().splitlines()
            assert after[:4] == top and after[-5:] == footer
            print('PASS scrolling preserves fixed chrome')
            print('PASS fixed action positions and modal background blocking')
            t.resize(100, 60)
            t.open_help()
            before_range = re.search(r'(\d+)-(\d+) / (\d+)줄', t.text())
            assert before_range
            t.send('\x1b[6~')
            after_range = re.search(r'(\d+)-(\d+) / (\d+)줄', t.text())
            assert after_range
            assert int(before_range[1]) < int(after_range[1]) <= int(before_range[2]), 'Popup PageDown skipped unseen rows'
            t.click('[ 닫기 ]')
            t.resize(80, 24)
            t.open_help()
            t.expect(' 도움말 ─')
            check_highlight(t, ('닫기', 20))
            t.snapshot('gui-help-80x24')
            t.click('[ 닫기 ]')
            print('PASS popup paging in tall terminal and 80x24 close')
            t.click('[ 종료 ]')
            t.confirm_exit()
        finally:
            t.close()

if __name__ == '__main__': run()

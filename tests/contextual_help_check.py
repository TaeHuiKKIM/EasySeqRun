#!/usr/bin/env python3
"""Check help, current-screen hints and preserved work in a real terminal."""

import os
from pathlib import Path
import re
import tempfile

from mouse_check import Terminal, width

HELP = '[?] 도움말'
HIDE = '[숨김]'
SEARCH = '검색어를 입력하거나 예시 작업을 선택하세요.'
RESULTS = '명령을 선택하고 [설명 읽기]를 누르세요.'
DETAIL = '명령 설명을 확인하고 [실행 준비]를 누르세요.'
ANALYZE = '명령을 입력하거나 수정한 뒤 [명령 확인]을 누르세요.'
EXECUTE = '명령을 확인하고 [실행하기]를 누르세요.'
FINISHED = '실행 결과를 확인한 뒤 [연결 원리]를 누르세요.'
FLOW = '박스를 따라 입력부터 출력까지 확인하세요.'


def hint(t, message):
    t.expect(message)
    row = t.text().splitlines()[-6]
    assert row.split(message, 1)[1].startswith('   ' + HIDE), row
    assert not re.search(r'\b[1-4]/4\b|건너뛰기|프로그램 사용 안내', t.text())


def popup_frame(t, title):
    rows = t.text().splitlines()
    top = next(i for i, row in enumerate(rows) if f' {title} ─' in row)
    bottom = max(i for i, row in enumerate(rows) if '┘' in row and '─' in row)
    right = width(rows[top][:rows[top].rindex('┐')])
    left = width(rows[bottom][:rows[bottom].index('└')])
    return left, top, right, bottom


def aligned_help(t):
    rows = t.text().splitlines()
    x, y = t.locate(HELP)
    primary = rows[-4]
    assert y == len(rows) - 2
    edge = max(primary.rfind('│'), primary.rfind('▌'))
    assert edge >= 0 and x + width(HELP) == width(primary[:edge])
    return x, y


def check_workflow(t):
    footer = aligned_help(t)
    assert footer[1] == 22
    gray_row = t.tmux('capture-pane', '-pe', '-t', t.name).splitlines()[footer[1]]
    assert re.search(r'\x1b\[[0-9;]*48;5;238[;m].*\[\?\] 도움말', gray_row), gray_row
    assert HIDE not in t.text()
    t.expect('고정한 작업')
    before = t.text()

    t.click('[ 전체 명령 보기 ]')
    t.expect(' 전체 명령 보기 ─')
    catalog_frame = popup_frame(t, '전체 명령 보기')
    t.click('×')
    assert t.text() == before

    t.click(HELP)
    t.expect(' 도움말 ─')
    t.expect('화면별 안내 켜기')
    assert popup_frame(t, '도움말') == catalog_frame, 'Help uses different modal geometry'
    t.expect('마우스로 버튼을 누르거나 키보드 단축키를 사용하세요.')
    top = t.text()
    assert '기본 사용 방법' not in top
    assert top.splitlines()[-1].strip() == '', 'Help drew text outside the modal'
    rows = top.splitlines()
    heading = next(i for i, row in enumerate(rows) if row.strip(' │') == '마우스')
    assert rows[heading - 1].strip(' │') == ''
    assert '단축키를 사용하세요.' in rows[heading - 2]
    assert '탭 클릭:' in rows[heading + 1]
    assert '검색 결과 클릭:' in rows[heading + 2]
    color_rows = t.tmux('capture-pane', '-pe', '-t', t.name).splitlines()
    prefix = color_rows[heading].split('마우스', 1)[0]
    codes = re.findall(r'\x1b\[([0-9;]+)m', prefix)
    assert {'1', '4'} <= {part for code in codes for part in code.split(';')}, prefix
    t.mouse(12, 7, button=65)
    assert top != t.text(), 'Help wheel should scroll'
    t.send('\x1bOF')
    t.expect('파일 변경은 되돌릴 수 없습니다.')
    t.expect('실제 한글 입력 전환')
    t.send('\x1b')
    assert t.text() == before, 'Closing help changed the search screen'
    print('PASS footer, shared popup geometry, mouse/keyboard paging and close')

    t.click(HELP)
    t.click('화면별 안내 켜기')
    hint(t, SEARCH)
    t.send('줄')
    t.tmux('send-keys', '-t', t.name, 'Down')
    hint(t, '[선택한 항목 열기]를 눌러 명령 설명을 확인하세요.')
    t.expect('선택한 항목 열기')
    t.send('\x15없는검색어\r')
    hint(t, '검색어를 바꾸거나 [전체 명령 보기]를 누르세요.')
    t.click('검색어>')
    t.send('\x15줄 수\r')
    hint(t, RESULTS)
    assert aligned_help(t) == footer
    t.click('4 연결 원리')
    hint(t, '[결과]로 돌아가 실행할 명령을 확인하세요.')
    assert re.search(r'│\s+결과\s+│', t.text().splitlines()[1])
    t.click('1 찾기')
    hint(t, RESULTS)

    t.click('[ 설명 읽기 ]')
    hint(t, DETAIL)
    assert aligned_help(t) == footer
    t.click('[ 설명 펼치기 ]')
    t.expect('설명 접기')
    t.send('\x1b[6~')
    before = t.text()
    t.click(HELP)
    t.expect('화면별 안내 끄기')
    t.click('×')
    assert t.text() == before, 'Help changed expanded detail or scroll position'
    t.click('[ 설명 접기 ]')

    t.click('[ 실행 준비 ]')
    t.expect('명령> wc -l input.txt')
    hint(t, EXECUTE)
    assert '[실행 결과]' not in t.text(), 'Guide must not execute the command'
    assert aligned_help(t) == footer
    t.click('[ 실행하기 ]')
    t.expect('실행을 마쳤습니다')
    hint(t, FINISHED)
    t.click('[ 연결 원리 ]')
    hint(t, FLOW)
    assert aligned_help(t) == footer
    t.snapshot('contextual-help-flow-80x24')
    t.click('[숨김]')
    assert HIDE not in t.text()
    t.send('\x1b')
    t.expect('실행 기록 펼치기')
    assert HIDE not in t.text()
    t.click(HELP)
    t.send('g')
    hint(t, FINISHED)
    t.click(HELP)
    t.click('화면별 안내 끄기')
    assert HIDE not in t.text()
    t.resize(120, 32)
    assert aligned_help(t)[1] == 30
    assert HIDE not in t.text()
    print('PASS state-based search, detail, execution and flow hints; hide and re-enable')


def check_retry(t):
    assert HIDE not in t.text()
    t.open_help()
    t.send('g')
    hint(t, SEARCH)
    t.click('3 구성/실행')
    hint(t, ANALYZE)
    t.send('pwd && wc\r')
    hint(t, '실행할 수 없는 이유를 확인하고 [다시 입력]을 누르세요.')
    assert '실행하기' not in t.text()
    t.click('[ 다시 입력 ]')
    t.send('\x15cat missing.txt\r')
    hint(t, EXECUTE)
    t.click('[ 실행하기 ]')
    hint(t, '실행 결과를 확인하고 [명령 고치기]를 누르세요.')
    t.expect('missing.txt')
    assert not (Path(t.cwd) / '.config/easyseqrun/tutorial-done').exists()
    print('PASS invalid and failed commands offer valid recovery actions without writing a marker')

    os.mkfifo(Path(t.cwd) / 'wait.fifo')
    t.click('[ 명령 고치기 ]')
    t.send('\x15cat wait.fifo\r')
    t.click('[ 실행하기 ]')
    hint(t, '출력을 확인하고 필요하면 [중지]를 누르세요.')
    t.click(HIDE)
    assert HIDE not in t.text()
    t.expect('중지')
    t.send('\x1b')
    t.expect('실행을 중지했습니다.')
    assert HIDE not in t.text()
    print('PASS hide during live execution preserves the Stop action')


with tempfile.TemporaryDirectory(prefix='esr-context-help-') as work:
    path = Path(work)
    (path / 'input.txt').write_text('apple\nbanana\ncarrot\n')
    config = path / '.config/easyseqrun'
    config.mkdir(parents=True)
    pin_file = config / 'pinned-commands'
    pin_file.write_text('grep\ncat\npwd\n')
    marker = config / 'tutorial-done'
    marker.write_text('legacy\n')
    t = Terminal(work, 80, 24)
    try:
        check_workflow(t)
        assert pin_file.read_text() == 'grep\ncat\npwd\n'
        assert marker.read_text() == 'legacy\n'
        t.send('\x03')
        t.confirm_exit()
    finally:
        t.close()
    marker.unlink()
    t = Terminal(work)
    try:
        check_retry(t)
        t.send('\x03')
        t.confirm_exit()
    finally:
        t.close()

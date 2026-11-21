"""Actual terminal design journeys; no user files or network."""
import pathlib, tempfile, shutil, sys
from mouse_check import Terminal, ROOT, width
from gui_check import check_highlight

def tool_edges():
    with tempfile.TemporaryDirectory(prefix='esr-layout-') as work:
        t = Terminal(work, 80, 24)
        try:
            rows = t.text().splitlines()
            edge = t.locate('EasySeqRun')[0]
            assert t.locate('EasySeqRun')[1] == t.locate('명령 찾기')[1] == 1
            assert t.locate('예시 작업')[0] == t.locate('줄 수 세기')[0]
            assert t.locate('줄 수 세기')[1] == t.locate('예시 작업')[1] + 2
            right = 79 - edge
            for label, left, end, row in [('종료', right - 9, right, 1),
                                          ('화면 이동', right - 25, right - 11, 1)]:
                x, y = t.locate(label)
                assert y == row and x == left + (end - left + 1 - width(label)) // 2
                assert '┌' in rows[y-1] and '┘' in rows[y+1]
            help_label = '[?] 도움말'
            x, y = t.locate(help_label)
            assert y == 22 and x + width(help_label) == right
            t.mouse(right + 1, y)
            assert ' 도움말 ─' not in t.text()
            t.mouse(right, y)
            t.expect(' 도움말 ─')
            t.click('화면별 안내 켜기')
            hide_x, hide_y = t.locate('[숨김]')
            t.mouse(right, hide_y)
            assert '[숨김]' in t.text()
            t.mouse(hide_x + width('[숨김]'), hide_y)
            assert '[숨김]' not in t.text()
            t.mouse(right - 25, 0)
            t.expect('4 연결 원리')
            t.mouse(right, 2)
            t.confirm_exit()
            print('PASS header, help and hide button boundaries at 80x24')
        finally: t.close()

def resize_and_focus():
    with tempfile.TemporaryDirectory(prefix='esr-design-focus-') as work:
        t = Terminal(work, 140, 40)
        try:
            t.send('앞부분\r'); t.expect('선택한 명령')
            t.resize(80,24); t.expect('head -n 3 input.txt')
            t.resize(140,40)
            assert t.text().count('head -n 3 input.txt') == 1, 'Example duplicated on widening'
            print('PASS resize preserves selected example without duplication')
        finally: t.close()

def focus():
    with tempfile.TemporaryDirectory(prefix='esr-design-focus-') as work:
        data = pathlib.Path(work, 'data'); shutil.copytree(ROOT/'data', data)
        db = data/'commands.txt'
        db.write_text(db.read_text().replace('앞에서부터 지정한 줄 수만큼 출력합니다.', '줄 수에 관한 긴 설명입니다. ' * 24))
        t = Terminal(work, 80, 24, data_dir=data)
        try:
            t.send('head\r'); t.click('[ 설명 읽기 ]'); t.click('[ 옵션 선택 ]')
            t.click('값:'); t.send('\x15abc')
            t.mouse(40,10,button=65); t.mouse(40,10,button=65)
            assert '값: abc' not in t.text(), 'Fixture must scroll active value out of view'
            t.send('9'); t.expect('값: abc9')
            t.mouse(40,10,button=65)
            t.send('\x1b[200~8\x1b[201~'); t.expect('값: abc98')
            print('PASS typed/pasted option value returns into view after scrolling')
        finally: t.close()

def example_sections():
    with tempfile.TemporaryDirectory(prefix='esr-cp-example-') as work:
        t = Terminal(work, 100, 40)
        try:
            t.send('복사\r'); t.click('[ 설명 읽기 ]')
            rows = t.text().splitlines()
            for heading in ('입력 파일: fruits.txt', '예상 출력'):
                _, y = t.locate(heading)
                assert not rows[y - 1].strip() and rows[y + 1].strip(), heading
            print('PASS cp example separates input and expected output with blank lines')
        finally: t.close()

def reopen_pinned_command():
    with tempfile.TemporaryDirectory(prefix='esr-reopen-pinned-') as work:
        config = pathlib.Path(work, '.config', 'easyseqrun')
        config.mkdir(parents=True)
        (config / 'pinned-commands').write_text('wc\n')
        t = Terminal(work, 80, 24)
        try:
            t.expect('고정한 작업'); t.send('\r'); t.expect('명령어 wc')
            t.click('설명 펼치기'); t.expect('설명 접기')
            assert '(3/16)' not in t.text()
        finally: t.close()

def result_keys():
    with tempfile.TemporaryDirectory(prefix='esr-result-keys-') as work:
        t = Terminal(work, 80, 24)
        try:
            t.click('3 구성/실행'); t.click('명령>'); t.send('\x15pwd\r')
            t.send('\r'); t.expect('[실행 결과]')
            t.send('\r'); t.expect('프로세스 정보 보기')
            t.click('3 구성/실행'); t.click('명령>'); t.send('\x15cat missing.txt\r')
            t.send('\r'); t.expect('명령 고치기')
            t.send('\r'); t.send('\x15pwd\r'); t.expect('실행하기')
            t.click('명령>'); t.send('\x15echo hi > output.txt\r')
            t.click('[ 실행하기 ]'); t.expect('실행할까요?')
            check_highlight(t, ('취소', 20))
            t.click('[ 취소 ]')
            assert not pathlib.Path(work, 'output.txt').exists()
            print('PASS Enter on success and failure, confirmation highlight and cancel')
        finally: t.close()

def journey(cols, rows):
    with tempfile.TemporaryDirectory(prefix='esr-design-') as work:
        pathlib.Path(work, 'input.txt').write_text('FIRST\nSECOND\nTHIRD\n')
        t = Terminal(work, cols, rows)
        try:
            assert t.locate('종료')[1] == 1, 'Exit must stay in header'
            t.send('head\r')
            if cols >= 120: t.expect('선택한 명령')
            t.click('[ 설명 읽기 ]')
            assert t.locate('설명 펼치기')[1] == t.locate('옵션 선택')[1]
            x, y = t.locate('설명 펼치기')
            frame = t.text().splitlines()[y - 1]
            t.mouse(x, y); t.expect('설명 접기')
            assert t.text().splitlines()[y - 1] == frame, 'Detail toolbar moved after expanding'
            assert '/' not in t.text().splitlines()[y].split('│')[0]
            t.mouse(x, y); t.expect('설명 펼치기')
            t.click('[ 옵션 선택 ]')
            check_highlight(t, ('명령 확인', 20))
            t.click('값:'); t.send('\x152\r')
            t.click('파일/인자>'); t.send('\x15input.txt\r')
            t.click('[ 명령 확인 ]'); t.expect('명령> head -n 2 input.txt')
            assert '실행 판정: 가능' not in t.text()
            check_highlight(t, ('실행하기', 20))
            t.click('[ 실행하기 ]'); t.expect('FIRST'); t.expect('SECOND')
            assert 'THIRD' not in t.text()
            assert 0 < t.locate('FIRST')[1] - t.locate('명령>')[1] <= 5
            label = '실행 기록 펼치기'
            x, y = t.locate(label)
            assert y == t.locate('명령>')[1] + 2
            separator = t.text().splitlines()[y - 1]
            assert '────' in separator and label not in separator
            assert y + 2 == t.locate('FIRST')[1]
            assert '종료 코드' not in t.text(), 'Detailed status should be collapsed'
            left = x - (19 - width(label)) // 2
            t.mouse(left, y - 1); t.expect(label)
            t.mouse(left, y); t.expect('종료 코드 0 (성공)')
            t.send('\x1bOF')
            assert t.locate('실행 기록 접기')[1] == y
            t.resize(60, 15); t.expect('터미널이 작습니다')
            t.resize(cols, rows); t.expect('종료 코드 0 (성공)')
            assert t.locate('실행 기록 접기')[1] == y
            t.send('\x03'); t.expect('프로그램을 종료할까요?')
            check_highlight(t, ('계속 사용', 16))
            t.send('\r'); t.expect('종료 코드 0 (성공)')
            t.mouse(left + 18, y); t.expect(label)
            t.click('다시 찾기'); t.expect('검색어>')
            t.send('복'); t.expect('복사')
            t.click('[ 종료 ]'); t.expect('프로그램을 종료할까요?')
            t.click('계속 사용'); t.expect('복사')
            t.click('[ 종료 ]'); t.click('종료 (y)'); t.wait_exit()
            print(f'PASS design journey {cols}x{rows}: header, search, fields, output, details, resize')
        finally: t.close()

if __name__ == '__main__':
    if sys.argv[1:] == ['focus']: focus()
    else:
        tool_edges(); resize_and_focus(); focus(); example_sections(); reopen_pinned_command(); result_keys()
        for size in [(80,24), (100,30), (140,40)]: journey(*size)

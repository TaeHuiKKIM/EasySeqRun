"""Actual terminal design journeys; no user files or network."""
import pathlib, tempfile, shutil, sys
from mouse_check import Terminal, ROOT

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

def journey(cols, rows):
    with tempfile.TemporaryDirectory(prefix='esr-design-') as work:
        pathlib.Path(work, 'input.txt').write_text('FIRST\nSECOND\nTHIRD\n')
        t = Terminal(work, cols, rows)
        try:
            assert t.locate('종료')[1] == 0, 'Exit must stay in header'
            t.send('head\r')
            if cols >= 120: t.expect('선택한 명령')
            t.click('[ 설명 읽기 ]'); t.click('[ 옵션 선택 ]')
            t.click('값:'); t.send('\x152\r')
            t.click('파일/인자>'); t.send('\x15input.txt\r')
            t.click('[ 명령 확인 ]'); t.expect('명령> head -n 2 input.txt')
            t.click('[ 실행하기 ]'); t.expect('FIRST'); t.expect('SECOND')
            assert 'THIRD' not in t.text()
            assert '종료 코드' not in t.text(), 'Detailed status should be collapsed'
            t.click('[ 자세히 읽기 ]'); t.expect('종료 코드 0 (성공)')
            t.resize(60, 15); t.expect('터미널이 작습니다')
            t.resize(cols, rows); t.expect('종료 코드 0 (성공)')
            t.click('[ 종료 ]'); t.wait_exit()
            print(f'PASS design journey {cols}x{rows}: header, search, fields, output, details, resize')
        finally: t.close()

if __name__ == '__main__':
    if sys.argv[1:] == ['focus']: focus()
    else:
        resize_and_focus(); focus()
        for size in [(80,24), (100,30), (140,40)]: journey(*size)

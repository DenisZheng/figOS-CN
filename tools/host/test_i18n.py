"""在 1.75C 模拟器点选语言，重新启动后同时验证设置值和实际显示文字。"""
from pathlib import Path
import subprocess
import sys
import tempfile


def run(exe, directory, script):
    scenario = directory / 'language.scn'
    scenario.write_text(script, encoding='utf-8')
    subprocess.run([exe, 'run', scenario, '--out', directory, '--check',
                    '--settings', directory / 'settings.txt'], check=True)


def main(exe):
    start = 'wait 1\npush settings\nwait 1\nexpect screen settings\n'
    scroll = 'drag 233 420 233 60 0.3\nwait 1\n' * 4
    current = '设置'
    with tempfile.TemporaryDirectory(dir=Path(exe).resolve().parent) as path:
        directory = Path(path)
        for code, title, y in [('en', 'Settings', 316), ('zh-Hans', '设置', 206)]:
            verify = f'expect setting lang {code}\nexpect text {title}\n'
            run(exe, directory, start + f'expect text {current}\n' + scroll +
                'tap 233 313\nwait 1\nexpect screen language\n' +
                f'tap 233 {y}\nwait 1\nexpect screen settings\n' + verify)
            run(exe, directory, start + verify)
            current = title
        (directory / 'settings.txt').write_text('lang=zh-Hant\n', encoding='utf-8')
        run(exe, directory, start + 'expect text 设置\n')
    print('语言切换与重启：2/2，旧语言回退正常')


if __name__ == '__main__':
    main(sys.argv[1])

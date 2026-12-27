"""在 macOS 从仓库根目录运行此文件，使用独立的模拟器、配对身份和端口。"""
import json
import os
from pathlib import Path
from runpy import run_path
import socket
import subprocess
import sys
import tempfile
import time


def run_test(home):
    sock = home / 'ctl'
    env = dict(os.environ, HOME=str(home), FIGOS_SIM_SOCKET=str(sock))
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    with socket.socket() as s:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(('0.0.0.0', 7790))
    cli = [sys.executable, str(Path(__file__).with_name('agent_lamp.py')), '--data-dir', str(home / 'host'),
           '--key-store', 'file', '--http-port', str(port)]
    processes = []

    def spawn(*args):
        p = subprocess.Popen(args, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        processes.append(p)
        return p

    def dev(cmd, check=True):
        result = subprocess.run(['bin/figos', 'dev', *cmd.split()], env=env, capture_output=True, timeout=8)
        if check and result.returncode:
            raise RuntimeError(cmd)
        return result.returncode == 0

    read_png = run_path('tools/board/capture.py')['read_png']

    def pan_state():
        shot = subprocess.check_output(['bin/figos', 'dev', 'shot', 'pan'], env=env, timeout=8, text=True)
        path = shot.splitlines()[0].removeprefix('ok ')
        _, _, rows = read_png(path)

        def rgb(x, y):
            # 取一列平均值，滤掉面板的 RGB565 抖色。
            return tuple(sum(rows[j][3 * x + c] for j in range(y - 2, y + 3)) // 5 for c in range(3))

        grip = rgb(233, 364)
        yolk = rgb(233, 193)
        if max(grip) < 65 and 65 < min(yolk) <= max(yolk) < 95:
            return 'idle'
        r, g, b = grip
        if r > 2 * g and g > b and yolk[0] > 180 and yolk[1] < 150:
            return 'error'
        if yolk[0] > 220 and yolk[1] > 180 and yolk[2] < 130:
            if r > 2 * g and b > g:
                return 'working'
            if r > g > 150 and b < 90 and rgb(359, 320)[2] < 90:  # 黄色锅铲
                return 'waiting'
            if g > max(r, b) and rgb(240, 249)[1] < 120:  # 蛋白上的葱花
                return 'done'
        return None

    def run(*args):
        return json.loads(subprocess.check_output([*cli, *args], env=env, timeout=5))

    def until(fn, what, seconds=6):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            for i, p in enumerate(processes):
                if p.poll() not in (None, 0):
                    lines = p.stderr.read().decode(errors='replace').splitlines()
                    errors = [line if line.startswith('host: stack overflow') else line.split(':', 1)[0]
                              for line in lines if 'Error:' in line or 'Exception:' in line or line.startswith('host: stack overflow')]
                    raise RuntimeError(f'子进程 {i} 退出 {p.returncode}：{what} {errors[-1:]}')
            if fn():
                return
            time.sleep(.25)
        raise TimeoutError(what)

    try:
        sim = spawn('bin/figos', 'sim', 'agentlamp', '--link', '--headless', '--out', str(home / 'out'))
        until(sock.exists, '启动模拟器', 30)
        time.sleep(1.1)
        dev('console link pair')
        time.sleep(1.2)
        dev('expect screen pair')
        pair = spawn(*cli, 'pair', '127.0.0.1:7790', '--yes')
        time.sleep(1.5)
        dev('drag 233 400 233 120 0.3')
        time.sleep(1)
        dev('tap 233 340')
        time.sleep(.4)
        for _ in range(2):
            dev('drag 233 380 233 60 0.3')
            time.sleep(.8)
        dev('tap 233 440')
        until(lambda: pair.poll() == 0, '配对')
        print('配对成功')
        spawn(*cli, 'serve')
        time.sleep(1.8)
        dev('open agentlamp')
        time.sleep(1)
        until(lambda: any(x['connected'] for x in run('status')['devices']), '建立 Link 会话', 16)
        for state, word in [('working', '运行中'), ('waiting', '待确认'), ('error', '出错'), ('done', '已完成')]:
            result = run('report', state, '--agent', 'Test', '--session', 'test')
            assert result['state']['state'] == state
            until(lambda: pan_state() == state, state)
            print(state, word)
            if state == 'waiting':
                dev('tap 233 233')
                time.sleep(.4)
                assert run('status')['state']['state'] == 'waiting'
            if state in ('done', 'error'):
                dev('tap 233 233')
                until(lambda: run('status')['state']['state'] == 'idle', '点按回传')
                until(lambda: pan_state() == 'idle' and dev('expect no-text Test', False), '恢复待机')
        print('Link E2E PASS')
    finally:
        for p in reversed(processes):
            if p.poll() is None:
                if p == sim and sock.exists():
                    dev('quit', False)
                else:
                    p.terminate()
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(dir='tools/host/build', prefix='lamp-') as d:
        run_test(Path(d).resolve())

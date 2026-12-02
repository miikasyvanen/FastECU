#!/usr/bin/env python3
"""Exercise the real MXE deployment script with fake build tools, not a native build."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    d = Path(d)
    project = d / 'project'
    (project / 'deployment').mkdir(parents=True)
    for p in ['file_actions.h', 'FastECU.pro', 'LICENSE', 'deployment/build_windows.sh']:
        shutil.copyfile(ROOT / p, project / p)
    shutil.copytree(ROOT / 'serial_port/j2534_bridge', project / 'serial_port/j2534_bridge')
    mxe = d / 'mxe'
    tools = mxe / 'usr/bin'
    tools.mkdir(parents=True)
    log = d / 'commands'
    env = {**os.environ, 'MOCK_LOG': str(log)}
    def exe(name, body):
        p = tools / name
        p.write_text('#!/bin/bash\nset -euo pipefail\n' + body + '\n')
        p.chmod(0o755)
    for target in ['i686-w64-mingw32.static', 'x86_64-w64-mingw32.static']:
        for qt in ['qmake-qt5', 'qt6-qmake']:
            exe(target + '-' + qt, 'echo qmake >> "$MOCK_LOG"')
        exe(target + '-strip', 'echo strip >> "$MOCK_LOG"')
        exe(target + '-objdump', 'if [ "$1" = -f ]; then echo "file format ${MOCK_PE:-pei-i386}"; else echo "DLL Name: KERNEL32.dll"; fi')
    exe('make', 'echo make >> "$MOCK_LOG"; printf "fake application" > FastECU.exe')
    exe('i686-w64-mingw32.static-g++', '''echo "$*" >> "$MOCK_LOG"
[[ "$1" = -std=c++17 ]]
while [ $# -gt 0 ]; do if [ "$1" = -o ]; then shift; printf "fake helper" > "$1"; exit 0; fi; shift; done
exit 1''')
    script = project / 'deployment/build_windows.sh'
    dist = project / 'deployment/dist'
    count = 0
    def run(*args, expected=0, extra_env=None):
        global count
        result = subprocess.run(['bash', str(script), *args, str(mxe)], env={**env, **(extra_env or {})}, capture_output=True, text=True)
        assert (result.returncode == 0) == (expected == 0), (args, result.stdout, result.stderr)
        count += 1
    run('qt6', '32')
    assert len(list(dist.glob('*win32-qt6.exe'))) == 1 and not list(dist.glob('*j2534'))
    run('qt6', '64')
    assert len(list(dist.glob('*win64-qt6.exe'))) == 1 and not list(dist.glob('*j2534'))
    assert '-std=c++17' not in log.read_text()
    run('32', '--j2534-bridge', expected=1)
    run('qt6', '64', '--j2534-bridge')
    bundle = next(dist.glob('*win64-qt6-j2534'))
    assert (bundle/'FastECU.exe').read_bytes() == b'fake application'
    assert (bundle/'j2534_bridge/j2534_bridge_host.exe').read_bytes() == b'fake helper'
    assert (bundle/'LICENSE').read_bytes() == (ROOT/'LICENSE').read_bytes()
    run('qt5', '64', '--j2534-bridge')
    assert next(dist.glob('*win64-qt5-j2534')).is_dir()
    run('qt6', '64', '--j2534-bridge', expected=1, extra_env={'MOCK_PE':'pei-x86-64'})
    (tools/'i686-w64-mingw32.static-g++').unlink()
    run('64', '--j2534-bridge', expected=1)
    print(f'{count}/{count} mocked MXE build/packaging scenarios PASS')

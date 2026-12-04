#!/usr/bin/env python3
"""Smoke-test all four packages on a modern Windows runner, not a Win7 VM."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import release_assets


def clean_environment():
    # Windows environment names are case-insensitive; a dict copy is not.
    env = {key.upper(): value for key, value in os.environ.items()}
    for key in ('QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QML2_IMPORT_PATH',
                'QML_IMPORT_PATH', 'QTDIR'):
        env.pop(key, None)
    if not env.get('SYSTEMROOT'):
        raise RuntimeError('Windows SystemRoot is missing from the environment')
    root = Path(env['SYSTEMROOT'])
    env['PATH'] = os.pathsep.join(str(p) for p in (root / 'System32', root))
    env['QT_QPA_PLATFORM'] = 'windows'
    return env


def run(exe, args, expected, cwd, env, timeout):
    result = subprocess.run([str(exe), *args], cwd=cwd, env=env,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=timeout, text=True, errors='replace')
    print(result.stdout, end='')
    if result.returncode != expected:
        raise RuntimeError(f'{exe.name}: expected exit {expected}, got {result.returncode}')


def smoke(directory):
    version = release_assets.version()
    paths = {(qt, arch): directory / f'FastECU-{version}-win{arch}-qt{qt}.zip'
             for qt in ('5', '6') for arch in ('32', '64')}
    if set(directory.iterdir()) != set(paths.values()):
        raise ValueError('Expected exactly four Windows ZIP packages')
    env = clean_environment()
    for (qt, arch), path in paths.items():
        release_assets.verify_windows(path, arch)
        with tempfile.TemporaryDirectory(prefix='fastecu-smoke-') as tmp:
            stage = Path(tmp)
            with zipfile.ZipFile(path) as archive:
                archive.extractall(stage)
            run(stage / 'FastECU.exe', ['--help'], 0, stage, env, 60)
            if arch == '64':
                run(stage / 'j2534_bridge/j2534_bridge_host.exe', [], 1, stage, env, 30)
        print(f'PASS: Qt {qt} Windows x{arch} portable startup', flush=True)
    print('Windows 7 VM and ECU hardware tests: NOT_RUN.', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    if os.name != 'nt':
        parser.error('This smoke test requires Windows')
    smoke(args.directory.resolve())

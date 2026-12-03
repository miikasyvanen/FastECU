#!/usr/bin/env python3
"""Run the shipped Hitachi regression tests without opening an ECU."""
import argparse
from pathlib import Path
import subprocess
import sys

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--no-sanitizers', action='store_true')
    p.add_argument('--bin', type=Path, help='Optional valid ROM; opened read-only')
    a = p.parse_args()
    base = Path(__file__).resolve().parent
    root = base.parents[1]
    for name in ('checksum', 'read', 'write', 'conditions', 'reply', 'receive', 'save', 'window', 'pending_policy', 'admission'):
        cmd = [sys.executable, str(base / f'test_hitachi_{name}_prewrite.py'), str(root)]
        if a.no_sanitizers:
            cmd.append('--no-sanitizers')
        if name in ('checksum', 'read') and a.bin:
            cmd += ['--bin', str(a.bin.resolve())]
        subprocess.run(cmd, check=True)
    print('PASS: all shipped Hitachi source regression suites')

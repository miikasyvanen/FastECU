#!/usr/bin/env python3
"""Optional real-ROM differential test against the operator-supplied table-finder JAR.
Usage: python tests/test_denso_table_finder.py A8DH200O.bin /path/to/table-finder/lib
The original discovery code runs in the JAR; the probe bypasses the unrelated
CAN handler and only supplies the known calibration identity. No JAR is bundled.
"""
from pathlib import Path
from collections import Counter
import hashlib
import os
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]

def records(lines, java):
    if java:
        lines = lines[lines.index('data\tx\ty\tnx\tny\tstorage\tmult\tadd')+1:]
    result = Counter()
    for line in lines:
        data, x, y, nx, ny, storage, mult, add = line.split('\t')
        kind = {'FLOAT': 1, 'UINT8': 2, 'UINT16': 3}[storage] if java else int(storage)
        result[(int(data, 16), int(x, 16), int(y, 16), int(nx), int(ny), kind,
                struct.pack('>f', float(mult)), struct.pack('>f', float(add)))] += 1
    return result

def main():
    if len(sys.argv) != 3:
        print(__doc__.strip())
        return 2
    rom, jars = (Path(arg).resolve() for arg in sys.argv[1:])
    before = hashlib.sha256(rom.read_bytes()).hexdigest()
    if not (jars / 'table-finder-0.1.alpha-SNAPSHOT.jar').is_file():
        raise SystemExit('Original table-finder JAR missing')
    with tempfile.TemporaryDirectory() as work:
        tmp = Path(work)
        cp = str(jars / '*')
        subprocess.run(['javac', '-cp', cp, '-d', work, str(ROOT / 'tests/reference/Probe.java')], check=True)
        java = subprocess.run(['java', '-cp', work + os.pathsep + cp, 'Probe', str(rom)], cwd=work, check=True, capture_output=True, text=True)
        exe = tmp / ('denso_scan.exe' if os.name == 'nt' else 'denso_scan')
        subprocess.run(['g++', '-std=c++11', '-O2', '-I', str(ROOT), str(ROOT / 'tests/reference/denso_scan.cpp'), '-o', str(exe)], check=True)
        cpp = subprocess.run([str(exe), str(rom)], check=True, capture_output=True, text=True)
        expected, actual = records(java.stdout.splitlines(), True), records(cpp.stdout.splitlines(), False)
        assert expected == actual, (expected - actual, actual - expected)
        assert sum(actual.values()) == 648
        assert hashlib.sha256(rom.read_bytes()).hexdigest() == before
        print(java.stderr.strip())
        print(cpp.stderr.strip())
        print(f'PASS: {sum(actual.values())} geometries, types and IEEE float32 conversion coefficients; SHA-256={before}')
    return 0

if __name__ == '__main__':
    sys.exit(main())

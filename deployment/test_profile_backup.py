#!/usr/bin/env python3
"""Run the actual deployment backup functions with temporary POSIX files.
cygpath is replaced only for the test. No build or real profile is touched.
"""
from pathlib import Path
import subprocess
import tempfile
import sys

script = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).with_name('build_win64_msys2.sh')
source = script.read_text()
start = source.index('    LEGACY_RECORD=')
end = source.index('    # Default: clean rebuild.', start)
functions = source[start:end]
assert 'preserve_legacy_runtime\n            preserve_legacy_build\n            rm -rf -- "$BUILD" "$DIST"' in source
assert 'preserve_legacy_runtime\n    rm -rf -- "$DIST"' in source
assert ': > "$RUNTIME/build.txt"' not in source
assert 'cp -a "$SRC/config" "$RUNTIME/config"' not in source
assert 'cp -- "$LEGACY_RECORD" "$RUNTIME/legacy-profile.txt"' in source

with tempfile.TemporaryDirectory(prefix='FastECU backup test ') as temp:
    deploy = Path(temp)
    dist = deploy/'dist/FastECU-PR04-05-win64-qt6'
    build = deploy/'build/win64-qt6-ucrt64-pr04-05'
    record = deploy/'legacy-runtime-profile.txt'
    checks = 0
    def check(value):
        global checks
        checks += 1
        assert value, f'check {checks}'
    def run(commands):
        subprocess.run(['bash','-euc', '''
DEPLOY="$1"; DIST="$2"; BUILD="$3"
cygpath() { [[ "$1" == -m ]] && printf '%s\\n' "$(realpath -m -- "$2")"; }
'''+functions+'\n'+commands, 'test', str(deploy),str(dist),str(build)],check=True,capture_output=True,text=True)
    def file(path, data):
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text(data)
    file(dist/'runtime/build.txt','')
    file(dist/'runtime/config/fastecu.cfg','portable cfg')
    file(dist/'runtime/config/logger.cfg','portable logger')
    file(dist/'runtime/calibrations/test.bin','rom fixture')
    file(build/'release/config/fastecu.cfg','build cfg')
    file(build/'release/datalogs/test.csv','log fixture')
    run('preserve_legacy_runtime; preserve_legacy_build; rm -rf -- "$BUILD" "$DIST"')
    lines=record.read_text().splitlines();saved=Path(lines[0]);old=Path(lines[1])
    check(old==dist/'runtime');check(saved.is_dir());check(not dist.exists());check(not build.exists())
    check((saved/'config/fastecu.cfg').read_text()=='portable cfg')
    check((saved/'config/logger.cfg').read_text()=='portable logger')
    check((saved/'calibrations/test.bin').read_text()=='rom fixture')
    backups=list((deploy/'legacy-runtime-backups').glob('profile-*'))
    check(len(backups)==2)
    build_backups=[p/'preserved/release' for p in backups if (p/'preserved/release/config/fastecu.cfg').is_file()]
    check(len(build_backups)==1);check((build_backups[0]/'datalogs/test.csv').read_text()=='log fixture')
    # Subsequent clean/deploy-only runs must retain the old record and backups.
    file(dist/'runtime/FastECU.exe','new generated file')
    run('preserve_legacy_runtime; preserve_legacy_build; rm -rf -- "$BUILD" "$DIST"')
    check(record.read_text().splitlines()==lines);check(saved.is_dir());check(len(list((deploy/'legacy-runtime-backups').glob('profile-*')))==2)
    # A standalone build-tree profile is recoverable when no distribution exists.
    record.unlink();file(build/'config/fastecu.cfg','build only')
    run('preserve_legacy_build; rm -rf -- "$BUILD"')
    lines=record.read_text().splitlines();check(Path(lines[1])==build);check((Path(lines[0])/'config/fastecu.cfg').read_text()=='build only')
    # A newly staged distribution without the legacy marker is not a profile.
    file(dist/'runtime/FastECU.exe','new binary');run('preserve_legacy_runtime')
    check((dist/'runtime/FastECU.exe').is_file());check(record.read_text().splitlines()==lines)
    # Even a manually removed legacy marker must not permit deletion of a profile.
    file(dist/'runtime/config/fastecu.cfg','unmarked legacy cfg')
    run('preserve_legacy_runtime; rm -rf -- "$DIST"')
    lines=record.read_text().splitlines();check((Path(lines[0])/'config/fastecu.cfg').read_text()=='unmarked legacy cfg');check(not dist.exists())
    # A missing settings file must not cause loss of residual user data.
    old_record=record.read_text()
    file(dist/'runtime/definitions/custom.xml','definition fixture')
    file(dist/'runtime/calibrations/.saved.bin','hidden ROM fixture')
    file(build/'release/datalogs/recovery.csv','log fixture')
    run('preserve_legacy_runtime; preserve_legacy_build; rm -rf -- "$DIST" "$BUILD"')
    check(record.read_text()==old_record);check(not dist.exists());check(not build.exists())
    backups=list((deploy/'legacy-runtime-backups').glob('profile-*'))
    check(sum((p/'preserved/runtime/definitions/custom.xml').is_file() for p in backups)==1)
    check(sum((p/'preserved/runtime/calibrations/.saved.bin').is_file() for p in backups)==1)
    check(sum((p/'preserved/release/datalogs/recovery.csv').is_file() for p in backups)==1)
    # Preserve logger-only state too; the valid prior import record remains.
    file(dist/'runtime/config/logger.cfg','logger-only fixture')
    run('preserve_legacy_runtime; rm -rf -- "$DIST"')
    check(record.read_text()==old_record)
    check(sum((p/'preserved/runtime/config/logger.cfg').is_file() for p in (deploy/'legacy-runtime-backups').glob('profile-*'))==2)
    print(f'PASS {checks} real temporary-filesystem deployment backup assertions')

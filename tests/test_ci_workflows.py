#!/usr/bin/env python3
"""Exercise the CI/release event contract, MXE checks and portable smoke logic."""
import hashlib
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import yaml

ROOT = Path(__file__).resolve().parents[1]
WORKFLOWS = ROOT / '.github/workflows'
CI = yaml.load((WORKFLOWS / 'ci.yml').read_text(), Loader=yaml.BaseLoader)
RELEASE = yaml.load((WORKFLOWS / 'release.yml').read_text(), Loader=yaml.BaseLoader)
INSTALL = ROOT / 'deployment/ci/install_mxe.sh'
sys.path.insert(0, str(ROOT / 'deployment/ci'))
import smoke_windows
from test_release_assets import pe


class WorkflowTest(unittest.TestCase):
    def test_only_two_workflows_and_pr_triggers(self):
        self.assertEqual({p.name for p in WORKFLOWS.glob('*.yml')}, {'ci.yml', 'release.yml'})
        self.assertEqual(set(CI['on']), {'pull_request', 'workflow_call'})
        self.assertEqual(set(CI['on']['pull_request']['types']), {'opened', 'synchronize', 'reopened'})
        self.assertEqual(set(RELEASE['on']), {'push', 'workflow_dispatch'})
        self.assertEqual(RELEASE['on']['push'], {'tags': ['[0-9]*', 'mxe-test-*']})

    def test_pr_tests_not_application_build(self):
        text = '\n'.join(s.get('run', '') for job in CI['jobs'].values() for s in job['steps'])
        for term in ('FastECU.pro', './FastECU', 'build_windows', 'install_mxe', 'vcpkg install'):
            self.assertNotIn(term, text)
        for term in ('tests/user_paths_test.pro', 'tests/ecu_logger/xml_test.pro',
                     'test_release_assets.py', 'test_generate_release_notes.py', 'test_ci_workflows.py'):
            self.assertIn(term, text)
        self.assertEqual(CI['permissions'], {'contents': 'read'})

    def test_mxe_matrix_fixed_path_and_four_targets(self):
        win = RELEASE['jobs']['windows']
        self.assertEqual(win['container']['image'], 'fedora:44')
        self.assertEqual(win['env']['MXE_DIR'], '/home/miika/.mxe')
        self.assertEqual(set(win['needs']), {'metadata', 'checks'})
        self.assertEqual(win['strategy'], {'fail-fast': 'false',
                         'matrix': {'qt': ['5', '6'], 'arch': ['32', '64']}})
        self.assertEqual(win['env']['QT_MAJOR'], '${{ matrix.qt }}')
        self.assertEqual(win['env']['ARCH'], '${{ matrix.arch }}')
        self.assertNotIn('max-parallel', win['strategy'])
        steps = win['steps']
        checkout = next(i for i, step in enumerate(steps)
                        if 'actions/checkout@' in step.get('uses', ''))
        trust = next(i for i, step in enumerate(steps)
                     if step.get('name') == 'Trust checked-out workspace inside Fedora container')
        prepare = next(i for i, step in enumerate(steps)
                       if step.get('name') == 'Prepare exact versioned source')
        self.assertLess(checkout, trust)
        self.assertLess(trust, prepare)
        self.assertEqual(steps[trust]['run'],
                         'git config --global --add safe.directory "$GITHUB_WORKSPACE"')
        self.assertEqual(sum('bash deployment/ci/install_mxe.sh' in s.get('run', '') for s in steps), 1)
        script = next(s['run'] for s in steps if 'deployment/build_windows.sh' in s.get('run', ''))
        self.assertNotIn('for qt in', script)
        self.assertNotIn('for arch in', script)
        self.assertIn('export JOBS=$(nproc)', script)
        self.assertIn('qt="$QT_MAJOR"', script)
        self.assertIn('arch="$ARCH"', script)
        self.assertIn('if [[ "$arch" == 64 ]]; then args+=(--j2534-bridge); fi', script)
        self.assertIn('windows "$arch" --qt "$qt"', script)
        upload = steps[-1]['with']
        self.assertEqual(upload['name'], 'release-windows-qt${{ matrix.qt }}-x${{ matrix.arch }}')
        self.assertEqual(upload['path'], 'deployment/dist/FastECU-${{ needs.metadata.outputs.version }}-win${{ matrix.arch }}-qt${{ matrix.qt }}.zip')
        self.assertEqual(upload['if-no-files-found'], 'error')
        dependencies = next(s['run'] for s in steps if s.get('name') == 'Install Fedora host dependencies')
        self.assertIn('pcre2-utf16', dependencies)
        self.assertIn('https://github.com/miikasyvanen/FastECU-SDK/releases/download/1.0.0', INSTALL.read_text())
        self.assertNotIn('vcpkg', str(RELEASE))

    def test_publish_requires_smoke_and_all_linux_jobs(self):
        jobs = RELEASE['jobs']
        # Every downstream job explicitly requires all its direct dependencies.
        for name in ('checks', 'windows', 'windows_smoke', 'appimage', 'flatpak', 'verify'):
            deps = jobs[name]['needs']
            if isinstance(deps, str):
                deps = [deps]
            expected = "${{ !cancelled() && " + " && ".join(
                f"needs.{dep}.result == 'success'" for dep in deps) + " }}"
            self.assertEqual(jobs[name]['if'], expected, name)
        for name in ('windows', 'appimage', 'flatpak'):
            self.assertEqual(set(jobs[name]['needs']), {'metadata', 'checks'})
        self.assertEqual(RELEASE['permissions'], {'contents': 'read'})
        self.assertEqual(jobs['appimage']['strategy']['matrix']['include'], [
            {'arch': 'x86_64', 'runner': 'ubuntu-24.04'},
            {'arch': 'aarch64', 'runner': 'ubuntu-24.04-arm'}])
        self.assertEqual(jobs['appimage']['env']['QT_VERSION'], '6.9.3')
        self.assertEqual(set(jobs['windows_smoke']['needs']), {'metadata', 'windows'})
        self.assertEqual(jobs['windows_smoke']['runs-on'], 'windows-2025')
        download = next(s['with'] for s in jobs['windows_smoke']['steps']
                        if 'actions/download-artifact@' in s.get('uses', ''))
        self.assertEqual(download, {'pattern': 'release-windows-*',
                         'path': 'windows-packages', 'merge-multiple': 'true'})
        self.assertEqual(set(jobs['verify']['needs']), {'metadata', 'windows', 'windows_smoke', 'appimage', 'flatpak'})
        self.assertEqual(set(jobs['publish']['needs']), {'metadata', 'verify'})
        self.assertEqual(jobs['publish']['if'], "${{ !cancelled() && needs.metadata.result == 'success' && needs.verify.result == 'success' && needs.metadata.outputs.mode == 'release' && ((github.event_name == 'push' && github.ref_type == 'tag') || (github.event_name == 'workflow_dispatch' && github.ref_type == 'branch' && inputs.mode == 'Build and create Draft release')) }}")
        self.assertEqual(jobs['publish']['permissions'], {'contents': 'write'})
        script = jobs['publish']['steps'][-1]['run']
        self.assertIn('--notes-file RELEASE_NOTES.md', script)
        self.assertIn('--verify-tag --draft', script)
        self.assertIn('publish-ready', script)
        self.assertIn('args+=(--branch "$GITHUB_REF" --base "$GITHUB_SHA")', script)
        self.assertLess(script.index('release_assets.py verify'), script.index('publish-ready'))
        self.assertLess(script.index('publish-ready'), script.index('gh release create'))
        self.assertIn('release_assets.py verify', script)
        self.assertEqual(jobs['publish']['concurrency']['group'], 'publish-${{ needs.metadata.outputs.version }}')
        self.assertNotIn('generate_release_notes.py', script)

    def test_notes_generated_and_retained_in_both_modes(self):
        jobs = RELEASE['jobs']
        verify = jobs['verify']
        self.assertEqual(verify['steps'][0]['with']['fetch-depth'], '0')
        self.assertNotIn('permissions', verify)  # Inherits read-only token.
        steps = [s for s in verify['steps'] if s.get('name') != 'Prepare exact versioned source']
        self.assertEqual(steps[1]['with'], {'pattern': 'release-*',
                         'path': 'release-assets', 'merge-multiple': 'true'})
        self.assertIn('release_assets.py verify', steps[2]['run'])
        self.assertIn('--auto-previous-release --output RELEASE_NOTES.md', steps[3]['run'])
        self.assertIn('${{ github.token }}', steps[3]['env']['GH_TOKEN'])
        self.assertEqual(steps[4]['with'], {'name': 'release_notes',
                         'path': 'RELEASE_NOTES.md', 'if-no-files-found': 'error'})
        self.assertEqual(jobs['publish']['steps'][-2]['with'],
                         {'name': 'release_notes', 'path': '.'})
        self.assertEqual([name for name, job in jobs.items()
                          if job.get('permissions', {}).get('contents') == 'write'], ['publish'])

    def test_release_notes_include_downloads_and_compatibility(self):
        step = next(s for s in RELEASE['jobs']['verify']['steps']
                    if s.get('name') == 'Generate release notes')
        script = step['run']
        append = script[script.index("cat >> RELEASE_NOTES.md <<'NOTES'"):]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'RELEASE_NOTES.md'
            original = '# FastECU release notes\n\n- Existing change ([abc](https://example.invalid/commit/abc))\n'
            path.write_text(original, encoding='utf-8')
            result = subprocess.run(['bash', '-e', '-o', 'pipefail', '-c', append],
                                    cwd=tmp, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            rendered = path.read_text(encoding='utf-8')

        self.assertTrue(rendered.startswith(original))
        self.assertEqual(rendered.count('## Downloads\n'), 1)
        self.assertEqual(rendered.count('### Compatibility Notes\n'), 1)
        self.assertEqual(rendered.count('## Build validation\n'), 1)
        self.assertLess(rendered.index('## Downloads'), rendered.index('### Compatibility Notes'))
        self.assertLess(rendered.index('### Compatibility Notes'), rendered.index('## Build validation'))
        rows = [line for line in rendered.splitlines() if line.startswith('| ')]
        self.assertEqual(rows, [
            '| Platform | Binary Architecture | Framework / Format |',
            '| --- | --- | --- |',
            '| Windows 7/10/11 (Legacy) | x86 | Qt 5.15.19 |',
            '| Windows 7/10/11 (Legacy) | x64 | Qt 5.15.19 |',
            '| Windows 10 (1809+)/11 | x86 | Qt 6.12.0 |',
            '| Windows 10 (1809+)/11 | x64 | Qt 6.12.0 |',
            '| Linux | x86_64 | AppImage |',
            '| Linux | aarch64 | AppImage |',
            '| Linux | x86_64 | Flatpak build manifest |',
        ])
        for phrase in (
            'Windows 10 version 1809 or later and Windows 11 on x86_64',
            'x86 (32-bit) Windows architecture is not officially supported by Qt 6.12',
            'portable startup tests on a modern 64-bit Windows runner',
            'Both Windows x64 packages include the x86 J2534 bridge helper',
            'Windows 7 compatibility and Qt 6 compatibility on native 32-bit Windows have not yet been verified',
            'build manifest, not a prebuilt Flatpak bundle',
            'https://doc.qt.io/qt-6.12/windows.html',
        ):
            self.assertIn(phrase, rendered)

    def test_browser_inputs_and_pinned_checkouts(self):
        inputs = RELEASE['on']['workflow_dispatch']['inputs']
        self.assertEqual(inputs['mode']['type'], 'choice')
        self.assertEqual(inputs['mode']['options'], ['Test build - no release',
                                                    'Build and create Draft release'])
        self.assertEqual(inputs['mode']['default'], 'Test build - no release')
        self.assertEqual(inputs['version']['type'], 'string')
        self.assertEqual(inputs['version']['default'], '')
        jobs = RELEASE['jobs']
        self.assertNotIn('prepare_release', jobs)
        self.assertEqual(jobs['metadata']['steps'][0]['with']['ref'], '${{ github.sha }}')
        self.assertEqual(jobs['checks']['with'], {
            'source_sha': '${{ needs.metadata.outputs.sha }}',
            'version': '${{ needs.metadata.outputs.version }}'})
        self.assertEqual(CI['on']['workflow_call']['inputs']['source_sha']['type'], 'string')
        self.assertEqual(CI['on']['workflow_call']['inputs']['version']['type'], 'string')
        self.assertEqual(CI['jobs']['linux-qt5']['steps'][0]['with']['ref'], '${{ github.sha }}')
        for name in ('windows', 'windows_smoke', 'appimage', 'flatpak', 'verify', 'publish'):
            steps = jobs[name]['steps']
            checkout = next(s['with'] for s in steps if 'actions/checkout@' in s.get('uses', ''))
            self.assertEqual(checkout['ref'], '${{ github.sha }}')
            self.assertEqual(checkout['persist-credentials'], 'true' if name == 'publish' else 'false')
            prepare = next(s for s in steps if s.get('name') == 'Prepare exact versioned source')
            self.assertEqual(prepare['env'], {
                'BUILD_VERSION': '${{ needs.metadata.outputs.version }}',
                'SOURCE_SHA': '${{ needs.metadata.outputs.sha }}'})
            self.assertIn('--expected', prepare['run'])
            self.assertIn('metadata', jobs[name]['needs'])

    def gate(self, event, ref, mode='Test build - no release', requested=''):
        # Execute the actual metadata shell step in an isolated Git repository.
        # Neither the source checkout nor any network ref is touched.
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            root = tmp / 'source'
            root.mkdir()
            for name in ('file_actions.h', 'deployment/release_assets.py',
                         'deployment/ci/prepare_release.py'):
                target = root / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / name, target)
            def git(*args):
                subprocess.run(['git', '-C', str(root), *args], check=True,
                               stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
            git('init', '-b', 'candidate')
            git('add', '.')
            git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid',
                '-c', 'commit.gpgsign=false', 'commit', '-m', 'fixture')
            remote = tmp / 'remote.git'
            subprocess.run(['git', 'init', '--bare', str(remote)], check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
            git('remote', 'add', 'origin', str(remote))
            git('push', 'origin', 'HEAD:refs/heads/candidate')
            sha = subprocess.check_output(['git', '-C', str(root), 'rev-parse', 'HEAD'], text=True).strip()
            gh = tmp / 'gh'
            gh.write_text('#!/bin/sh\nprintf "[[]]\\n"\n')
            gh.chmod(0o755)
            out = tmp / 'output'
            env = dict(os.environ, GITHUB_EVENT_NAME=event, GITHUB_REF=ref,
                       GITHUB_REF_TYPE={'heads': 'branch', 'tags': 'tag'}[ref.split('/')[1]],
                       GITHUB_REF_NAME=ref.split('/', 2)[2], GITHUB_OUTPUT=str(out), GITHUB_SHA=sha,
                       MANUAL_MODE=mode, REQUESTED_VERSION=requested,
                       GITHUB_REPOSITORY='fixture/repo', PATH=str(tmp) + os.pathsep + os.environ['PATH'])
            script = RELEASE['jobs']['metadata']['steps'][-1]['run']
            result = subprocess.run(['bash', '-e', '-o', 'pipefail', '-c', script],
                                    cwd=root, env=env, text=True, capture_output=True)
            return result, out.read_text() if out.exists() else ''

    def test_real_version_tag(self):
        version = smoke_windows.release_assets.version()
        p, out = self.gate('push', f'refs/tags/{version}')
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertIn('mode=release\n', out)
        self.assertIn(f'value={version}\n', out)

    def test_explicit_full_validation_never_publishes(self):
        version = smoke_windows.release_assets.version()
        for event, ref, requested in [('push', 'refs/tags/mxe-test-01', ''),
                                     ('workflow_dispatch', 'refs/heads/candidate', ''),
                                     ('workflow_dispatch', 'refs/heads/candidate', '1.2.3-beta.42')]:
            p, out = self.gate(event, ref, requested=requested)
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertIn('mode=test\n', out)
            self.assertIn(f'value={requested or version}\n', out)
            self.assertNotIn('mode=release', out)

    def test_manual_draft_uses_requested_or_current_version(self):
        mode = 'Build and create Draft release'
        branch = 'refs/heads/candidate'
        version = smoke_windows.release_assets.version()
        for requested in ('', version, '1.2.3-beta.42'):
            p, out = self.gate('workflow_dispatch', branch, mode, requested)
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertIn('mode=release\n', out)
            self.assertIn(f'value={requested or version}\n', out)
            self.assertRegex(out, r'sha=[a-f0-9]{40}\n')

    def test_manual_rejects_bad_versions_refs_and_modes(self):
        for mode in ('Test build - no release', 'Build and create Draft release'):
            for value in ('v1.2.3', '1.2.3/evil', '1.2.3\nmode=release'):
                self.assertNotEqual(self.gate('workflow_dispatch', 'refs/heads/candidate', mode, value)[0].returncode, 0)
            self.assertNotEqual(self.gate('workflow_dispatch', 'refs/tags/1.2.3', mode)[0].returncode, 0)
        self.assertNotEqual(self.gate('workflow_dispatch', 'refs/heads/candidate', mode='unexpected')[0].returncode, 0)
        self.assertNotEqual(self.gate('workflow_dispatch', 'refs/heads/missing', 'Build and create Draft release')[0].returncode, 0)

    def test_reject_other_refs(self):
        for event, ref in [('push', 'refs/tags/0.0.0'), ('push', 'refs/heads/develop'),
                           ('push', 'refs/tags/sdk-prepare-1'), ('pull_request', 'refs/tags/mxe-test-1')]:
            self.assertNotEqual(self.gate(event, ref)[0].returncode, 0)


class MxeSdkTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.bin = self.root / 'usr/bin'
        self.bin.mkdir(parents=True)
        for target in ('i686-w64-mingw32.static', 'x86_64-w64-mingw32.static'):
            self.tool(target + '-g++', f'if [[ "$1" == -dumpmachine ]]; then echo {target}; else echo fixture; fi')
            self.tool(target + '-objdump', 'exit 0')
            self.tool(target + '-strip', 'exit 0')
            self.tool(target + '-qmake-qt5', 'echo 5.15.19')
            self.tool(target + '-qt6-qmake', 'echo 6.12.0')

    def tool(self, name, body):
        path = self.bin / name
        path.write_text('#!/bin/bash\n' + body + '\n')
        path.chmod(0o755)

    def invoke(self, function, *args):
        return subprocess.run(['bash', '-c', 'source "$1"; shift; "$@"', 'bash', str(INSTALL), function, *map(str, args)],
                              capture_output=True, text=True)

    def test_all_four_qmakes(self):
        p = self.invoke('check_sdk', self.root)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(p.stdout.count('PASS:'), 4)

    def test_missing_legacy_x64(self):
        (self.bin / 'x86_64-w64-mingw32.static-qmake-qt5').unlink()
        p = self.invoke('check_sdk', self.root)
        self.assertNotEqual(p.returncode, 0)
        self.assertIn('Missing MXE qmake', p.stderr)

    def test_wrong_qt_version(self):
        self.tool('i686-w64-mingw32.static-qt6-qmake', 'echo 6.12.1')
        self.assertNotEqual(self.invoke('check_sdk', self.root).returncode, 0)

    def test_wrong_architecture(self):
        self.tool('i686-w64-mingw32.static-g++', 'echo x86_64-w64-mingw32')
        self.assertNotEqual(self.invoke('check_sdk', self.root).returncode, 0)

    def test_archive_and_checksum(self):
        archive = self.root / 'mxe-sdk.tar.gz'
        archive.write_bytes(b'fixture')
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        sums = self.root / 'SHA256SUMS'
        sums.write_text(f'{digest}  mxe-sdk.tar.gz\n')
        p = self.invoke('verify_archive', self.root, digest)
        self.assertEqual(p.returncode, 0, p.stderr)
        archive.write_bytes(b'corrupted')
        self.assertNotEqual(self.invoke('verify_archive', self.root, digest).returncode, 0)
        sums.write_text(f'{digest}  other-file\n')
        self.assertNotEqual(self.invoke('verify_archive', self.root, digest).returncode, 0)


class WindowsSmokeTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.version = smoke_windows.release_assets.version()
        for qt in ('5', '6'):
            for arch in ('32', '64'):
                path = self.root / f'FastECU-{self.version}-win{arch}-qt{qt}.zip'
                with zipfile.ZipFile(path, 'w') as archive:
                    archive.writestr('FastECU.exe', pe(arch))
                    archive.writestr('LICENSE', 'fixture')
                    if arch == '64':
                        archive.writestr('j2534_bridge/j2534_bridge_host.exe', pe('32'))

    def test_smoke_all_four_and_helpers(self):
        calls = []
        def run(exe, args, expected, cwd, env, timeout):
            self.assertTrue(exe.is_file())
            self.assertNotIn('QT_PLUGIN_PATH', env)
            self.assertNotIn('untrusted', env['PATH'])
            calls.append((exe.name, args, expected))
        with patch.dict(os.environ, {'SYSTEMROOT': 'C:/Windows', 'QT_PLUGIN_PATH': 'untrusted', 'PATH': 'untrusted'}), patch.object(smoke_windows, 'run', side_effect=run):
            smoke_windows.smoke(self.root)
        self.assertEqual(calls.count(('FastECU.exe', ['--help'], 0)), 4)
        self.assertEqual(calls.count(('j2534_bridge_host.exe', [], 1)), 2)

    def test_clean_environment_windows_key_casing(self):
        for key in ('SYSTEMROOT', 'SystemRoot'):
            with self.subTest(key=key), patch.dict(os.environ, {
                    key: 'D:/Windows', 'Path': 'untrusted',
                    'Qt_Plugin_Path': 'untrusted', 'Qml_Import_Path': 'untrusted'}, clear=True):
                env = smoke_windows.clean_environment()
                self.assertEqual(env['SYSTEMROOT'], 'D:/Windows')
                self.assertEqual(env['PATH'], os.pathsep.join(str(p) for p in
                                 (Path('D:/Windows/System32'), Path('D:/Windows'))))
                self.assertNotIn('QT_PLUGIN_PATH', env)
                self.assertNotIn('QML_IMPORT_PATH', env)
                self.assertEqual(env['QT_QPA_PLATFORM'], 'windows')

    def test_missing_system_root_rejected(self):
        with patch.dict(os.environ, {'PATH': 'untrusted'}, clear=True):
            with self.assertRaisesRegex(RuntimeError, 'SystemRoot'):
                smoke_windows.clean_environment()

    def test_missing_package_rejected(self):
        next(self.root.glob('*win32-qt5.zip')).unlink()
        with self.assertRaises(ValueError):
            smoke_windows.smoke(self.root)

    def test_loader_error_rejected(self):
        with patch.object(smoke_windows.subprocess, 'run', return_value=subprocess.CompletedProcess([], 1, 'loader failed')):
            with self.assertRaises(RuntimeError):
                smoke_windows.run(self.root/'app.exe', ['--help'], 0, self.root, {}, 60)


if __name__ == '__main__':
    unittest.main(verbosity=2)

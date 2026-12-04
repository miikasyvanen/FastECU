#!/usr/bin/env python3
"""Synthetic release packaging checks; does not compile or run Windows/Linux binaries."""
import contextlib
import io
import shutil
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'deployment'))
import release_assets as assets

VERSION = '0.1.0-beta.8'
REPO = 'reokov/FastECU'
STEM = f'FastECU-{VERSION}-'


def pe(arch):
    buf = bytearray(128)
    buf[:2] = b'MZ'
    struct.pack_into('<I', buf, 60, 64)
    buf[64:68] = b'PE\0\0'
    machine, magic = ((0x14c, 0x10b) if arch == '32' else (0x8664, 0x20b))
    struct.pack_into('<H', buf, 68, machine)
    struct.pack_into('<H', buf, 88, magic)
    return bytes(buf)


def appimage(machine):
    buf = bytearray(64)
    buf[:6] = b'\x7fELF\x02\x01'
    buf[8:11] = b'AI\x02'
    struct.pack_into('<H', buf, 18, machine)
    return bytes(buf)


class ReleaseAssetsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.dist = self.root / 'build'
        self.dist.mkdir()
        self.out = self.root / 'assets'
        self.out.mkdir()
        self.license = self.root / 'LICENSE'
        self.license.write_text('fixture license')
        (self.dist / (STEM + 'win32-qt6.exe')).write_bytes(pe('32'))
        self.bundle = self.dist / (STEM + 'win64-qt6-j2534')
        (self.bundle / 'j2534_bridge').mkdir(parents=True)
        (self.bundle / 'FastECU.exe').write_bytes(pe('64'))
        (self.bundle / 'LICENSE').write_text('fixture license')
        (self.bundle / 'j2534_bridge/j2534_bridge_host.exe').write_bytes(pe('32'))
        # Exercise the actual packager for each Qt version rather than renaming Qt 6 ZIPs.
        shutil.copyfile(self.dist / (STEM + 'win32-qt6.exe'), self.dist / (STEM + 'win32-qt5.exe'))
        shutil.copytree(self.bundle, self.dist / (STEM + 'win64-qt5-j2534'))
        for qt in ('5', '6'):
            for arch in ('32', '64'):
                path = assets.package_windows(self.dist, VERSION, arch, self.license, qt)
                path.rename(self.out / path.name)
        (self.out / (STEM + 'linux-x86_64.AppImage')).write_bytes(appimage(62))
        (self.out / (STEM + 'linux-aarch64.AppImage')).write_bytes(appimage(183))
        self.flatpak(REPO, VERSION)

    def flatpak(self, repo, tag):
        with zipfile.ZipFile(self.out / (STEM + 'linux-flatpak.zip'), 'w') as archive:
            archive.writestr(assets.MANIFEST, f'        url: https://github.com/{repo}.git\n        tag: {tag}\n')

    def test_exact_assets(self):
        with contextlib.redirect_stdout(io.StringIO()) as checksums:
            assets.verify_release(self.out, VERSION, REPO)
        self.assertEqual(len(checksums.getvalue().splitlines()), 7)

    def test_missing_asset(self):
        (self.out / (STEM + 'win32-qt6.zip')).unlink()
        with self.assertRaises(ValueError):
            assets.verify_release(self.out, VERSION, REPO)

    def test_missing_legacy_asset(self):
        (self.out / (STEM + 'win32-qt5.zip')).unlink()
        with self.assertRaises(ValueError):
            assets.verify_release(self.out, VERSION, REPO)

    def test_wrong_legacy_architecture(self):
        path = self.out / (STEM + 'win32-qt5.zip')
        with zipfile.ZipFile(path, 'w') as archive:
            archive.writestr('FastECU.exe', pe('64'))
            archive.writestr('LICENSE', 'fixture license')
        with self.assertRaises(ValueError):
            assets.verify_release(self.out, VERSION, REPO)

    def test_qt_argument_validation(self):
        with self.assertRaises(ValueError):
            assets.package_windows(self.dist, VERSION, '32', self.license, '7')

    def test_extra_asset(self):
        (self.out / 'extra').touch()
        with self.assertRaises(ValueError):
            assets.verify_release(self.out, VERSION, REPO)

    def test_wrong_win32_architecture(self):
        (self.dist / (STEM + 'win32-qt6.exe')).write_bytes(pe('64'))
        with self.assertRaises(ValueError):
            assets.package_windows(self.dist, VERSION, '32', self.license)

    def test_missing_helper(self):
        (self.bundle / 'j2534_bridge/j2534_bridge_host.exe').unlink()
        with self.assertRaises(FileNotFoundError):
            assets.package_windows(self.dist, VERSION, '64', self.license)

    def test_wrong_helper_architecture(self):
        (self.bundle / 'j2534_bridge/j2534_bridge_host.exe').write_bytes(pe('64'))
        with self.assertRaises(ValueError):
            assets.package_windows(self.dist, VERSION, '64', self.license)

    def test_wrong_appimage_architecture(self):
        (self.out / (STEM + 'linux-aarch64.AppImage')).write_bytes(appimage(62))
        with self.assertRaises(ValueError):
            assets.verify_release(self.out, VERSION, REPO)

    def test_wrong_flatpak_repository(self):
        self.flatpak('miikasyvanen/FastECU', VERSION)
        with self.assertRaises(ValueError):
            assets.verify_release(self.out, VERSION, REPO)

    def test_wrong_flatpak_tag(self):
        self.flatpak(REPO, '0.1.0-beta.7')
        with self.assertRaises(ValueError):
            assets.verify_release(self.out, VERSION, REPO)

    def test_version(self):
        header = self.root / 'file_actions.h'
        header.write_text(f'QString software_version = "{VERSION}";')
        self.assertEqual(assets.version(self.root), VERSION)
        header.write_text('QString software_version = "../../bad";')
        with self.assertRaises(ValueError):
            assets.version(self.root)


if __name__ == '__main__':
    unittest.main()

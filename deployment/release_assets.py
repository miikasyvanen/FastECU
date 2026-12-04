#!/usr/bin/env python3
"""Package and check the existing FastECU release layout (no network access)."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import zipfile

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = 'fi.fastecu.FastECU.yml'
VERSION_PATTERN = re.compile(r'[0-9]+\.[0-9]+\.[0-9]+(?:[.-][A-Za-z0-9]+)*')


def version(root=ROOT):
    matches = re.findall(r'\bsoftware_version\s*=\s*"([^"]+)"',
                         (root / 'file_actions.h').read_text())
    if len(matches) != 1 or not VERSION_PATTERN.fullmatch(matches[0]):
        raise ValueError('Expected one valid software_version in file_actions.h')
    return matches[0]


def check_pe(stream, arch):
    header = stream.read(64)
    if len(header) != 64 or header[:2] != b'MZ':
        raise ValueError('Missing DOS executable header')
    offset = struct.unpack_from('<I', header, 60)[0]
    if not 64 <= offset <= 1024 * 1024:
        raise ValueError('Invalid PE header offset')
    stream.seek(offset)
    pe = stream.read(26)
    machine, magic = ((0x14c, 0x10b) if arch == '32' else (0x8664, 0x20b))
    if (len(pe) != 26 or pe[:4] != b'PE\0\0' or
            struct.unpack_from('<H', pe, 4)[0] != machine or
            struct.unpack_from('<H', pe, 24)[0] != magic):
        raise ValueError(f'Expected Windows x{arch} PE executable')


def windows_members(arch):
    names = {'FastECU.exe', 'LICENSE'}
    if arch == '64':
        names.add('j2534_bridge/j2534_bridge_host.exe')
    return names


def verify_windows(path, arch):
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        if set(names) != windows_members(arch) or len(names) != len(set(names)):
            raise ValueError(f'Unexpected Windows archive contents: {path.name}')
        if archive.testzip() is not None:
            raise ValueError(f'ZIP CRC failure: {path.name}')
        with archive.open('FastECU.exe') as exe:
            check_pe(exe, arch)
        if not archive.read('LICENSE'):
            raise ValueError('Empty license')
        if arch == '64':
            with archive.open('j2534_bridge/j2534_bridge_host.exe') as helper:
                check_pe(helper, '32')


def package_windows(dist, release_version, arch, license_file, qt='6'):
    if qt not in ('5', '6'):
        raise ValueError('Expected Qt 5 or Qt 6')
    base = dist / f'FastECU-{release_version}-win{arch}-qt{qt}'
    bundle = base.with_name(base.name + '-j2534')
    files = {'FastECU.exe': Path(str(base) + '.exe'),
             'LICENSE': license_file}
    if arch == '64':
        files = {name: bundle / name for name in windows_members(arch)}
    out = Path(str(base) + '.zip')
    with zipfile.ZipFile(out, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
        for name, source in sorted(files.items()):
            archive.write(source, name)
    verify_windows(out, arch)
    return out


def verify_appimage(path, machine):
    with path.open('rb') as stream:
        header = stream.read(64)
    if (len(header) != 64 or header[:6] != b'\x7fELF\x02\x01' or
            header[8:11] != b'AI\x02' or struct.unpack_from('<H', header, 18)[0] != machine):
        raise ValueError(f'Unexpected AppImage header or architecture: {path.name}')


def verify_flatpak(path, repository, release_version):
    with zipfile.ZipFile(path) as archive:
        if archive.namelist() != [MANIFEST] or archive.testzip() is not None:
            raise ValueError('Invalid Flatpak manifest ZIP')
        manifest = archive.read(MANIFEST).decode('utf-8')
    urls = re.findall(r'^        url: (.+)$', manifest, re.M)
    tags = re.findall(r'^        tag: (.+)$', manifest, re.M)
    if urls != [f'https://github.com/{repository}.git'] or tags != [release_version]:
        raise ValueError('Flatpak manifest references a different repository or version')


def verify_release(dist, release_version, repository):
    stem = f'FastECU-{release_version}-'
    paths = {name: dist / (stem + name) for name in (
        'win32-qt5.zip', 'win64-qt5.zip',
        'win32-qt6.zip', 'win64-qt6.zip', 'linux-x86_64.AppImage',
        'linux-aarch64.AppImage', 'linux-flatpak.zip')}
    if set(dist.iterdir()) != set(paths.values()) or not all(p.is_file() for p in paths.values()):
        raise ValueError('Expected exactly seven release assets')
    for qt in ('5', '6'):
        for arch in ('32', '64'):
            verify_windows(paths[f'win{arch}-qt{qt}.zip'], arch)
    verify_appimage(paths['linux-x86_64.AppImage'], 62)
    verify_appimage(paths['linux-aarch64.AppImage'], 183)
    verify_flatpak(paths['linux-flatpak.zip'], repository, release_version)
    for path in sorted(paths.values()):
        with path.open('rb') as stream:
            digest = hashlib.file_digest(stream, 'sha256').hexdigest()
        print(f'{digest}  {path.name}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('version')
    win = commands.add_parser('windows')
    win.add_argument('arch', choices=('32', '64'))
    win.add_argument('--qt', choices=('5', '6'), default='6')
    verify = commands.add_parser('verify')
    verify.add_argument('directory', type=Path)
    verify.add_argument('repository')
    args = parser.parse_args()
    v = version()
    if args.command == 'version':
        print(v)
    elif args.command == 'windows':
        print(package_windows(ROOT / 'deployment/dist', v, args.arch, ROOT / 'LICENSE', args.qt))
    else:
        if not re.fullmatch(r'[A-Za-z0-9_-]+/[A-Za-z0-9_.-]+', args.repository):
            parser.error('Expected owner/repo')
        verify_release(args.directory, v, args.repository)


if __name__ == '__main__':
    main()

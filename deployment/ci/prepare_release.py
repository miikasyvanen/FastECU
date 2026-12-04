#!/usr/bin/env python3
"""Prepare immutable release sources; only the final publish job updates remote refs."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import release_assets

FIELD = re.compile(rb'(\bsoftware_version\s*=\s*")([^"]+)(")')


def git_bytes(root, *args, data=None, env=None):
    return subprocess.run(['git', '-C', str(root), *args], input=data, env=env,
                          check=True, stdout=subprocess.PIPE).stdout


def git(root, *args, env=None):
    return git_bytes(root, *args, env=env).decode('utf-8').strip()


def prepare_source(root, requested='', expected=''):
    parent = git(root, 'rev-parse', 'HEAD')
    if git(root, 'status', '--porcelain', '--untracked-files=no'):
        raise ValueError('Version preparation requires a clean tracked checkout')

    # Use committed bytes rather than a platform-specific working tree.
    original = git_bytes(root, 'show', 'HEAD:file_actions.h')
    matches = list(FIELD.finditer(original))
    if len(matches) != 1:
        raise ValueError('Expected exactly one software_version assignment')
    current = matches[0][2].decode('ascii')
    version = requested or current
    if not all(release_assets.VERSION_PATTERN.fullmatch(v) for v in (current, version)):
        raise ValueError('Invalid version; expected the software_version format')

    commit = parent
    if version != current:
        changed = FIELD.sub(lambda m: m[1] + version.encode('ascii') + m[3], original)
        blob = git_bytes(root, 'hash-object', '-w', '--stdin', data=changed).decode().strip()
        mode = git(root, 'ls-tree', 'HEAD', '--', 'file_actions.h').split()[0]
        # An isolated index avoids staging changes in the normal checkout.
        with tempfile.TemporaryDirectory() as tmp:
            env = dict(os.environ, GIT_INDEX_FILE=str(Path(tmp) / 'index'))
            git(root, 'read-tree', parent, env=env)
            git(root, 'update-index', '--cacheinfo', mode, blob, 'file_actions.h', env=env)
            tree = git(root, 'write-tree', env=env)
        # Stable metadata gives every independent job the exact same commit SHA.
        date = '@' + git(root, 'show', '-s', '--format=%ct', parent) + ' +0000'
        env = dict(os.environ, GIT_AUTHOR_NAME='github-actions[bot]',
                   GIT_AUTHOR_EMAIL='41898282+github-actions[bot]@users.noreply.github.com',
                   GIT_COMMITTER_NAME='github-actions[bot]',
                   GIT_COMMITTER_EMAIL='41898282+github-actions[bot]@users.noreply.github.com',
                   GIT_AUTHOR_DATE=date, GIT_COMMITTER_DATE=date)
        commit = git(root, '-c', 'commit.gpgsign=false', '-c', 'i18n.commitEncoding=UTF-8',
                     'commit-tree', tree, '-p', parent, '-m',
                     'chore: set release version to ' + version, env=env)
    if expected and commit != expected:
        raise ValueError('Prepared source commit differs from metadata')
    if commit != parent:
        git(root, 'checkout', '--detach', commit)
    if release_assets.version(root) != version:
        raise ValueError('Prepared worktree version differs from metadata')
    return version, commit


def ensure_release_absent(repository, version):
    # A failed API request is not evidence that the release is absent.
    response = subprocess.run(
        ['gh', 'api', '--paginate', '--slurp',
         f'repos/{repository}/releases?per_page=100'],
        check=True, text=True, stdout=subprocess.PIPE)
    pages = json.loads(response.stdout)
    if not isinstance(pages, list) or any(not isinstance(page, list) for page in pages):
        raise ValueError('Invalid GitHub releases response')
    if any(item['tag_name'] == version for page in pages for item in page):
        raise ValueError(f'Release {version} already exists; refusing to overwrite')


def tag_sha(root, version):
    tag = f'refs/tags/{version}'
    lines = git(root, 'ls-remote', 'origin', tag, tag + '^{}').splitlines()
    refs = dict(line.split('\t', 1)[::-1] for line in lines)
    return refs.get(tag + '^{}', refs.get(tag))


def branch_sha(root, branch):
    lines = git(root, 'ls-remote', '--refs', 'origin', branch).splitlines()
    refs = dict(line.split('\t', 1)[::-1] for line in lines)
    return refs.get(branch)


def validate_manual_target(root, branch, base, expected):
    if not branch or not branch.startswith('refs/heads/') or not base:
        raise ValueError('Manual draft requires a selected branch and dispatched commit')
    git(root, 'check-ref-format', branch)
    # Only the dispatched commit or its exact one-parent version commit is allowed.
    if expected != base and git(root, 'show', '-s', '--format=%P', expected) != base:
        raise ValueError('Prepared release must be the dispatched commit or its direct child')


def check_new_release(root, repository, version, branch, base):
    validate_manual_target(root, branch, base, git(root, 'rev-parse', 'HEAD'))
    if branch_sha(root, branch) != base:
        raise ValueError('Selected branch moved or disappeared; dispatch again')
    if tag_sha(root, version):
        raise ValueError(f'Tag {version} already exists; refusing to overwrite')
    ensure_release_absent(repository, version)


def prepare_publication(root, repository, expected, branch=None, base=None):
    version = release_assets.version(root)
    if git(root, 'rev-parse', 'HEAD') != expected:
        raise ValueError('Publication checkout differs from the verified source')
    ensure_release_absent(repository, version)
    existing = tag_sha(root, version)

    if branch is not None or base is not None:
        validate_manual_target(root, branch, base, expected)
        if existing is None:
            if branch_sha(root, branch) != base:
                raise ValueError('Selected branch moved or disappeared; dispatch again')
            tag = f'refs/tags/{version}'
            # The exact parent check above ensures a fast-forward or no-op.
            # Explicit leases also reject concurrent deletion/reset and tag creation.
            # Atomic push prevents a tag without its version commit on the branch.
            git(root, 'push', '--atomic', f'--force-with-lease={branch}:{base}',
                f'--force-with-lease={tag}:', 'origin',
                f'HEAD:{branch}', f'HEAD:{tag}')
        elif existing != expected:
            raise ValueError('Remote tag moved during build or does not match verified source')

        # On retry the matching tag may already exist. Never move the branch back.
        # Fetch the current tip and require the release to remain in its history.
        git(root, 'fetch', '--no-tags', 'origin', branch)
        try:
            git(root, 'merge-base', '--is-ancestor', expected, 'FETCH_HEAD')
        except subprocess.CalledProcessError as exc:
            raise ValueError('Verified release commit is not in the selected branch history') from exc

    if tag_sha(root, version) != expected:
        raise ValueError('Remote tag moved during build or does not match verified source')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    source = commands.add_parser('source')
    source.add_argument('--version', default='')
    source.add_argument('--expected', default='')
    source.add_argument('--github-output', type=Path)
    preflight = commands.add_parser('preflight')
    preflight.add_argument('--repository', required=True)
    preflight.add_argument('--branch', required=True)
    preflight.add_argument('--base', required=True)
    publish = commands.add_parser('publish-ready')
    publish.add_argument('--repository', required=True)
    publish.add_argument('--expected', required=True)
    publish.add_argument('--branch')
    publish.add_argument('--base')
    args = parser.parse_args()
    root = release_assets.ROOT
    try:
        if args.command == 'source':
            version, commit = prepare_source(root, args.version, args.expected)
            print(f'Prepared {version}: {commit}')
            if args.github_output:
                with args.github_output.open('a', encoding='utf-8') as out:
                    out.write(f'value={version}\nsha={commit}\n')
        elif args.command == 'preflight':
            check_new_release(root, args.repository, release_assets.version(root),
                              args.branch, args.base)
        else:
            prepare_publication(root, args.repository, args.expected, args.branch, args.base)
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as exc:
        print(f'Release preparation: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

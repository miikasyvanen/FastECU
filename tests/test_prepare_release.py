#!/usr/bin/env python3
"""Exercise release preparation with real local Git repositories, never GitHub writes."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'deployment/ci'))
import prepare_release
import generate_release_notes

BRANCH = 'refs/heads/candidate'
VERSION = '1.2.3-beta.1'
NEXT = '1.2.3-beta.2'


class PrepareTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / 'source'
        self.root.mkdir()
        self.remote = Path(tmp.name) / 'remote.git'
        self.git('init', '-b', 'candidate')
        self.git('config', 'user.name', 'Test')
        self.git('config', 'user.email', 'test@example.invalid')
        self.git('config', 'core.autocrlf', 'false')
        self.original = f'// fixture\r\nQString software_version = "{VERSION}";\r\n'.encode()
        (self.root / 'file_actions.h').write_bytes(self.original)
        (self.root / '.gitattributes').write_text('file_actions.h -text\n')
        self.git('add', 'file_actions.h', '.gitattributes')
        self.git('commit', '-m', 'base')
        self.base = self.git('rev-parse', 'HEAD')
        subprocess.run(['git', 'init', '--bare', str(self.remote)], check=True,
                       capture_output=True)
        self.git('remote', 'add', 'origin', str(self.remote))
        self.git('push', 'origin', f'HEAD:{BRANCH}')
        self.git('checkout', '--detach', self.base)
        absent = patch.object(prepare_release, 'ensure_release_absent')
        self.absent = absent.start()
        self.addCleanup(absent.stop)

    def git(self, *args):
        return prepare_release.git(self.root, *args)

    def remote_ref(self, ref):
        result = self.git('ls-remote', '--refs', 'origin', ref)
        return result.split('\t')[0] if result else None

    def prepare(self, version='', expected=''):
        return prepare_release.prepare_source(self.root, version, expected)

    def test_changed_version_deterministic_without_remote_mutation(self):
        version, sha = self.prepare(NEXT)
        self.assertEqual(version, NEXT)
        self.assertNotEqual(sha, self.base)
        self.assertEqual(self.git('rev-parse', 'HEAD^'), self.base)
        self.assertEqual(self.git('diff', '--name-only', self.base, sha), 'file_actions.h')
        self.assertEqual(prepare_release.git_bytes(self.root, 'show', 'HEAD:file_actions.h'),
                         self.original.replace(VERSION.encode(), NEXT.encode()))
        self.assertEqual(self.remote_ref(BRANCH), self.base)
        self.assertIsNone(self.remote_ref('refs/tags/' + NEXT))
        # Simulate another runner with different checkout conversion and identity.
        self.git('checkout', '--detach', self.base)
        self.git('config', 'core.autocrlf', 'true')
        self.git('config', 'user.name', 'Different runner')
        self.git('config', 'user.email', 'different@example.invalid')
        self.assertEqual(self.prepare(NEXT, sha), (NEXT, sha))

    def test_shallow_and_full_checkouts_produce_same_commit(self):
        _, expected = self.prepare(NEXT)
        with tempfile.TemporaryDirectory() as tmp:
            clone = Path(tmp) / 'clone'
            subprocess.run(['git', 'clone', '--depth=1', '--branch=candidate',
                            self.remote.as_uri(), str(clone)], check=True,
                           capture_output=True)
            self.assertEqual(prepare_release.git(clone, 'rev-parse', '--is-shallow-repository'), 'true')
            self.assertEqual(prepare_release.prepare_source(clone, NEXT, expected), (NEXT, expected))

    def test_blank_or_same_version_does_not_create_commit_or_tag(self):
        for requested in ('', VERSION):
            self.assertEqual(self.prepare(requested), (VERSION, self.base))
        self.assertEqual(self.remote_ref(BRANCH), self.base)
        self.assertIsNone(self.remote_ref('refs/tags/' + VERSION))

    def test_invalid_input_and_wrong_sha_rejected(self):
        for value in ('v1.2.3', '1.2', '1.2.3\nmode=release', '1.2.3/evil'):
            with self.subTest(value=value), self.assertRaises(ValueError):
                self.prepare(value)
        with self.assertRaisesRegex(ValueError, 'differs from metadata'):
            self.prepare(NEXT, '0' * 40)
        self.assertEqual(self.git('rev-parse', 'HEAD'), self.base)
        self.assertEqual(self.remote_ref(BRANCH), self.base)

    def test_dirty_tracked_checkout_rejected(self):
        (self.root / 'file_actions.h').write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'clean tracked checkout'):
            self.prepare(NEXT)

    def test_manual_publication_updates_branch_and_tag_atomically_and_allows_retry(self):
        _, sha = self.prepare(NEXT)
        prepare_release.check_new_release(self.root, 'fixture/repo', NEXT, BRANCH, self.base)
        self.assertIsNone(self.remote_ref('refs/tags/' + NEXT))
        self.assertEqual(self.remote_ref(BRANCH), self.base)
        for _ in range(2):
            prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
            self.assertEqual(self.remote_ref('refs/tags/' + NEXT), sha)
            self.assertEqual(self.remote_ref(BRANCH), sha)
        with self.assertRaisesRegex(ValueError, 'already exists'):
            prepare_release.check_new_release(self.root, 'fixture/repo', NEXT, BRANCH, sha)

    def test_next_release_recognizes_previous_published_version_commit(self):
        _, released = self.prepare(NEXT)
        prepare_release.prepare_publication(self.root, 'fixture/repo', released, BRANCH, self.base)
        self.git('fetch', '--tags', 'origin', BRANCH)
        self.git('checkout', '--detach', 'FETCH_HEAD')
        self.git('commit', '--allow-empty', '-m', 'next development commit')
        _, target = self.prepare('1.2.3-beta.3')
        git = generate_release_notes.Git(self.root)
        response = subprocess.CompletedProcess([], 0, json.dumps([[
            {'tag_name': NEXT, 'draft': False, 'published_at': '2026-01-01T00:00:00Z'}]]))
        real_run = subprocess.run
        def run(args, *pos, **kwargs):
            if args[0] == 'gh':
                return response
            return real_run(args, *pos, **kwargs)
        with patch.object(generate_release_notes.subprocess, 'run', side_effect=run):
            previous = generate_release_notes.previous_published_release(git, 'fixture/repo', target)
        self.assertEqual(previous, 'refs/tags/' + NEXT)
        with patch.object(generate_release_notes, 'HISTORY_FLOOR', self.base):
            self.assertEqual(generate_release_notes.history_bounds(git, target, previous),
                             (self.base, released, target))

    def test_same_version_draft_tags_existing_branch_without_new_commit(self):
        prepare_release.prepare_publication(self.root, 'fixture/repo', self.base, BRANCH, self.base)
        self.assertEqual(self.remote_ref(BRANCH), self.base)
        self.assertEqual(self.remote_ref('refs/tags/' + VERSION), self.base)

    def test_other_tag_never_rewritten(self):
        self.git('push', 'origin', f'HEAD:refs/tags/{NEXT}')
        _, sha = self.prepare(NEXT)
        with self.assertRaisesRegex(ValueError, 'Remote tag moved'):
            prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
        self.assertEqual(self.remote_ref('refs/tags/' + NEXT), self.base)
        self.assertEqual(self.remote_ref(BRANCH), self.base)

    def test_existing_release_or_api_error_blocks_tag_creation(self):
        _, sha = self.prepare(NEXT)
        for error in (ValueError('Release already exists'),
                      subprocess.CalledProcessError(1, ['gh'])):
            self.absent.side_effect = error
            with self.assertRaises(type(error)):
                prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
            self.assertIsNone(self.remote_ref('refs/tags/' + NEXT))
            self.assertEqual(self.remote_ref(BRANCH), self.base)

    def test_moved_branch_rejected_before_and_after_build(self):
        self.git('commit', '--allow-empty', '-m', 'advance branch')
        newer = self.git('rev-parse', 'HEAD')
        self.git('push', 'origin', f'HEAD:{BRANCH}')
        self.git('checkout', '--detach', self.base)
        _, sha = self.prepare(NEXT)
        with self.assertRaisesRegex(ValueError, 'branch moved'):
            prepare_release.check_new_release(self.root, 'fixture/repo', NEXT, BRANCH, self.base)
        with self.assertRaisesRegex(ValueError, 'branch moved'):
            prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
        self.assertEqual(self.remote_ref(BRANCH), newer)
        self.assertIsNone(self.remote_ref('refs/tags/' + NEXT))

    def test_rejected_branch_update_does_not_create_tag(self):
        hook = self.remote / 'hooks' / 'update'
        hook.write_text('#!/bin/sh\ncase "$1" in refs/heads/*) exit 1;; esac\nexit 0\n')
        hook.chmod(0o755)
        _, sha = self.prepare(NEXT)
        with self.assertRaises(subprocess.CalledProcessError):
            prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
        self.assertEqual(self.remote_ref(BRANCH), self.base)
        self.assertIsNone(self.remote_ref('refs/tags/' + NEXT))

    def test_retry_after_branch_advance_preserves_newer_commit(self):
        _, sha = self.prepare(NEXT)
        prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
        self.git('commit', '--allow-empty', '-m', 'next change')
        newer = self.git('rev-parse', 'HEAD')
        self.git('push', 'origin', f'HEAD:{BRANCH}')
        self.git('checkout', '--detach', sha)
        prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
        self.assertEqual(self.remote_ref(BRANCH), newer)
        self.assertEqual(self.remote_ref('refs/tags/' + NEXT), sha)

    def test_unrelated_or_detached_release_is_rejected(self):
        _, sha = self.prepare(NEXT)
        with self.assertRaisesRegex(ValueError, 'direct child'):
            prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, '0' * 40)
        self.git('push', 'origin', f'HEAD:refs/tags/{NEXT}')
        with self.assertRaisesRegex(ValueError, 'not in the selected branch history'):
            prepare_release.prepare_publication(self.root, 'fixture/repo', sha, BRANCH, self.base)
        self.assertEqual(self.remote_ref(BRANCH), self.base)

    def test_tag_trigger_needs_matching_existing_tag(self):
        with self.assertRaisesRegex(ValueError, 'Remote tag moved'):
            prepare_release.prepare_publication(self.root, 'fixture/repo', self.base)
        self.git('-c', 'tag.gpgsign=false', 'tag', '-a', VERSION, '-m', 'fixture')
        self.git('push', 'origin', 'refs/tags/' + VERSION)
        prepare_release.prepare_publication(self.root, 'fixture/repo', self.base)
        self.assertEqual(prepare_release.tag_sha(self.root, VERSION), self.base)
        self.assertEqual(self.remote_ref(BRANCH), self.base)


class ReleaseLookupTest(unittest.TestCase):
    def test_all_release_pages_including_drafts(self):
        for draft in (True, False):
            response = subprocess.CompletedProcess([], 0, json.dumps([[],
                [{'tag_name': NEXT, 'draft': draft}]]))
            with patch.object(prepare_release.subprocess, 'run', return_value=response):
                with self.assertRaisesRegex(ValueError, 'already exists'):
                    prepare_release.ensure_release_absent('fixture/repo', NEXT)

    def test_absence_and_failed_lookup(self):
        response = subprocess.CompletedProcess([], 0, json.dumps([[]]))
        with patch.object(prepare_release.subprocess, 'run', return_value=response):
            prepare_release.ensure_release_absent('fixture/repo', NEXT)
        with patch.object(prepare_release.subprocess, 'run',
                          side_effect=subprocess.CalledProcessError(1, ['gh'])):
            with self.assertRaises(subprocess.CalledProcessError):
                prepare_release.ensure_release_absent('fixture/repo', NEXT)


if __name__ == '__main__':
    unittest.main(verbosity=2)

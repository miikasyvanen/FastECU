#!/usr/bin/env python3
"""Exercise the release generator against real temporary Git DAGs, not mock Git."""

import contextlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "deployment/ci"))
import generate_release_notes as notes


class ReleaseHistoryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.repo = Path(self.temp.name) / "repo"
        self.repo.mkdir()
        self.git = notes.Git(self.repo)
        self.git.text("init", "-q", "-b", "master")
        self.git.text("config", "user.name", "Fixture")
        self.git.text("config", "user.email", "fixture@example.invalid")
        self.old = self.commit("old.cpp", "old", "Add obsolete feature")
        self.floor = self.commit("baseline.cpp", "baseline", "Fix mandatory baseline")
        self.patch = patch.object(notes, "HISTORY_FLOOR", self.floor)
        self.patch.start()
        self.addCleanup(self.patch.stop)

    def commit(self, file, contents, subject):
        path = self.repo / file
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents, encoding="utf-8")
        self.git.text("add", "--", file)
        self.git.text("commit", "-q", "-m", subject)
        return self.git.commit("HEAD")

    def entries(self, head="HEAD", previous=None):
        _, base, target = notes.history_bounds(self.git, head, previous)
        return notes.collect_entries(self.git, base, target)

    def test_floor_and_ancestors_excluded(self):
        current = self.commit("new.cpp", "new", "feat: New ECU Logger")
        rows = self.entries()
        self.assertEqual([r["sha"] for r in rows], [current])
        self.assertEqual(rows[0]["section"], "New features")

    def test_previous_release_before_floor_is_clamped(self):
        self.commit("new.cpp", "new", "fix: New repair")
        self.assertEqual(self.entries(previous=self.old), self.entries())

    def test_previous_release_after_floor_is_used(self):
        prior = self.commit("first.cpp", "1", "feat: First")
        self.git.text("tag", "0.1.0-beta.9", prior)
        current = self.commit("second.cpp", "2", "fix: Second")
        self.assertEqual([r["sha"] for r in self.entries(previous="0.1.0-beta.9")], [current])

    def test_target_older_than_floor_rejected(self):
        with self.assertRaises(notes.NotesError):
            notes.history_bounds(self.git, self.old)

    def test_unrelated_previous_release_rejected(self):
        self.git.text("checkout", "-q", "-b", "unrelated", self.old)
        prior = self.commit("branch.cpp", "u", "Unrelated release")
        self.git.text("checkout", "-q", "master")
        with self.assertRaises(notes.NotesError):
            notes.history_bounds(self.git, "HEAD", prior)

    def test_missing_floor_rejected(self):
        with patch.object(notes, "HISTORY_FLOOR", "0" * 40):
            with self.assertRaisesRegex(notes.NotesError, "history floor"):
                notes.history_bounds(self.git, "HEAD")

    def test_shallow_history_rejected(self):
        shallow = Path(self.temp.name) / "shallow"
        subprocess.run(["git", "clone", "-q", "--depth", "1", self.repo.as_uri(), str(shallow)], check=True)
        with self.assertRaisesRegex(notes.NotesError, "Shallow checkout"):
            notes.history_bounds(notes.Git(shallow), "HEAD")

    def test_floor_equals_target(self):
        self.assertEqual(self.entries(), [])

    def test_pr_from_older_branch_is_included_once_at_merge(self):
        self.git.text("checkout", "-q", "-b", "feature", self.old)
        self.commit("feature.cpp", "a", "feat: Add feature")
        self.commit("feature.cpp", "b", "fix: Correct feature")
        self.git.text("checkout", "-q", "master")
        self.git.text("merge", "-q", "--no-ff", "feature", "-m",
                      "Merge pull request #177 from owner/feature\n\nUnified HEX Editor and ROM Compare\n\nCo-authored-by: Hidden Metadata")
        rows = self.entries()
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["title"], "Unified HEX Editor and ROM Compare")
        self.assertEqual(rows[0]["pr"], "177")
        self.assertNotIn("Hidden Metadata", str(rows))

    def test_single_commit_pr_uses_full_subject(self):
        self.git.text("checkout", "-q", "-b", "feature")
        self.commit("logger.cpp", "a", "Improve CAN reliability and add ECU Logger")
        self.git.text("checkout", "-q", "master")
        self.git.text("merge", "-q", "--no-ff", "feature", "-m",
                      "Merge pull request #178 from owner/feature\n\nImprove CAN reliability and a...")
        rows = self.entries()
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["title"], "Improve CAN reliability and add ECU Logger")

    def test_develop_contains_floor_via_second_parent(self):
        upstream = self.commit("upstream.cpp", "u", "fix: Upstream fix")
        self.git.text("checkout", "-q", "-b", "develop", self.old)
        old_side = self.commit("DEVELOPMENT.md", "policy", "Add fork workflow before baseline")
        self.git.text("merge", "-q", "--no-ff", "master", "-m", "Sync develop with master")
        merge = self.git.commit("HEAD")
        rows = self.entries()
        self.assertEqual([r["sha"] for r in rows], [upstream, merge])
        self.assertNotIn(old_side, [r["sha"] for r in rows])
        self.assertEqual(rows[-1]["section"], "Documentation and tests")
        self.assertNotIn("before baseline", str(rows))

    def test_noop_merge_and_empty_commit(self):
        self.git.text("checkout", "-q", "-b", "empty")
        self.git.text("commit", "-q", "--allow-empty", "-m", "Empty side commit")
        self.git.text("checkout", "-q", "master")
        self.git.text("merge", "-q", "--no-ff", "empty", "-m", "Empty merge")
        self.assertEqual(self.entries(), [])

    def test_completely_reverted_path_excluded(self):
        self.commit("feature.cpp", "new", "Add feature later reverted")
        self.git.text("rm", "-q", "feature.cpp")
        self.git.text("commit", "-q", "-m", "Revert feature")
        current = self.commit("kept.cpp", "kept", "Add remaining feature")
        self.assertEqual([r["sha"] for r in self.entries()], [current])

    def test_metadata_trailer_not_used_as_pr_title(self):
        self.git.text("checkout", "-q", "-b", "feature")
        self.commit("a.cpp", "a", "Add A")
        self.commit("b.cpp", "b", "Add B")
        self.git.text("checkout", "-q", "master")
        self.git.text("merge", "-q", "--no-ff", "feature", "-m",
                      "Merge pull request #42 from owner/feature\n\nClaude-Session: https://example.invalid/private")
        self.assertNotIn("private", str(self.entries()))

    def test_auto_lookup_skips_drafts_test_tags_and_unrelated_branches(self):
        self.git.text("tag", "old", self.old)
        prior = self.commit("first.cpp", "1", "feat: First")
        self.git.text("tag", "published", prior)
        self.git.text("tag", "ci-test-123", prior)
        head = self.commit("second.cpp", "2", "feat: Second")
        self.git.text("tag", "draft", head)
        self.git.text("tag", "sdk-prepare-123", head)
        self.git.text("checkout", "-q", "-b", "other", self.old)
        unrelated = self.commit("other.cpp", "1", "Other")
        self.git.text("tag", "other", unrelated)
        def release(tag, day, draft=False):
            return {"tag_name": tag, "published_at": f"2026-12-{day:02d}T00:00:00Z", "draft": draft, "prerelease": True}
        pages = [[release("sdk-prepare-123", 6), release("draft", 5, True), release("ci-test-123", 4)],
                 [release("other", 3), release("published", 2), release("old", 1)]]
        actual_run = subprocess.run
        def run(args, **kwargs):
            if args[0] == "gh":
                return subprocess.CompletedProcess(args, 0, json.dumps(pages), "")
            return actual_run(args, **kwargs)
        with patch.object(notes.subprocess, "run", side_effect=run):
            ref = notes.previous_published_release(self.git, "owner/repo", head)
        self.assertEqual(ref, "refs/tags/published")
        self.assertEqual(len(self.entries(head, ref)), 1)

    def test_auto_lookup_empty_release_list(self):
        with patch.object(notes.subprocess, "run", return_value=subprocess.CompletedProcess([], 0, "[[]]", "")):
            self.assertIsNone(notes.previous_published_release(self.git, "owner/repo", self.floor))

    def test_auto_lookup_failure_is_not_first_release(self):
        with patch.object(notes.subprocess, "run", return_value=subprocess.CompletedProcess([], 1, "", "secret")):
            with self.assertRaisesRegex(notes.NotesError, "lookup failed"):
                notes.previous_published_release(self.git, "owner/repo", self.floor)

    def test_output_scope_and_markdown_escaping(self):
        target = self.commit("new.cpp", "new", "feat: [link](https://example.invalid) <script> *text*")
        rendered = notes.render_notes(self.floor, self.floor, target, self.entries(), 1, "owner/repo")
        self.assertIn(f"{self.floor}...{target}", rendered)
        self.assertIn("&lt;script&gt;", rendered)
        self.assertIn(r"\[link\]", rendered)
        self.assertNotIn("Add obsolete feature", rendered)
        self.assertNotIn("Fix mandatory baseline", rendered)

    def test_cli_writes_markdown_and_reports_error(self):
        self.commit("new.cpp", "1", "fix: New fix")
        output = Path(self.temp.name) / "RELEASE_NOTES.md"
        self.assertEqual(notes.main(["--repo", str(self.repo), "--output", str(output)]), 0)
        self.assertIn("New fix", output.read_text())
        with contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(notes.main(["--repo", str(self.repo), "--head", self.old]), 1)
        self.assertIn("mandatory history floor", err.getvalue())

    def test_literal_option_ref_rejected(self):
        with self.assertRaises(notes.NotesError):
            self.git.commit("--help")


if __name__ == "__main__":
    unittest.main(verbosity=2)

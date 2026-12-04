#!/usr/bin/env python3
"""Deterministic release notes for FastECU, bounded by the fixed history floor."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys


HISTORY_FLOOR = "c9c07e02e82b20578f3172d13ff75197400eebaf"
SECTIONS = (
    "Breaking changes", "New features", "Bug fixes", "Improvements",
    "Compatibility", "Build and deployment", "Documentation and tests",
    "Other changes",
)
REPOSITORY_PATTERN = re.compile(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+\Z")
PR_MERGE = re.compile(r"^Merge pull request #(\d+) from \S+$")
CONVENTIONAL = re.compile(r"^([a-z]+)(?:\([^\r\n)]*\))?(!)?:\s*", re.I)


class NotesError(Exception):
    """Invalid or incomplete release history."""


class Git:
    def __init__(self, path):
        self.path = str(path)

    def run(self, *args, allowed=(0,)):
        result = subprocess.run(
            ["git", "-C", self.path, *args], capture_output=True,
            encoding="utf-8", errors="replace", check=False,
        )
        if result.returncode not in allowed:
            raise NotesError(f"git {args[0]} failed: {result.stderr.strip()}")
        return result

    def text(self, *args):
        return self.run(*args).stdout

    def commit(self, ref):
        # Do not let a user-supplied ref become an option or a pathspec.
        return self.text("rev-parse", "--verify", "--end-of-options",
                         f"{ref}^{{commit}}").strip()

    def ancestor(self, before, after):
        return self.run("merge-base", "--is-ancestor", before, after,
                        allowed=(0, 1)).returncode == 0

    def parents(self, sha):
        return self.text("show", "-s", "--format=%P", sha).split()

    def subject(self, sha):
        return self.text("show", "-s", "--format=%s", sha).strip()

    def paths(self, before, after):
        return [p for p in self.text("diff", "--no-ext-diff", "--no-renames",
                                    "--name-only", "-z", before, after, "--").split("\0") if p]


def history_bounds(git, head, previous=None):
    """Return the immutable floor, effective exclusive base, and target SHA."""
    if git.text("rev-parse", "--is-shallow-repository").strip() == "true":
        raise NotesError("Shallow checkout: fetch the complete history and tags first.")
    try:
        floor = git.commit(HISTORY_FLOOR)
    except NotesError as exc:
        raise NotesError(f"Required history floor {HISTORY_FLOOR} is missing; fetch full history.") from exc
    target = git.commit(head)
    if not git.ancestor(floor, target):
        raise NotesError("Target does not contain the mandatory history floor.")
    if previous is None:
        return floor, floor, target
    prior = git.commit(previous)
    if not git.ancestor(prior, target):
        raise NotesError("Previous release must be an ancestor of the target.")
    if git.ancestor(prior, floor):
        return floor, floor, target
    if not git.ancestor(floor, prior):
        raise NotesError("Previous release diverges from the mandatory history floor.")
    return floor, prior, target


def previous_published_release(git, repository, target):
    """Find a published release on this target's lineage; drafts are excluded."""
    if not repository or not REPOSITORY_PATTERN.fullmatch(repository):
        raise NotesError("Automatic release lookup requires --github-repo OWNER/REPO.")
    try:
        result = subprocess.run(
            ["gh", "api", "--paginate", "--slurp",
             f"repos/{repository}/releases?per_page=100"],
            capture_output=True, encoding="utf-8", errors="replace", check=False,
        )
    except FileNotFoundError as exc:
        raise NotesError("Automatic release lookup requires GitHub CLI (gh).") from exc
    if result.returncode:
        # Do not silently fall back to the first-release baseline on API failure.
        raise NotesError("GitHub release lookup failed; check gh authentication and repository access.")
    try:
        pages = json.loads(result.stdout)
        if not isinstance(pages, list) or any(not isinstance(page, list) for page in pages):
            raise ValueError("unexpected release response")
        published = [r for page in pages for r in page
                     if not r["draft"] and r.get("published_at") and r.get("tag_name")]
        published.sort(key=lambda r: (r["published_at"], r["tag_name"]), reverse=True)
    except (ValueError, KeyError, TypeError) as exc:
        raise NotesError("Invalid GitHub release response.") from exc
    for release in published:
        tag = release["tag_name"]
        if tag.startswith(("ci-test-", "vcpkg-test-", "sdk-prepare-")):
            continue
        ref = f"refs/tags/{tag}"
        try:
            prior = git.commit(ref)
        except NotesError as exc:
            raise NotesError(f"Published tag {tag!r} is missing locally; fetch all tags.") from exc
        if git.ancestor(prior, target):
            return ref
    return None


def integration_path(git, base, head):
    """Follow first parents where possible, otherwise a parent containing base.

    This is a linear, net-change view. It works for a fork's integration branch
    even when the upstream baseline first entered it through a second parent.
    No step can traverse a parent outside the effective release range.
    """
    path = []
    current = head
    while current != base:
        parents = git.parents(current)
        parent = next((p for p in parents if git.ancestor(base, p)), None)
        if parent is None:
            raise NotesError(f"Incomplete integration history at {current}.")
        path.append((parent, current, parents))
        current = parent
    return reversed(path)


def entry_title(git, parent, sha, parents):
    subject = git.subject(sha)
    match = PR_MERGE.fullmatch(subject)
    pr = match.group(1) if match and len(parents) > 1 else None
    if len(parents) == 1:
        return subject, None
    # The PR title describes the change relative to the first parent. When
    # crossing an integration merge through another parent, use only its actual
    # in-range delta, not the title of a PR based on pre-baseline history.
    if parent != parents[0]:
        return "Integrate remaining changes relative to the release baseline", None
    incoming = git.text("rev-list", "--no-merges", f"{parent}..{sha}").split()
    if len(incoming) == 1:
        return git.subject(incoming[0]), pr
    if pr:
        # GitHub's ordinary merge commit format contains the PR title on the
        # first nonempty body line. Do not copy entire bodies or trailers.
        body = git.text("show", "-s", "--format=%b", sha)
        title = next((line.strip() for line in body.splitlines() if line.strip()), "")
        # Do not mistake metadata trailers or raw links for a PR title.
        if title and not re.match(
            r"^(?:(?:co-authored-by|signed-off-by|reviewed-by|tested-by|acked-by|"
            r"claude-session|change-id|author|committer|fixes|refs):|https?://)",
            title, re.I,
        ):
            return title, pr
    return subject, pr


def category(title, paths):
    conventional = CONVENTIONAL.match(title)
    text = title.lower()
    if (conventional and conventional.group(2)) or text.startswith("breaking change"):
        return "Breaking changes"
    if conventional:
        section = {
            "feat": "New features", "fix": "Bug fixes", "perf": "Improvements",
            "refactor": "Improvements", "compat": "Compatibility", "build": "Build and deployment",
            "ci": "Build and deployment", "docs": "Documentation and tests",
            "test": "Documentation and tests",
        }.get(conventional.group(1).lower())
        if section:
            return section
    if paths and all(p.startswith((".github/", "deployment/")) or p == "FastECU.pro" for p in paths):
        return "Build and deployment"
    if paths and all(p.startswith(("docs/", "tests/")) or p.lower().endswith((".md", ".rst")) for p in paths):
        return "Documentation and tests"
    if re.match(r"^(fix|resolve|correct|repair|prevent|restore)\b", text):
        return "Bug fixes"
    if re.match(r"^(add|introduce|implement|support|new)\b", text):
        return "New features"
    if re.match(r"^(improve|enhance|optimize|refactor|unify|unified|inspect|harden|update)\b", text):
        return "Improvements"
    if re.match(r"^(build|ci|package|release|run ci)\b", text):
        return "Build and deployment"
    if re.match(r"^(compatibility|compatible|use c\+\+|raise the c\+\+)\b", text):
        return "Compatibility"
    return "Other changes"


def collect_entries(git, base, target):
    entries = []
    final_paths = set(git.paths(base, target))
    for parent, sha, parents in integration_path(git, base, target):
        paths = git.paths(parent, sha)
        if not final_paths.intersection(paths):
            continue  # Empty changes and paths fully reverted by the target.
        title, pr = entry_title(git, parent, sha, parents)
        entries.append({"sha": sha, "title": title, "pr": pr,
                        "section": category(title, paths)})
    return entries


def markdown_text(value):
    # Commit/PR subjects are plain text, not executable Markdown or HTML.
    value = " ".join(value.split())
    value = value.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    return re.sub(r"([\\`*_{}\[\]#|])", r"\\\1", value)


def render_notes(floor, base, target, entries, changed_files, repository=None):
    if repository and not REPOSITORY_PATTERN.fullmatch(repository):
        raise NotesError("Invalid GitHub repository; expected OWNER/REPO.")
    url = f"https://github.com/{repository}" if repository else None
    lines = ["# FastECU release notes", "", "## Changes", ""]
    if not entries:
        lines.extend(["No remaining file changes in this release range.", ""])
    for section in SECTIONS:
        group = [entry for entry in entries if entry["section"] == section]
        if not group:
            continue
        lines.extend([f"### {section}", ""])
        for entry in group:
            sha = entry["sha"]
            link = f"[{sha[:10]}]({url}/commit/{sha})" if url else f"`{sha[:10]}`"
            pr = f"; PR #{entry['pr']}" if entry["pr"] else ""
            lines.append(f"- {markdown_text(entry['title'])} ({link}{pr})")
        lines.append("")
    lines.extend([
        "## Scope and validation", "",
        f"- Mandatory lower bound (excluded): `{floor}`",
        f"- Effective base (excluded): `{base}`",
        f"- Release commit: `{target}`",
        f"- Net changed files: {changed_files}",
        "- Categories are inferred from commit/PR titles and paths. This is a history summary, not a semantic audit of every surviving change.",
        "- Test results and hardware compatibility are not inferred.",
    ])
    if url:
        lines.extend(["", f"[Full changelog]({url}/compare/{base}...{target})"])
    return "\n".join(lines) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", type=Path, default=Path.cwd(), help="local Git checkout")
    parser.add_argument("--head", default="HEAD", help="release commit or branch (default: HEAD)")
    previous = parser.add_mutually_exclusive_group()
    previous.add_argument("--previous-release", metavar="REF", help="previous published release tag or commit")
    previous.add_argument("--auto-previous-release", action="store_true", help="look up published releases through gh")
    parser.add_argument("--github-repo", default=os.environ.get("GITHUB_REPOSITORY"), metavar="OWNER/REPO")
    parser.add_argument("--output", type=Path, help="write Markdown to this file (default: stdout)")
    args = parser.parse_args(argv)
    try:
        git = Git(args.repo)
        floor, base, target = history_bounds(git, args.head, args.previous_release)
        if args.auto_previous_release:
            prior = previous_published_release(git, args.github_repo, target)
            floor, base, target = history_bounds(git, target, prior)
        notes = render_notes(floor, base, target, collect_entries(git, base, target),
                             len(git.paths(base, target)), args.github_repo)
        if args.output is None:
            sys.stdout.write(notes)
        else:
            args.output.write_text(notes, encoding="utf-8")
    except (NotesError, OSError) as exc:
        print(f"Release notes: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

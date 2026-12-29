"""Release: puts the tag v<version> on the pushed master and pushes it to both push addresses of origin.

    uv run --no-project python -I tools/release.py --version 0.3.0 [--dry-run]

.github/workflows/build.yml does the rest: it builds the setup from exactly that commit and makes the GitHub release
with tools/release-notes.md (English), without that file GitHub writes the text from the commits (handbook 13).
Refuses a dirty work tree, a commit that is not origin/master, a tag that exists, notes that do not name the version
and a commit without a green run of build.yml on GitHub (needs gh, logged in), also with --dry-run.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
from machine import REPO, git, run


def github_slug(push_urls: str) -> str:
    """account/repo of the first GitHub address, "" without one."""
    found = re.search(r"github\.com[:/](.+?)(?:\.git)?$", push_urls, re.M | re.I)
    return found[1] if found else ""


def main(argv: list[str] | None = None) -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--version", required=True)
    p.add_argument("--dry-run", action="store_true")
    o = p.parse_args(argv)
    if not re.fullmatch(r"\d+\.\d+\.\d+", o.version):
        sys.exit("give the version like 0.3.0")
    tag = f"v{o.version}"
    # "git" of machine.py is silent on errors, so a failed status or fetch would look clean: run() ends the tool.
    status = subprocess.run(["git", "status", "--porcelain", "--untracked-files=no"], cwd=REPO, capture_output=True,
                            encoding="utf-8")
    if status.returncode or status.stdout.strip():
        sys.exit("work tree not clean: commit first")
    run("git", "fetch", "-q", "origin")
    head = git("rev-parse", "HEAD")
    if not head or head != git("rev-parse", "origin/master"):
        sys.exit("HEAD is not origin/master: push or pull first")
    if git("tag", "-l", tag):
        sys.exit(f"tag {tag} exists")
    if o.version not in (REPO / "tools/release-notes.md").read_text(encoding="utf-8"):
        sys.exit(f"tools/release-notes.md does not name {o.version}")
    slug = github_slug(git("remote", "get-url", "--push", "--all", "origin"))
    if not slug:
        sys.exit("origin has no GitHub push address (handbook 15)")
    runs = subprocess.run(["gh", "run", "list", "-R", slug, "-c", head, "--workflow", "build.yml", "--json",
                           "conclusion"], cwd=REPO, capture_output=True, encoding="utf-8")
    if runs.returncode:
        sys.exit(f"gh run list failed: {runs.stderr.strip()}")
    if not any(r["conclusion"] == "success" for r in json.loads(runs.stdout)):
        # A commit of documents only starts no build (paths-ignore), and the release commit is often one.
        sys.exit(f"no green build of {head[:7]} on GitHub yet, start one with: gh workflow run build.yml --ref master")
    if o.dry_run:
        print(f"dry run: would set {tag} on {head[:7]} and push it to origin ({slug})")
        return
    run("git", "tag", "-a", tag, "-m", f"{machine.main_worktree().name} {o.version}")
    run("git", "push", "origin", tag, failure=f"tag {tag} not pushed")
    print(f"pushed {tag}; GitHub builds the setup and makes the release:")
    print(f"  gh run list -R {slug} --workflow build.yml --limit 1")
    print(f"  https://github.com/{slug}/releases/tag/{tag}")


if __name__ == "__main__":
    main()

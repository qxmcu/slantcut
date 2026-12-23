#!/usr/bin/env python3
"""Looks for tokens, keys and private data.

check_no_secrets.py                 every file that git tracks or would add
check_no_secrets.py --built PATH... built apps, packages and logs, which must not even hold the
                                    made-up tokens of the tests

A find is reported by file and kind only, so that the output never repeats a secret.
"""
import re
import subprocess
import sys
import zipfile
from pathlib import Path

SECRETS = {
    "an Atlassian token or client secret": rb"\bAT(?:OA|ATT|CTT|STT|BB)[A-Za-z0-9_\-=]{20,}",
    "a signed token": rb"\beyJ[A-Za-z0-9_-]{10,}\.eyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}",
    "a GitHub token": rb"\b(?:gh[pousr]_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{40,})",
    "a private key": rb"-----BEGIN [A-Z ]*PRIVATE KEY-----\s+[A-Za-z0-9+/=]{40,}",
    "a client secret with a value": rb"ATLASSIAN_CLIENT_SECRET[\"']?\s*[=:]\s*[\"']?(?!fake)[A-Za-z0-9_\-]{16,}",
}
PRIVATE = {
    "an email address": rb"\b[A-Za-z0-9._%+-]+@(?!(?:[a-z0-9-]+\.)*(?:example|invalid|test)\b)"
    rb"(?!(?:[a-z0-9-]+\.)*example\.(?:com|org|net)\b)(?!users\.noreply\.github\.com\b)"
    rb"[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.(?:com|org|net|io|dev|co|de)\b",
    "a home folder": rb"(?:/Users/|/home/|[A-Z]:\\Users\\)(?!runner\b)[A-Za-z0-9._-]+[/\\]",
}
MADE_UP = {"a token of the tests": rb"fake-(?:access|refresh|secret|code)\b"}
NEVER_IN_GIT = {"CLAUDE.md", "PLAN.md", ".env", ".dev.vars"}


def tracked():
    names = subprocess.run(
        ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
        check=True, capture_output=True).stdout.decode().split("\0")
    for name in filter(None, names):
        path = Path(name)
        if path.name in NEVER_IN_GIT or ".claude" in path.parts:
            yield name, None
        elif path.is_file():
            yield name, path.read_bytes()


def built(paths):
    for root in map(Path, paths):
        if not root.exists():
            sys.exit(f"{root} does not exist, so it could not be checked")
        for path in [root] if root.is_file() else sorted(root.rglob("*")):
            if path.is_symlink() or not path.is_file():
                continue
            if zipfile.is_zipfile(path):
                with zipfile.ZipFile(path) as archive:
                    for name in archive.namelist():
                        yield f"{path}:{name}", archive.read(name)
            else:
                yield str(path), path.read_bytes()


def main():
    is_built = sys.argv[1:2] == ["--built"]
    if is_built and len(sys.argv) < 3:
        sys.exit("Name what to check after --built")
    kinds = {**SECRETS, **(MADE_UP if is_built else PRIVATE)}
    patterns = {kind: re.compile(pattern) for kind, pattern in kinds.items()}
    count = 0
    finds = []
    for name, content in built(sys.argv[2:]) if is_built else tracked():
        count += 1
        if content is None:
            finds.append(f"{name}: must not be in git")
            continue
        for kind, pattern in patterns.items():
            if match := pattern.search(content):
                line = content.count(b"\n", 0, match.start()) + 1
                finds.append(f"{name}, line {line}: {kind}")
    if not count:
        sys.exit("There was nothing to check")
    for find in finds:
        print(find)
    if finds:
        sys.exit(f"Found {len(finds)} in {count} files")
    print(f"Checked {count} files and found no secrets")


main()

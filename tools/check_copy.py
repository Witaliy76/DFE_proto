#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check that a copy of codec/ in another project matches its release tag.

    python3 tools/check_copy.py <copy_dir>

The copy holds the files of codec/ including VERSION. VERSION names the tag
("1.0.0" -> v1.0.0); the files are compared with that tag of this clone.
Line endings (CRLF/LF) are ignored. Files in <copy_dir> that are not part of
the codec are ignored, except other dfe_proto* files.

Exit code: 0 the copy matches, 1 it differs, 2 the check could not run.
"""
import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent


class CannotCheck(Exception):
    pass


def git(*args):
    try:
        return subprocess.run(["git", "-C", str(REPO), *args], check=True,
                              capture_output=True).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        raise CannotCheck("git %s failed" % " ".join(args)) from exc


def lines(data):
    return data.replace(b"\r\n", b"\n")


def check(copy):
    """Return (tag, list of problems)."""
    if not copy.is_dir():
        raise CannotCheck("not a folder: %s" % copy)
    version_file = copy / "VERSION"
    if not version_file.is_file():
        raise CannotCheck("no VERSION file in %s" % copy)
    version = version_file.read_text(encoding="utf-8-sig").strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?", version):
        raise CannotCheck("bad version in VERSION: %r" % version)
    tag = "v" + version
    ref = "refs/tags/" + tag
    listing = git("ls-tree", "--name-only", ref + ":codec").decode().split()

    problems = []
    for name in listing:
        path = copy / name
        if not path.is_file():
            problems.append("missing: " + name)
        elif lines(path.read_bytes()) != lines(git("show", "%s:codec/%s" % (ref, name))):
            problems.append("differs: " + name)
    for path in sorted(copy.glob("dfe_proto*")):
        if path.suffix in (".c", ".h") and path.name not in listing:
            problems.append("not in the tag: " + path.name)
    return tag, problems


def main(argv):
    if len(argv) != 2:
        print(__doc__.strip())
        return 2
    try:
        tag, problems = check(Path(argv[1]))
    except CannotCheck as exc:
        print("cannot check: %s" % exc)
        return 2
    for problem in problems:
        print(problem)
    print("%s: %s" % (tag, "%d problem(s)" % len(problems) if problems else "copy matches"))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

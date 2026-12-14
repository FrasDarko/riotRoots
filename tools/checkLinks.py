#!/usr/bin/env python3
"""Verify that every relative link in the workspace's Markdown files points at an existing file.

Usage:
    python3 tools/checkLinks.py [workspace root]         # exits 1 and lists dangling links
    ctest --preset release -R workspace.links            # the same check, as a test

Web links (http, https, mailto) and pure in-page anchors are not checked. Build output and
downloaded third-party sources are skipped, and so are the frozen history records
(`docs/history`, `assets/history`): they describe the workspace as it was and are never updated, so
their links may name files that have since been deleted.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path
from urllib.parse import unquote

SKIPPED_FOLDERS = {"build", ".local", ".git", "node_modules"}
FROZEN_RECORDS = (Path("docs/history"), Path("assets/history"))
LINK = re.compile(r'!?\[[^\]]*\]\(\s*<?([^)\s>]+)>?(?:\s+"[^"]*")?\s*\)')
FENCE = re.compile(r"^\s*(```|~~~)")


def markdown_files(root: Path):
    for path in sorted(root.rglob("*.md")):
        relative = path.relative_to(root)
        if SKIPPED_FOLDERS.intersection(relative.parts):
            continue
        if any(relative.is_relative_to(record) for record in FROZEN_RECORDS):
            continue
        yield path


def main() -> int:
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent)
    dangling: list[str] = []
    files = links = 0
    for path in markdown_files(root):
        files += 1
        fenced = False
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if FENCE.match(line):
                fenced = not fenced
            if fenced:
                continue
            for target in LINK.findall(re.sub(r"`[^`]*`", "", line)):
                if re.match(r"^[a-zA-Z][a-zA-Z0-9+.-]*:", target) or target.startswith("#"):
                    continue
                links += 1
                file_part = unquote(target.split("#", 1)[0])
                resolved = (root / file_part.lstrip("/")) if file_part.startswith("/") else (path.parent / file_part)
                if not resolved.exists():
                    dangling.append(f"{path.relative_to(root)}:{number}: {target}")
    for entry in dangling:
        print(entry)
    if dangling:
        print(f"\n{len(dangling)} dangling link(s) in {files} Markdown files.")
        return 1
    print(f"All {links} relative links in {files} Markdown files resolve.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

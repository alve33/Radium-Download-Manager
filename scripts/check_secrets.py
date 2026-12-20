#!/usr/bin/env python3
"""Static plaintext-secret scanner for Radium Download Manager (Section 8.5)."""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC_DIR = ROOT / "src"

PATTERNS = [
    ("aws_access_key", re.compile(r"\bAKIA[0-9A-Z]{16}\b")),
    ("github_pat", re.compile(r"\bgh[pousr]_[A-Za-z0-9_]{30,}\b")),
    ("private_key_pem", re.compile(r"-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----")),
]


def main() -> int:
    hits: list[str] = []
    scanned = 0
    for p in SRC_DIR.rglob("*"):
        if not p.is_file() or "third_party" in p.parts:
            continue
        if p.suffix.lower() not in {".hpp", ".h", ".cpp", ".cc", ".cxx", ".js"}:
            continue
        scanned += 1
        text = p.read_text(encoding="utf-8", errors="ignore")
        for label, rx in PATTERNS:
            for m in rx.finditer(text):
                line = text.count("\n", 0, m.start()) + 1
                hits.append(f"{p.relative_to(ROOT).as_posix()}:{line}: {label}")
    print(f"[check_secrets] Scanned {scanned} source files under src/.")
    if hits:
        for h in hits:
            print(f"  [HIT] {h}")
        return 1
    print("[check_secrets] PASS — no hardcoded secrets detected.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

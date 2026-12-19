#!/usr/bin/env python3
"""Dead-code / unwired-header CI gate for Radium Download Manager (Spec D1).

For every header in src/ (excluding third_party/), checks whether at least one
non-test .cpp/.hpp/.h file outside the header's own .cpp counterpart references
its filename (include). Headers listed in tools/wiring_allowlist.txt are skipped
until their expiry date.
"""
from __future__ import annotations

import datetime as dt
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC_DIR = ROOT / "src"
ALLOWLIST_PATH = ROOT / "scripts" / "wiring_allowlist.txt"

EXCLUDE_PARTS = {"third_party", "build", ".git"}


def load_allowlist() -> dict[str, tuple[str, str]]:
    allowed: dict[str, tuple[str, str]] = {}
    if not ALLOWLIST_PATH.exists():
        return allowed
    for raw in ALLOWLIST_PATH.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("|")]
        rel = parts[0].replace("\\", "/")
        expiry = parts[1] if len(parts) > 1 else ""
        reason = parts[2] if len(parts) > 2 else ""
        allowed[rel] = (expiry, reason)
    return allowed


def collect_sources() -> dict[pathlib.Path, str]:
    files: dict[pathlib.Path, str] = {}
    for p in SRC_DIR.rglob("*"):
        if not p.is_file():
            continue
        if any(part in EXCLUDE_PARTS for part in p.parts):
            continue
        if p.suffix.lower() in {".hpp", ".h", ".cpp", ".cc", ".cxx"}:
            try:
                files[p] = p.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                pass
    return files


def main() -> int:
    files = collect_sources()
    allowlist = load_allowlist()
    include_re = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)

    included_basenames: dict[str, set[pathlib.Path]] = {}
    for path, content in files.items():
        for m in include_re.finditer(content):
            inc = m.group(1).replace("\\", "/")
            base = inc.rsplit("/", 1)[-1]
            included_basenames.setdefault(base, set()).add(path)

    symbol_re = re.compile(
        r"^\s*(?:inline\s+|static\s+|constexpr\s+)*(?:class|struct|enum\s+class)\s+([A-Za-z_][A-Za-z0-9_]*)\b"
        r"|^\s*(?:inline\s+|static\s+)*[A-Za-z_][A-Za-z0-9_:<>]*\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(",
        re.MULTILINE,
    )
    skip_syms = {"if", "for", "while", "switch", "return", "catch", "operator", "main"}

    unwired: list[str] = []
    included_unused: list[str] = []
    expired: list[tuple[str, str]] = []
    today = dt.date.today().isoformat()

    for path in sorted(files):
        if path.suffix.lower() not in {".hpp", ".h"}:
            continue
        rel = path.relative_to(ROOT).as_posix()
        base = path.name
        own_cpp = path.with_suffix(".cpp")
        refs = {r for r in included_basenames.get(base, set()) if r != path and r != own_cpp}
        if not refs:
            if rel in allowlist:
                expiry, _reason = allowlist[rel]
                if expiry and expiry < today:
                    expired.append((rel, expiry))
                continue
            unwired.append(rel)
            continue

        # Symbol call-site verification: catch dead-but-included headers.
        header_text = files[path]
        syms: set[str] = set()
        for sm in symbol_re.finditer(header_text):
            name = sm.group(1) or sm.group(2)
            if name and len(name) >= 4 and name not in skip_syms:
                syms.add(name)
        if syms:
            combined_refs = "\n".join(files[r] for r in refs)
            if not any(re.search(rf"\b{re.escape(sym)}\b", combined_refs) for sym in syms):
                if rel in allowlist:
                    expiry, _reason = allowlist[rel]
                    if expiry and expiry < today:
                        expired.append((rel, expiry))
                    continue
                included_unused.append(rel)

    print(f"[check_wiring] Scanned {len(files)} source/header files under src/.")
    if unwired:
        print(f"[check_wiring] UNWIRED HEADERS ({len(unwired)}) — no non-self include in src/:")
        for rel in unwired:
            print(f"  - {rel}")
    if included_unused:
        print(f"[check_wiring] DEAD-BUT-INCLUDED HEADERS ({len(included_unused)}) — no exported symbol used by includers:")
        for rel in included_unused:
            print(f"  - {rel}")
    if expired:
        print(f"[check_wiring] EXPIRED ALLOWLIST ENTRIES ({len(expired)}):")
        for rel, expiry in expired:
            print(f"  - {rel} (expired {expiry})")

    if unwired or included_unused or expired:
        if "--report-only" in sys.argv:
            return 0
        return 1

    print("[check_wiring] PASS — all headers under src/ are included and called.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

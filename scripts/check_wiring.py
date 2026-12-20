#!/usr/bin/env python3
"""Dead-code / unwired-header CI gate for Radium Download Manager (Spec D1).

For every header in src/ (excluding third_party/), checks:
  1. At least one non-self file in src/ includes it (UNWIRED check).
  2. At least one exported symbol from the header is referenced by its direct
     includers, their matching .cpp implementation files, or transitive
     includers (up to depth 3) (DEAD-BUT-INCLUDED check).

Allowlist format (scripts/wiring_allowlist.txt) requires ALL 6 non-empty fields:
  relative/path.hpp | YYYY-MM-DD | owner | entry_point | proving_test | reason

CI fails on:
  - Any UNWIRED header not in allowlist
  - Any DEAD-BUT-INCLUDED header not in allowlist
  - Any malformed allowlist entry (fewer than 6 fields or blank field)
  - Any expired allowlist entry (expiry < today)
  - Any allowlist entry whose proving_test path does not exist on disk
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


def load_allowlist() -> tuple[dict[str, dict[str, str]], list[str]]:
    allowed: dict[str, dict[str, str]] = {}
    errors: list[str] = []
    if not ALLOWLIST_PATH.exists():
        return allowed, errors
    for lineno, raw in enumerate(ALLOWLIST_PATH.read_text(encoding="utf-8").splitlines(), start=1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("|")]
        if len(parts) != 6 or any(not p for p in parts):
            errors.append(
                f"line {lineno}: expected 6 non-empty '|' fields "
                "(path | YYYY-MM-DD | owner | entry_point | proving_test | reason)"
            )
            continue
        rel, expiry, owner, entry_point, proving_test, reason = parts
        rel = rel.replace("\\", "/")
        if not re.match(r"^\d{4}-\d{2}-\d{2}$", expiry):
            errors.append(f"line {lineno}: invalid ISO expiry date '{expiry}' for {rel}")
            continue
        if not (ROOT / proving_test).exists():
            errors.append(f"line {lineno}: missing proving_test '{proving_test}' for {rel}")
            continue
        allowed[rel] = {
            "expiry": expiry,
            "owner": owner,
            "entry_point": entry_point,
            "proving_test": proving_test,
            "reason": reason,
        }
    return allowed, errors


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


def resolve_consumer_files(
    header_path: pathlib.Path,
    direct_refs: set[pathlib.Path],
    included_basenames: dict[str, set[pathlib.Path]],
    own_cpp: pathlib.Path,
) -> set[pathlib.Path]:
    """Expand direct includers to include their .cpp counterparts and transitive includers."""
    consumers: set[pathlib.Path] = set()
    frontier = set(direct_refs)
    visited = {header_path, own_cpp}
    for _depth in range(3):
        next_frontier: set[pathlib.Path] = set()
        for ref in frontier:
            if ref in visited:
                continue
            visited.add(ref)
            consumers.add(ref)
            if ref.suffix.lower() in {".hpp", ".h"}:
                sib_cpp = ref.with_suffix(".cpp")
                if sib_cpp in included_basenames.get(ref.name, set()):
                    consumers.add(sib_cpp)
                    visited.add(sib_cpp)
                for parent in included_basenames.get(ref.name, set()):
                    if parent not in visited:
                        next_frontier.add(parent)
        frontier = next_frontier
        if not frontier:
            break
    return consumers


def main() -> int:
    files = collect_sources()
    allowlist, allowlist_errors = load_allowlist()
    include_re = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)

    included_basenames: dict[str, set[pathlib.Path]] = {}
    for path, content in files.items():
        for m in include_re.finditer(content):
            inc = m.group(1).replace("\\", "/")
            base = inc.rsplit("/", 1)[-1]
            included_basenames.setdefault(base, set()).add(path)

    # Attribute-aware C++20 symbol regex (handles [[nodiscard]], inline, constexpr, templates).
    symbol_re = re.compile(
        r"^\s*(?:\[\[[^\]]+\]\]\s*)*(?:inline\s+|static\s+|constexpr\s+)*(?:class|struct|enum\s+class)\s+([A-Za-z_][A-Za-z0-9_]*)\b"
        r"|^\s*(?:\[\[[^\]]+\]\]\s*)*(?:inline\s+|static\s+|constexpr\s+|virtual\s+)*[A-Za-z_][A-Za-z0-9_:<> ,&*]*\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(",
        re.MULTILINE,
    )
    skip_syms = {"if", "for", "while", "switch", "return", "catch", "operator", "main"}

    unwired: list[str] = []
    included_unused: list[str] = []
    expired: list[tuple[str, str]] = []
    stale_allowlist: list[str] = []
    today = dt.date.today().isoformat()
    seen_allowlist_hits: set[str] = set()

    for path in sorted(files):
        if path.suffix.lower() not in {".hpp", ".h"}:
            continue
        rel = path.relative_to(ROOT).as_posix()
        base = path.name
        own_cpp = path.with_suffix(".cpp")
        refs = {r for r in included_basenames.get(base, set()) if r != path and r != own_cpp}
        if not refs:
            if rel in allowlist:
                seen_allowlist_hits.add(rel)
                expiry = allowlist[rel]["expiry"]
                if expiry < today:
                    expired.append((rel, expiry))
                continue
            unwired.append(rel)
            continue

        # Symbol call-site verification with .cpp counterpart & transitive resolution.
        header_text = files[path]
        syms: set[str] = set()
        for sm in symbol_re.finditer(header_text):
            name = sm.group(1) or sm.group(2)
            if name and len(name) >= 4 and name not in skip_syms:
                syms.add(name)
        if syms:
            consumers = resolve_consumer_files(path, refs, included_basenames, own_cpp)
            combined_refs = "\n".join(files[r] for r in consumers if r in files)
            if not any(re.search(rf"\b{re.escape(sym)}\b", combined_refs) for sym in syms):
                if rel in allowlist:
                    seen_allowlist_hits.add(rel)
                    expiry = allowlist[rel]["expiry"]
                    if expiry < today:
                        expired.append((rel, expiry))
                    continue
                included_unused.append(rel)

    for rel in sorted(allowlist):
        if rel not in seen_allowlist_hits:
            stale_allowlist.append(rel)

    print(
        f"[check_wiring] Scanned {len(files)} source/header files under src/ "
        f"(allowlist entries: {len(allowlist)})."
    )
    if allowlist_errors:
        print(f"[check_wiring] INVALID ALLOWLIST ENTRIES ({len(allowlist_errors)}):")
        for err in allowlist_errors:
            print(f"  - {err}")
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
    if stale_allowlist:
        print(f"[check_wiring] STALE ALLOWLIST ENTRIES ({len(stale_allowlist)}) — remove them, they now pass:")
        for rel in stale_allowlist:
            print(f"  - {rel}")

    if allowlist_errors or unwired or included_unused or expired or stale_allowlist:
        if "--report-only" in sys.argv:
            print("[check_wiring] WARN: running with --report-only (do not use in CI).")
            return 0
        return 1

    print("[check_wiring] PASS — all headers under src/ are included and called.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

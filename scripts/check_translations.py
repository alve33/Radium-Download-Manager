#!/usr/bin/env python3
"""Blocking translation parity CI gate for translations/desktop.json.

Checks across all locales:
  - Missing keys relative to the base 'en' locale
  - Extra/unknown keys not present in 'en'
  - Empty translated string values
  - Format placeholder mismatches ({name}, %s, %d, %1$s, etc.)
"""
from __future__ import annotations

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CATALOG_PATH = ROOT / "translations" / "desktop.json"
PLACEHOLDER_RE = re.compile(r"\{[^{}]+\}|%[sdif]|%\d+\$[sd]")


def main() -> int:
    if not CATALOG_PATH.exists():
        print(f"::error::Missing translation catalog: {CATALOG_PATH}")
        return 1

    data = json.loads(CATALOG_PATH.read_text(encoding="utf-8"))
    locales = data.get("locales")
    if not isinstance(locales, dict) or "en" not in locales:
        print("::error::translations/desktop.json must contain a 'locales' object with an 'en' base locale.")
        return 1

    base = locales["en"]
    base_keys = set(base.keys())
    errors: list[str] = []

    for lang, mapping in sorted(locales.items()):
        if not isinstance(mapping, dict):
            errors.append(f"{lang}: locale entry is not a JSON object")
            continue
        keys = set(mapping.keys())
        missing = sorted(base_keys - keys)
        extra = sorted(keys - base_keys)
        if missing:
            errors.append(f"{lang}: missing {len(missing)} key(s): {missing[:10]}")
        if extra:
            errors.append(f"{lang}: extra {len(extra)} key(s): {extra[:10]}")
        for key in sorted(base_keys & keys):
            val = mapping[key]
            if not isinstance(val, str) or not val.strip():
                errors.append(f"{lang}: empty or non-string value for key '{key}'")
                continue
            base_ph = sorted(PLACEHOLDER_RE.findall(str(base[key])))
            cur_ph = sorted(PLACEHOLDER_RE.findall(val))
            if base_ph != cur_ph:
                errors.append(f"{lang}: placeholder mismatch for '{key}': expected {base_ph}, got {cur_ph}")

    print(
        f"[check_translations] Checked {len(locales)} locales x {len(base_keys)} keys "
        f"({len(errors)} error(s))."
    )
    if errors:
        for e in errors:
            print(f"  - {e}")
        return 1

    print("[check_translations] PASS — full key and placeholder parity across all locales.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

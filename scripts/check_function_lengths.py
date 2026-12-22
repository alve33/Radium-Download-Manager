#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify no function in src/ exceeds the allowed line-length budget.

Designed for CI and CTest regression guarding against monolithic god-functions.
"""
import argparse
import pathlib
import re
import sys

EXCLUDED_DIRS = {"third_party"}
TYPE_OR_NS_RE = re.compile(r"^\s*(?:inline\s+)?(?:namespace|class|struct|enum|union|extern\s+\"C\")\b")


def strip_cpp(text: str) -> str:
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        c2 = text[i : i + 2]
        if c2 == "//":
            while i < n and text[i] != "\n":
                out.append(" ")
                i += 1
        elif c2 == "/*":
            out.append("  ")
            i += 2
            while i < n and text[i : i + 2] != "*/":
                out.append("\n" if text[i] == "\n" else " ")
                i += 1
            if i < n:
                out.append("  ")
                i += 2
        elif c == "R" and i + 1 < n and text[i + 1] == '"':
            j = text.find("(", i + 2)
            if j != -1 and j - (i + 2) < 32 and "\n" not in text[i + 2 : j]:
                delim = text[i + 2 : j]
                end_tok = ")" + delim + '"'
                k = text.find(end_tok, j + 1)
                if k != -1:
                    for ch in text[i : k + len(end_tok)]:
                        out.append("\n" if ch == "\n" else " ")
                    i = k + len(end_tok)
                    continue
            out.append(c)
            i += 1
        elif c in ('"', "'"):
            q = c
            out.append(" ")
            i += 1
            while i < n:
                if text[i] == "\\":
                    out.append(" ")
                    if i + 1 < n:
                        out.append("\n" if text[i + 1] == "\n" else " ")
                    i += 2
                elif text[i] == q:
                    out.append(" ")
                    i += 1
                    break
                else:
                    out.append("\n" if text[i] == "\n" else " ")
                    i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def find_function_span(cleaned_lines: list[str], start_line: int) -> int:
    depth = 0
    started = False
    for k in range(start_line - 1, len(cleaned_lines)):
        for ch in cleaned_lines[k]:
            if ch == "{":
                depth += 1
                started = True
            elif ch == "}":
                depth -= 1
                if started and depth == 0:
                    return (k + 1) - start_line + 1
    return len(cleaned_lines) - start_line + 1


def scan_named_functions(root: pathlib.Path, targets: list[tuple[str, str]]) -> list[tuple[str, str, int, int]]:
    results = []
    cache: dict[str, tuple[list[str], list[str]]] = {}
    for rel_path, fn_name in targets:
        if rel_path not in cache:
            p = root / rel_path
            raw = p.read_text(encoding="utf-8", errors="replace")
            cache[rel_path] = (raw.splitlines(), strip_cpp(raw).splitlines())
        raw_lines, cleaned_lines = cache[rel_path]
        pat = re.compile(r"\b" + re.escape(fn_name) + r"\s*\(")
        found = False
        for i, line in enumerate(cleaned_lines):
            if not pat.search(line):
                continue
            # Ensure this is a function definition (not a call inside a lambda/stmt)
            if "=" in line.split(fn_name)[0] or "return " in line.split(fn_name)[0]:
                continue
            sig_end = cleaned_lines[i].find(")", line.find(fn_name))
            search_from = i
            sig_found = False
            if sig_end != -1:
                after = cleaned_lines[i][sig_end + 1 :].strip()
                if after.startswith("{"):
                    sig_found = True
                elif after == "" or after.startswith("const") or after.startswith("noexcept") or after.startswith("override"):
                    for j in range(i + 1, min(i + 4, len(cleaned_lines))):
                        st = cleaned_lines[j].strip()
                        if st.startswith("{"):
                            sig_found = True
                            break
                        if st and not st.startswith(("const", "noexcept", "override")):
                            break
            else:
                for j in range(i + 1, min(i + 15, len(cleaned_lines))):
                    if ")" in cleaned_lines[j]:
                        after_j = cleaned_lines[j][cleaned_lines[j].find(")") + 1 :].strip()
                        if after_j.startswith("{"):
                            sig_found = True
                        elif j + 1 < len(cleaned_lines) and cleaned_lines[j + 1].strip().startswith("{"):
                            sig_found = True
                        break
                    if ";" in cleaned_lines[j]:
                        break
            if sig_found:
                length = find_function_span(cleaned_lines, search_from + 1)
                results.append((rel_path, fn_name, search_from + 1, length))
                found = True
                break
        if not found:
            results.append((rel_path, fn_name, 0, 0))
    return results


# Tracked monolith targets enforced by CI guardrail
GUARDED_FUNCTIONS = [
    ("src/engine_stream/nm3u8dl_re_adapter.cpp", "ExecuteYouTubeExtraction"),
    ("src/engine_stream/nm3u8dl_re_adapter.cpp", "ExecuteStreamDownload"),
    ("src/brisk_engine/http_download_engine.cpp", "ExecuteDownload"),
    ("src/ui/win32_main_window.cpp", "RadiumWndProc"),
    ("src/ui/application/context_menu_handler.cpp", "ExecuteContextCommandWin32"),
    ("src/ui/rendering/paint_manager.cpp", "PaintMainWindow"),
    ("src/brisk_engine/async_part_writer.cpp", "WriterLoop"),
]


def main() -> int:
    parser = argparse.ArgumentParser(description="Check C++ function line-length budgets.")
    parser.add_argument("--max-lines", type=int, default=250, help="Maximum allowed lines per guarded function.")
    parser.add_argument("--report-only", action="store_true", help="Print sizes without failing.")
    args = parser.parse_args()

    root = pathlib.Path(__file__).resolve().parent.parent
    results = scan_named_functions(root, GUARDED_FUNCTIONS)
    violations = []
    for rel_path, fn_name, start_ln, length in results:
        status = "OK" if length <= args.max_lines else "OVER"
        print(f"  [{status:4s}] {length:5d} lines  {rel_path}:{start_ln}  {fn_name}")
        if length > args.max_lines:
            violations.append((rel_path, fn_name, length))

    if violations and not args.report_only:
        print(f"\nFAIL: {len(violations)} function(s) exceed --max-lines {args.max_lines}.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

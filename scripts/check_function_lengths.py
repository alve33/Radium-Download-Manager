#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify no function in the guarded C++ source files exceeds the allowed line budget.

Scans ALL function definitions (including extracted helpers and sub-handlers) inside
the tracked files and exits non-zero if any function exceeds --max-lines.
"""
import argparse
import pathlib
import re
import sys

GUARDED_FILES = [
    "src/engine_stream/nm3u8dl_re_adapter.cpp",
    "src/brisk_engine/http_download_engine.cpp",
    "src/brisk_engine/async_part_writer.cpp",
    "src/ui/win32_main_window.cpp",
    "src/ui/application/context_menu_handler.cpp",
    "src/ui/rendering/paint_manager.cpp",
]

FUNC_DEF_RE = re.compile(
    r"^\s*(?:static\s+|inline\s+|constexpr\s+|virtual\s+|explicit\s+)*"
    r"(?:(?:bool|void|int|size_t|uint32_t|uint64_t|int64_t|double|float|LRESULT|HRESULT|HANDLE|DWORD|"
    r"std::\S+|Result<[^>]+>|HeaderAction|DirectSlab|InFlightWrite|CoalesceBuf|Nm3u8dlReAdapter::\S+|"
    r"HttpDownloadEngine::\S+|AsyncPartWriter::\S+|DesktopView::\S+|"
    r"[A-Z][A-Za-z0-9_:]*(?:<[^>]+>)?)\s*(?:CALLBACK\s+|__stdcall\s+)?[*&]?\s+)?"
    r"([A-Za-z_][A-Za-z0-9_]*(?:::[A-Za-z_][A-Za-z0-9_]*)*)\s*\("
)
SKIP_KEYWORDS = {
    "if", "else", "for", "while", "switch", "catch", "return", "sizeof", "alignof",
    "decltype", "static_assert", "defined", "namespace", "class", "struct", "enum",
}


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


def find_closing_brace(cleaned_lines: list[str], open_line: int) -> int:
    depth = 0
    started = False
    for k in range(open_line, len(cleaned_lines)):
        for ch in cleaned_lines[k]:
            if ch == "{":
                depth += 1
                started = True
            elif ch == "}":
                depth -= 1
                if started and depth == 0:
                    return k
    return len(cleaned_lines) - 1


def scan_file(path: pathlib.Path, rel_path: str) -> list[tuple[str, str, int, int]]:
    raw_lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    cleaned_lines = strip_cpp("\n".join(raw_lines)).splitlines()

    results = []
    # Track brace depth to only inspect namespace-level / class-level definitions (not lambdas/calls)
    depth = 0
    i = 0
    n = len(cleaned_lines)
    while i < n:
        line = cleaned_lines[i]
        stripped = line.strip()
        if depth <= 1 and stripped and not stripped.startswith("#"):
            # Skip namespace / struct / class declarations
            if not re.match(r"^(?:namespace|class|struct|enum|union)\b", stripped):
                m = FUNC_DEF_RE.match(stripped)
                if m:
                    fn_name = m.group(1).split("::")[-1]
                    if fn_name not in SKIP_KEYWORDS and "=" not in stripped.split("(")[0]:
                        # Confirm this is a definition (matching ')' followed by '{' before ';')
                        paren_d = 0
                        p_started = False
                        end_sig = -1
                        pos_close = -1
                        for j in range(i, min(i + 20, n)):
                            for idx_c, ch in enumerate(cleaned_lines[j]):
                                if ch == "(":
                                    paren_d += 1
                                    p_started = True
                                elif ch == ")":
                                    paren_d -= 1
                                    if p_started and paren_d == 0:
                                        end_sig = j
                                        pos_close = idx_c
                                        break
                            if end_sig != -1:
                                break
                        if end_sig != -1:
                            tail = cleaned_lines[end_sig][pos_close + 1 :].strip()
                            is_def = False
                            if tail.startswith("{"):
                                is_def = True
                            elif tail.endswith(";") or "=" in tail:
                                is_def = False
                            elif end_sig + 1 < n:
                                nxt = cleaned_lines[end_sig + 1].strip()
                                if nxt.startswith("{"):
                                    is_def = True
                            if is_def:
                                close_line = find_closing_brace(cleaned_lines, i)
                                length = close_line - i + 1
                                results.append((rel_path, m.group(1), i + 1, length))
                                # Advance past this function body
                                for k in range(i, close_line + 1):
                                    for ch in cleaned_lines[k]:
                                        if ch == "{":
                                            depth += 1
                                        elif ch == "}":
                                            depth = max(0, depth - 1)
                                i = close_line + 1
                                continue
        for ch in line:
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth = max(0, depth - 1)
        i += 1
    return results


def main() -> int:
    parser = argparse.ArgumentParser(description="Check C++ function line-length budgets across guarded files.")
    parser.add_argument("--max-lines", type=int, default=250, help="Maximum allowed lines per function.")
    parser.add_argument("--report-only", action="store_true", help="Print sizes without failing.")
    args = parser.parse_args()

    root = pathlib.Path(__file__).resolve().parent.parent
    violations = []
    total_fns = 0
    for rel_path in GUARDED_FILES:
        p = root / rel_path
        if not p.exists():
            print(f"WARN: guarded file missing: {rel_path}", file=sys.stderr)
            continue
        for _, fn_name, start_ln, length in scan_file(p, rel_path):
            total_fns += 1
            if length > args.max_lines:
                print(f"  [OVER] {length:5d} lines  {rel_path}:{start_ln}  {fn_name}")
                violations.append((rel_path, fn_name, length))

    if not violations:
        print(f"[check_function_lengths] PASS — scanned {total_fns} function(s) across {len(GUARDED_FILES)} file(s); max budget {args.max_lines} lines.")
        return 0

    if args.report_only:
        print(f"[check_function_lengths] REPORT — {len(violations)} function(s) exceed --max-lines {args.max_lines}.")
        return 0

    print(f"\nFAIL: {len(violations)} function(s) exceed --max-lines {args.max_lines}.", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())

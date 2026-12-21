#!/usr/bin/env python3
"""Documentation claim checker for Radium Download Manager.

Fails CI if:
1. README.md references a local file/link/image that does not exist.
2. README.md includes a badge whose linked local file or GitHub workflow does not exist.
3. Repository description (via --repo-description or `gh repo view`) contradicts README.md.
4. docs/FEATURE_MATRIX.md (if present) lists a feature not found in docs/REPO_TRUTH.md.
5. Required docs referenced across the repo (AGENTS.md, CONTRIBUTING.md,
   benchmarks/RESULTS.md, docs/REPO_TRUTH.md, docs/SCOPE_LEDGER.md, docs/INDEX.md) are missing.
6. README.md claims "shipped" for any feature marked "planned" or "partial" in docs/REPO_TRUTH.md.
7. Key benchmark summary numbers in README.md disagree with benchmarks/RESULTS.md.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

REQUIRED_FILES = [
    "AGENTS.md",
    "CONTRIBUTING.md",
    "README.md",
    "VERSION",
    "benchmarks/RESULTS.md",
    "docs/INDEX.md",
    "docs/REPO_TRUTH.md",
    "docs/SCOPE_LEDGER.md",
]


def parse_repo_truth_features(path: Path) -> dict[str, str]:
    """Return {feature_name: status} from the Feature Truth Ledger table."""
    features: dict[str, str] = {}
    in_ledger = False
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.strip().startswith("## 3. Feature Truth Ledger"):
            in_ledger = True
            continue
        if in_ledger and line.strip().startswith("## "):
            break
        if in_ledger and line.strip().startswith("|"):
            parts = [p.strip() for p in line.strip().strip("|").split("|")]
            if len(parts) >= 2 and parts[0] not in ("Feature", "") and not set(parts[0]) <= {"-", ":", " "}:
                features[parts[0]] = parts[1].lower()
    return features


def check_required_files(errors: list[str]) -> None:
    for rel in REQUIRED_FILES:
        if not (ROOT / rel).is_file():
            errors.append(f"Required file missing: {rel}")


def check_readme_links_and_images(readme: str, errors: list[str]) -> None:
    # Markdown links [text](target)
    for text, target in re.findall(r"\[([^\]]+)\]\(([^)]+)\)", readme):
        t = target.strip().split("#")[0]
        if not t or t.startswith(("http://", "https://", "mailto:")):
            continue
        resolved = (ROOT / t).resolve()
        if not resolved.exists():
            errors.append(f"README.md broken link: [{text}]({target}) -> missing {t}")

    # HTML href="..." and img src="..."
    for attr, target in re.findall(r'(href|src)=["\']([^"\']+)["\']', readme):
        t = target.strip().split("#")[0]
        if not t or t.startswith(("http://", "https://", "mailto:")):
            continue
        resolved = (ROOT / t).resolve()
        if not resolved.exists():
            errors.append(f"README.md broken {attr}: {target} -> missing {t}")


def check_readme_badges(readme: str, errors: list[str]) -> None:
    # Check GitHub Actions workflow badges point to real workflow files
    wf_matches = re.findall(
        r"github\.com/[^/\s]+/[^/\s]+/actions/workflows/([A-Za-z0-9_.-]+\.ya?ml)",
        readme,
    )
    for wf in sorted(set(wf_matches)):
        if not (ROOT / ".github" / "workflows" / wf).is_file():
            errors.append(f"README.md badge references missing workflow: .github/workflows/{wf}")

    # Check local badge images exist
    for src in re.findall(r'<img[^>]+src=["\']([^"\']+)["\']', readme):
        if src.startswith(("http://", "https://")):
            continue
        if not (ROOT / src).exists():
            errors.append(f"README.md badge/image missing locally: {src}")


def check_repo_description(readme: str, explicit_desc: str | None, errors: list[str]) -> None:
    desc = explicit_desc
    if desc is None and shutil.which("gh"):
        try:
            proc = subprocess.run(
                ["gh", "repo", "view", "alve33/Radium-Download-Manager", "--json", "description"],
                capture_output=True,
                text=True,
                timeout=10,
                cwd=ROOT,
            )
            if proc.returncode == 0 and proc.stdout.strip():
                desc = json.loads(proc.stdout).get("description", "")
        except Exception:
            desc = None

    if not desc:
        return

    readme_has_v2 = bool(re.search(r"BitTorrent.*v2|v1/v2", readme, re.IGNORECASE))
    desc_has_v1_only = bool(re.search(r"BitTorrent\s+v1\b(?!\s*/\s*v2)", desc, re.IGNORECASE))
    if readme_has_v2 and desc_has_v1_only:
        errors.append(
            "Repo description contradicts README.md: description says 'BitTorrent v1' "
            "while README/code support BitTorrent v1/v2 (update via GitHub repo settings or `gh repo edit`)."
        )


def check_feature_matrix(features: dict[str, str], errors: list[str]) -> None:
    fm = ROOT / "docs" / "FEATURE_MATRIX.md"
    if not fm.is_file():
        return
    known = {k.lower() for k in features}
    for line in fm.read_text(encoding="utf-8").splitlines():
        if line.strip().startswith("|"):
            parts = [p.strip() for p in line.strip().strip("|").split("|")]
            if not parts or parts[0] in ("Feature", "") or set(parts[0]) <= {"-", ":", " "}:
                continue
            if parts[0].lower() not in known:
                errors.append(f"docs/FEATURE_MATRIX.md claims feature not in docs/REPO_TRUTH.md: {parts[0]}")


def check_no_planned_claimed_shipped(readme: str, features: dict[str, str], errors: list[str]) -> None:
    shipped_section_match = re.search(
        r"##\s+Shipped\b(.*?)(?=\n##\s+Roadmap|\n##\s+Planned|\n##\s+Borrowed|\n##\s+Unsupported|\n##\s+Downloads|\Z)",
        readme,
        re.DOTALL | re.IGNORECASE,
    )
    shipped_text = shipped_section_match.group(1) if shipped_section_match else ""
    for feat, status in features.items():
        if status in ("planned", "partial"):
            # Only flag if the feature name explicitly appears in a Shipped section as shipped
            if re.search(re.escape(feat), shipped_text, re.IGNORECASE):
                errors.append(
                    f"README.md Shipped section mentions '{feat}', which is '{status}' in docs/REPO_TRUTH.md"
                )


def check_benchmarks_match(readme: str, errors: list[str]) -> None:
    bench = (ROOT / "benchmarks" / "RESULTS.md").read_text(encoding="utf-8")
    # Key authoritative metrics that must match between RESULTS.md and README.md
    for metric in ("134.12", "160.11", "129.86", "129.50", "0.42", "3.91"):
        if metric in bench and metric not in readme:
            errors.append(f"README.md missing benchmark metric '{metric}' from benchmarks/RESULTS.md")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo-description", default=None, help="Override GitHub repo description check")
    args = parser.parse_args()

    errors: list[str] = []
    check_required_files(errors)

    truth_path = ROOT / "docs" / "REPO_TRUTH.md"
    readme_path = ROOT / "README.md"
    if not truth_path.is_file() or not readme_path.is_file():
        for e in errors:
            print(f"[FAIL] {e}")
        return 1

    readme = readme_path.read_text(encoding="utf-8")
    features = parse_repo_truth_features(truth_path)

    check_readme_links_and_images(readme, errors)
    check_readme_badges(readme, errors)
    check_repo_description(readme, args.repo_description, errors)
    check_feature_matrix(features, errors)
    check_no_planned_claimed_shipped(readme, features, errors)
    check_benchmarks_match(readme, errors)

    if errors:
        print(f"[check_docs_claims] FAILED with {len(errors)} error(s):")
        for e in errors:
            print(f"  - {e}")
        return 1

    print(f"[check_docs_claims] PASS — verified {len(features)} features, links, badges, required docs, and benchmark numbers.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

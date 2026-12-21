# Contributing to Radium Download Manager

**Document Status:** Proposed Contribution Policy  
**Last Reviewed:** 2026-10-16  
**Related Documents:** [AGENTS.md](AGENTS.md), [docs/REPO_TRUTH.md](docs/REPO_TRUTH.md), [docs/SCOPE_LEDGER.md](docs/SCOPE_LEDGER.md), [docs/ARCHITECTURE_BOUNDARIES.md](docs/ARCHITECTURE_BOUNDARIES.md)

---

## 1. Before You Begin

1. Read [README.md](README.md) and [docs/INDEX.md](docs/INDEX.md) to understand the current project phase and architecture.
2. Check [docs/REPO_TRUTH.md](docs/REPO_TRUTH.md) and [docs/SCOPE_LEDGER.md](docs/SCOPE_LEDGER.md) to see which features are shipped, wired, planned, borrowed, or unsupported.
3. If you are using an AI coding assistant or autonomous agent, ensure it reads [AGENTS.md](AGENTS.md) before modifying any file.
4. For architectural rules and layer boundaries, review [docs/ARCHITECTURE_BOUNDARIES.md](docs/ARCHITECTURE_BOUNDARIES.md) before opening a pull request.

---

## 2. Development Workflow

### 2.1 Branch Naming
Use descriptive branch prefixes tied to roadmap milestones or issue numbers:
- `feat/m1-winhttp-engine` — New feature implementation tied to a requirement ID (`FR-xxx`).
- `fix/ipc-pipe-reconnect` — Bug fix with regression test.
- `sec/path-sanitization` — Security hardening tied to [SECURITY.md](SECURITY.md) and [docs/SECURITY_SECRET_AUDIT.md](docs/SECURITY_SECRET_AUDIT.md).
- `docs/adr-update` — Documentation or ADR updates.
- `test/hls-discontinuity` — Test harness or fixture additions.

### 2.2 Commit Message Conventions
Follow Conventional Commits with explicit requirement or risk references where applicable:
```text
feat(engine-http): implement dynamic work-stealing byte range split (FR-003)

- Split largest remaining active segment when a worker finishes its range
- Enforce 1 MiB minimum split remainder to avoid tail thrashing
- Checkpoint segment split atomically in SQLite task_segments table

Refs: FR-003, ADR-0005
```

---

## 3. Code Review & Pull Request Requirements

Every pull request must satisfy the following gates before merge:

1. **Scope & Traceability:** Confirm the change aligns with [docs/SCOPE_LEDGER.md](docs/SCOPE_LEDGER.md) and [docs/REPO_TRUTH.md](docs/REPO_TRUTH.md).
2. **Documentation Synchronization:** Update [docs/REPO_TRUTH.md](docs/REPO_TRUTH.md) and [docs/SCOPE_LEDGER.md](docs/SCOPE_LEDGER.md) when implementation or verification status changes, and ensure `python scripts/check_docs_claims.py` passes.
3. **Security Checklist:**
   - If the PR touches IPC (`src/ipc/`), subprocess spawning (`CreateProcessW`), file path resolution, or browser extension message handling, verify compliance with [SECURITY.md](SECURITY.md) and [docs/SECURITY_SECRET_AUDIT.md](docs/SECURITY_SECRET_AUDIT.md).
   - Confirm no sensitive headers (`Cookie`, `Authorization`) are written to logs or passed on process command lines.
4. **Honest Test Reporting:** State clearly in the PR description:
   - What tests were executed and on which OS/browser versions.
   - What scenarios remain unverified and why.

---

## 4. Dependency & Third-Party Code Policy

1. Do not introduce new third-party libraries without updating [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and [NOTICE](NOTICE).
2. Any adapted algorithm or code from upstream projects ([Brisk](https://github.com/BrisklyDev/brisk), [Cat Catch](https://github.com/xifangczy/cat-catch), [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE)) must document its exact upstream repository URL, commit SHA/tag, and license in the file header and in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

---

## 5. Reporting Issues

- **Bug Reports:** Include Windows 11 build number (`winver`), browser name and version, extension version, sanitized task log (redacting cookies/tokens per [docs/SECURITY_SECRET_AUDIT.md](docs/SECURITY_SECRET_AUDIT.md)), and whether the failure occurred on an ordinary HTTP download or an HLS/DASH stream.
- **Security Vulnerabilities:** Do not post exploitable RCE, path traversal, or local privilege escalation payloads in public issues. Follow the reporting policy in [SECURITY.md](SECURITY.md).

---

## 6. Contribution Licensing

By submitting a contribution to this repository, you agree that your contribution is licensed under the project's primary license (**Apache License, Version 2.0**, `Apache-2.0`), as detailed in [LICENSE](LICENSE).

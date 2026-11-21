"""Contract tests for scripts/dojo_cli.py using isolated temporary fixture repos."""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
CLI_SCRIPT = REPO_ROOT / "scripts" / "dojo_cli.py"


def run_cli(repo: Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(CLI_SCRIPT), "--repo", str(repo), *args],
        capture_output=True,
        text=True,
    )


def make_fixture_repo(tmp_path: Path) -> Path:
    repo = tmp_path / "dojo-fixture"
    (repo / "practice" / "banks").mkdir(parents=True)
    (repo / "Review sessions").mkdir(parents=True)
    (repo / "scripts").mkdir(parents=True)

    shutil.copy2(REPO_ROOT / "scripts" / "progress.py", repo / "scripts" / "progress.py")

    (repo / "practice" / "roadmap.md").write_text(
        """---
status: active
current_stage: 0-diagnostic
last_reviewed: 2026-09-29
---

# Readiness roadmap

## Current position

- **Current stage:** 0. Diagnostic
- **Current activity:** baseline

## Stage map

| Stage | Name | Anchor material | Ready gate | Default status |
|---:|---|---|---|---|
| 0 | Diagnostic | D01-D05 | One honest baseline | Current |
| 1 | C++17 core | C01-C12, P01-P06 | Ten solid prompts | Next |
""",
        encoding="utf-8",
    )

    (repo / "practice" / "goals.md").write_text(
        """# Goals

## Active targets

- Complete one D01-D05 diagnostic: not started
- Verification: add a real result to `practice/review-log.md`
""",
        encoding="utf-8",
    )

    (repo / "practice" / "cs-bank.md").write_text(
        """# CS bank

| Area | Item | Status |
|---|---|---|
| Complexity | Big-O basics | new |

### Diagnostic

| ID | Prompt | Pass condition | Status |
|---|---|---|---|
| D01 | Predict int pointer/ref output. | Predict output. This is rung `C01.1`. |
| D01b | Value vs const ref. | Count copies. This is rung `C01.2`. |
| D01c | Destruction order. | Predict order. This is rung `C01.3`. |
| D02 | Trace vector invalidation. | Repair UB. | new |
| D03 | Diagnose partial recv. | Handle EOF/EAGAIN. | new |

### C++17 core

| ID | Prompt | Pass condition | Status |
|---|---|---|---|
| C01 | Lifetime semantics. | Pass `C01.1`, `C01.2`, or `C01.3`. | new |
| C02 | Const and references. | Explain mutations. | new |
""",
        encoding="utf-8",
    )

    (repo / "practice" / "banks" / "index.md").write_text("# Banks\n", encoding="utf-8")
    (repo / "practice" / "banks" / "ai-platform.md").write_text(
        """# AI/platform bank

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| AI-001 | explain | foundation | Explain RAG evals | Give metric | local | new |
""",
        encoding="utf-8",
    )
    (repo / "practice" / "banks" / "debugging-testing.md").write_text(
        """# Debugging bank

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| DBG-001 | debug | foundation | Diagnose UAF | Fix and test | local | new |
""",
        encoding="utf-8",
    )

    (repo / "practice" / "exercises.json").write_text(
        json.dumps(
            {
                "version": 2,
                "modules": [
                    {"id": "D01", "title": "One object", "summary": "s", "answerKind": "output", "variants": [{"id": "D01"}, {"id": "D01-2"}]},
                    {"id": "D01b", "title": "Borrow", "summary": "s", "answerKind": "output", "variants": [{"id": "D01b"}]},
                ],
            }
        ),
        encoding="utf-8",
    )

    (repo / "practice" / "review-log.md").write_text(
        """# Review log

<!-- Entries below this line. -->

## 2026-10-22 - D01

- Stage: 0. Diagnostic
- Rung: C01.1
- Mode: explain
- Attempt: guided
- Result: pass
- Hints: 1 hint
- Evidence: guided pass; attempt-id=guided-1
- Status: new -> drilling
- Next review: 2026-10-22
<!-- dojo-attempt:guided-1 -->

## 2026-10-22 - D01

- Stage: 0. Diagnostic
- Rung: C01.1
- Mode: explain
- Attempt: independent
- Result: pass
- Hints: none
- Evidence: clean pass; attempt-id=indep-1
- Status: drilling -> drilling
- Next review: 2026-10-25
<!-- dojo-attempt:indep-1 -->
""",
        encoding="utf-8",
    )

    (repo / "practice" / "log.md").write_text(
        """# Practice log

<!-- Entries below this line. -->
""",
        encoding="utf-8",
    )

    (repo / "Review sessions" / "session1-22-10-2026.json").write_text(
        json.dumps(
            {
                "date": "22-10-2026",
                "session_number": 1,
                "elapsed_seconds": 900,
                "questions": [{"slug": "two-sum", "category": "Arrays", "result": "solved clean"}],
            }
        ),
        encoding="utf-8",
    )

    (repo / "Review sessions" / ".attempts.json").write_text(
        json.dumps(
            {
                "version": 1,
                "attempts": [
                    {"id": "open-1", "rowId": "D01b", "rung": "C01.2", "mode": "explain", "closedOutcome": ""},
                    {"id": "closed-1", "rowId": "D01", "rung": "C01.1", "mode": "explain", "closedOutcome": "pass"},
                ],
            }
        ),
        encoding="utf-8",
    )
    return repo


def test_status_parses_overdue_calibration_and_excludes_ai_platform(tmp_path: Path) -> None:
    repo = make_fixture_repo(tmp_path)
    proc = run_cli(repo, "status", "--date", "2026-10-28", "--json")
    assert proc.returncode == 0, proc.stderr
    data = json.loads(proc.stdout)

    assert data["roadmap"]["current_stage_number"] == 0
    assert data["calibration"]["c01_1_passed"] is True
    assert data["sessions_summary"]["sessions_count"] == 1
    assert data["sessions_summary"]["days_since_last_session"] == 6
    assert len(data["open_attempts"]) == 1
    assert data["open_attempts"][0]["item_id"] == "D01b"

    assert len(data["due_reviews"]) == 1
    assert data["due_reviews"][0]["item_id"] == "D01"
    assert data["due_reviews"][0]["days_overdue"] == 3
    assert data["item_states"]["D01@C01.1"]["independent_passes_since_reset"] == 1

    rec_ids = [r["item_id"] for r in data["recommended_targets"]]
    assert rec_ids[0] == "D01"
    assert "D01b" in rec_ids
    assert "AI-001" not in rec_ids


def test_solid_rule_requires_three_independent_passes_and_seven_day_delay(tmp_path: Path) -> None:
    repo = make_fixture_repo(tmp_path)

    # 2nd independent pass only 2 days later -> still drilling
    p2 = run_cli(
        repo,
        "log-attempt",
        "--id", "D01", "--rung", "C01.1", "--exercise", "D01-2",
        "--mode", "explain", "--attempt", "independent", "--result", "pass",
        "--evidence", "second pass", "--date", "2026-10-24", "--attempt-id", "indep-2",
    )
    assert p2.returncode == 0, p2.stderr
    assert json.loads(p2.stdout)["status_after"] == "drilling"

    # 3rd independent pass only 2 days after 2nd -> still drilling (no >=7d delay yet!)
    p3 = run_cli(
        repo,
        "log-attempt",
        "--id", "D01", "--rung", "C01.1", "--exercise", "D01",
        "--mode", "explain", "--attempt", "independent", "--result", "pass",
        "--evidence", "third pass too soon", "--date", "2026-10-26", "--attempt-id", "indep-3",
    )
    assert p3.returncode == 0, p3.stderr
    d3 = json.loads(p3.stdout)
    assert d3["status_after"] == "drilling"
    assert d3["delayed_review_satisfied"] is False

    # 4th independent pass 8 days later -> reaches solid!
    p4 = run_cli(
        repo,
        "log-attempt",
        "--id", "D01", "--rung", "C01.1", "--exercise", "D01-2",
        "--mode", "explain", "--attempt", "independent", "--result", "pass",
        "--evidence", "delayed pass", "--date", "2026-11-03", "--attempt-id", "indep-4",
        "--update-bank",
    )
    assert p4.returncode == 0, p4.stderr
    d4 = json.loads(p4.stdout)
    assert d4["status_after"] == "solid"
    assert d4["delayed_review_satisfied"] is True
    assert "| D01 |" in (repo / "practice" / "cs-bank.md").read_text(encoding="utf-8")
    assert "| solid |" in (repo / "practice" / "cs-bank.md").read_text(encoding="utf-8")

    # Failed independent pass after solid demotes back to drilling and resets pass streak
    p5 = run_cli(
        repo,
        "log-attempt",
        "--id", "D01", "--rung", "C01.1", "--exercise", "D01",
        "--mode", "explain", "--attempt", "independent", "--result", "fail",
        "--evidence", "missed ref mutation", "--date", "2026-11-10", "--attempt-id", "indep-5",
        "--update-bank",
    )
    assert p5.returncode == 0, p5.stderr
    d5 = json.loads(p5.stdout)
    assert d5["status_before"] == "solid"
    assert d5["status_after"] == "drilling"
    assert d5["independent_passes_since_reset"] == 0


def test_per_rung_isolation(tmp_path: Path) -> None:
    repo = make_fixture_repo(tmp_path)
    for idx, d in enumerate(["2026-10-01", "2026-10-04", "2026-10-12"], start=1):
        p = run_cli(
            repo,
            "log-attempt",
            "--id", "C01", "--rung", "C01.3",
            "--mode", "explain", "--attempt", "independent", "--result", "pass",
            "--evidence", f"rung3 pass {idx}", "--date", d, "--attempt-id", f"c01-3-{idx}",
        )
        assert p.returncode == 0, p.stderr

    status = json.loads(run_cli(repo, "status", "--date", "2026-10-15").stdout)
    assert status["item_states"]["C01@C01.3"]["status"] == "solid"
    assert "C01@C01.1" not in status["item_states"]


def test_log_attempt_validations_dry_run_append_only_and_progress(tmp_path: Path) -> None:
    repo = make_fixture_repo(tmp_path)
    review_log = repo / "practice" / "review-log.md"
    before_bytes = review_log.read_bytes()

    # Missing required --rung fails exit 2
    bad_rung = run_cli(
        repo, "log-attempt", "--id", "D01", "--exercise", "D01",
        "--mode", "explain", "--attempt", "independent", "--result", "pass", "--evidence", "ok",
    )
    assert bad_rung.returncode == 2

    # Invalid --exercise variant fails exit 2
    bad_var = run_cli(
        repo, "log-attempt", "--id", "D01", "--rung", "C01.1", "--exercise", "D01-999",
        "--mode", "explain", "--attempt", "independent", "--result", "pass", "--evidence", "ok",
    )
    assert bad_var.returncode == 2

    # Duplicate attempt-id rejected
    dup = run_cli(
        repo, "log-attempt", "--id", "D01", "--rung", "C01.1", "--exercise", "D01",
        "--mode", "explain", "--attempt", "independent", "--result", "pass", "--evidence", "ok",
        "--attempt-id", "indep-1",
    )
    assert dup.returncode == 2

    # Dry-run writes nothing
    dry = run_cli(
        repo, "log-attempt", "--id", "D02",
        "--mode", "debug", "--attempt", "independent", "--result", "pass", "--evidence", "fixed UB",
        "--date", "2026-10-28", "--update-bank", "--dry-run",
    )
    assert dry.returncode == 0, dry.stderr
    assert review_log.read_bytes() == before_bytes
    assert not (repo / "PROGRESS.md").exists()

    # Real run strictly appends and regenerates fixture PROGRESS.md (never real repo)
    real = run_cli(
        repo, "log-attempt", "--id", "D02",
        "--mode", "debug", "--attempt", "independent", "--result", "pass", "--evidence", "fixed UB",
        "--date", "2026-10-28", "--attempt-id", "d02-1", "--update-bank",
    )
    assert real.returncode == 0, real.stderr
    after_bytes = review_log.read_bytes()
    assert after_bytes.startswith(before_bytes)
    assert b"<!-- dojo-attempt:d02-1 -->" in after_bytes
    assert (repo / "PROGRESS.md").is_file()


def test_log_session_doctor_and_missing_judge(tmp_path: Path) -> None:
    repo = make_fixture_repo(tmp_path)
    log_path = repo / "practice" / "log.md"
    before = log_path.read_text(encoding="utf-8")

    dry = run_cli(
        repo, "log-session", "--mode", "CS", "--problems", "D01 -> pass",
        "--reasoning", "clear on value copy", "--next-session", "D01b",
        "--date", "2026-10-28", "--dry-run",
    )
    assert dry.returncode == 0, dry.stderr
    assert log_path.read_text(encoding="utf-8") == before

    written = run_cli(
        repo, "log-session", "--mode", "CS", "--problems", "D01 -> pass",
        "--reasoning", "clear on value copy", "--next-session", "D01b",
        "--date", "2026-10-28",
    )
    assert written.returncode == 0, written.stderr
    after = log_path.read_text(encoding="utf-8")
    assert after.startswith(before)
    assert "## 2026-10-28 - CS" in after

    doc = json.loads(run_cli(repo, "doctor").stdout)
    assert doc["all_required_files_present"] is True
    assert doc["exercises_valid"] is True
    assert doc["judge_built"] is False

    missing_judge = run_cli(repo, "judge", "two-sum", "foo.cpp")
    assert missing_judge.returncode == 1
    assert "cmake -S judge -B judge/build" in missing_judge.stderr

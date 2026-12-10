#!/Users/nguyenhuyvu/.pyenv/versions/3.11.8/bin/python3
"""Deterministic agent-native state, logging, and judge CLI for dojo.

Reads and validates practice/roadmap.md, practice/review-log.md, practice/goals.md,
practice/cs-bank.md, practice/banks/*.md, practice/exercises.json, and
Review sessions/*.json without requiring agents to scrape or hand-edit markdown.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import uuid
from collections import Counter
from dataclasses import dataclass
from datetime import date, datetime, timedelta
from pathlib import Path
from typing import Any

SCHEMA_VERSION = "1.0"
VALID_MODES = ("explain", "code", "debug", "design", "measure", "defend")
VALID_ATTEMPTS = ("independent", "guided", "repair")
VALID_RESULTS = ("pass", "partial", "fail")
VALID_SESSION_MODES = ("coding", "CS", "mixed")
VALID_STAGE_OUTCOMES = ("advance", "repeat", "regress", "unchanged")

# Explicit Stage 0 rung mapping declared in practice/roadmap.md & practice/cs-bank.md.
KNOWN_RUNGS: dict[str, list[str]] = {
    "D01": ["C01.1"],
    "D01b": ["C01.2"],
    "D01c": ["C01.3"],
    "C01": ["C01.1", "C01.2", "C01.3"],
}

ENTRY_HEADING_RE = re.compile(r"^##\s+(\d{4}-\d{2}-\d{2})\s+-\s+(.+?)\s*$")
ATTEMPT_COMMENT_RE = re.compile(r"<!--\s*dojo-attempt:([^\s>]+)\s*-->")
RUNG_CODE_RE = re.compile(r"`([A-Z]\d+\.\d+)`")
STAGE_ANCHORS_ORDER: dict[int, list[str]] = {
    0: ["D01", "D01b", "D01c", "D02", "D03", "D04", "D05"],
    1: [f"C{i:02d}" for i in range(1, 13)] + [f"P{i:02d}" for i in range(1, 7)],
    2: [f"L{i:02d}" for i in range(1, 10)],
    3: [f"ALG-{i:03d}" for i in range(1, 41)],
    4: [f"DBG-{i:03d}" for i in range(1, 31)],
    5: [f"CON-{i:03d}" for i in range(1, 26)],
    6: [f"PRJ-{i:03d}" for i in range(1, 21)],
}


def default_repo_root() -> Path:
    return Path(__file__).resolve().parent.parent


def parse_iso_date(raw: str) -> date | None:
    text = raw.strip()
    try:
        return datetime.strptime(text, "%Y-%m-%d").date()
    except ValueError:
        return None


def parse_roadmap(repo: Path) -> dict[str, Any]:
    path = repo / "practice" / "roadmap.md"
    if not path.is_file():
        return {"exists": False}
    text = path.read_text(encoding="utf-8")
    frontmatter: dict[str, str] = {}
    if text.startswith("---\n"):
        end = text.find("\n---\n", 4)
        if end != -1:
            for line in text[4:end].splitlines():
                if ":" in line:
                    k, v = line.split(":", 1)
                    frontmatter[k.strip()] = v.strip()

    current_stage_label = ""
    current_activity = ""
    for line in text.splitlines():
        if line.startswith("- **Current stage:**"):
            current_stage_label = line.split("**Current stage:**", 1)[1].strip()
        elif line.startswith("- **Current activity:**"):
            current_activity = line.split("**Current activity:**", 1)[1].strip()

    stage_num = 0
    m = re.match(r"^(\d+)", frontmatter.get("current_stage", "") or current_stage_label)
    if m:
        stage_num = int(m.group(1))

    stages: list[dict[str, Any]] = []
    in_stage_map = False
    for line in text.splitlines():
        if line.strip() == "## Stage map":
            in_stage_map = True
            continue
        if in_stage_map and line.startswith("## "):
            break
        if in_stage_map and line.startswith("|"):
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) >= 5 and cells[0].isdigit():
                stages.append(
                    {
                        "stage": int(cells[0]),
                        "name": cells[1],
                        "anchors": cells[2],
                        "ready_gate": cells[3],
                        "default_status": cells[4],
                    }
                )

    return {
        "exists": True,
        "status": frontmatter.get("status", "unknown"),
        "current_stage_key": frontmatter.get("current_stage", ""),
        "current_stage_number": stage_num,
        "current_stage_label": current_stage_label or f"{stage_num}",
        "current_activity": current_activity,
        "last_reviewed": frontmatter.get("last_reviewed", ""),
        "stages": stages,
    }


@dataclass
class ReviewEntry:
    entry_date: str
    item_id: str
    stage: str
    rung: str
    exercise: str
    mode: str
    attempt: str
    result: str
    hints: str
    evidence: str
    status_transition: str
    next_review: str
    attempt_id: str

    def to_dict(self) -> dict[str, Any]:
        return {
            "date": self.entry_date,
            "item_id": self.item_id,
            "stage": self.stage,
            "rung": self.rung,
            "exercise": self.exercise,
            "mode": self.mode,
            "attempt": self.attempt,
            "result": self.result,
            "hints": self.hints,
            "evidence": self.evidence,
            "status_transition": self.status_transition,
            "next_review": self.next_review,
            "attempt_id": self.attempt_id,
        }


def parse_review_log(repo: Path) -> list[ReviewEntry]:
    path = repo / "practice" / "review-log.md"
    if not path.is_file():
        return []
    text = path.read_text(encoding="utf-8")
    marker = "<!-- Entries below this line. -->"
    if marker in text:
        body = text.split(marker, 1)[1]
    else:
        body = text

    entries: list[ReviewEntry] = []
    current_date: str | None = None
    current_item: str | None = None
    fields: dict[str, str] = {}
    attempt_id = ""

    def flush() -> None:
        nonlocal current_date, current_item, fields, attempt_id
        if current_date and current_item:
            aid = attempt_id
            if not aid:
                ev_match = re.search(r"attempt-id=([A-Za-z0-9-]+)", fields.get("Evidence", ""))
                if ev_match:
                    aid = ev_match.group(1)
            entries.append(
                ReviewEntry(
                    entry_date=current_date,
                    item_id=current_item,
                    stage=fields.get("Stage", ""),
                    rung=fields.get("Rung", ""),
                    exercise=fields.get("Exercise", ""),
                    mode=fields.get("Mode", ""),
                    attempt=fields.get("Attempt", ""),
                    result=fields.get("Result", ""),
                    hints=fields.get("Hints", ""),
                    evidence=fields.get("Evidence", ""),
                    status_transition=fields.get("Status", ""),
                    next_review=fields.get("Next review", ""),
                    attempt_id=aid,
                )
            )
        current_date = None
        current_item = None
        fields = {}
        attempt_id = ""

    for raw_line in body.splitlines():
        line = raw_line.strip()
        heading = ENTRY_HEADING_RE.match(line)
        if heading:
            flush()
            current_date = heading.group(1)
            current_item = heading.group(2).strip()
            continue
        if current_date is None:
            continue
        comment = ATTEMPT_COMMENT_RE.search(line)
        if comment:
            attempt_id = comment.group(1).strip()
            continue
        if line.startswith("- ") and ":" in line:
            key, val = line[2:].split(":", 1)
            fields[key.strip()] = val.strip()

    flush()
    return entries


def evaluate_history(entries: list[ReviewEntry], as_of: date) -> dict[str, dict[str, Any]]:
    """Compute per-(item_id, rung) readiness state strictly under roadmap.md rules."""
    grouped: dict[tuple[str, str], list[ReviewEntry]] = {}
    for entry in entries:
        entry_day = parse_iso_date(entry.entry_date)
        if entry_day is None or entry_day > as_of:
            continue
        rung_key = entry.rung if entry.rung and entry.rung.lower() != "n/a" else ""
        grouped.setdefault((entry.item_id, rung_key), []).append(entry)

    states: dict[str, dict[str, Any]] = {}
    for (item_id, rung_key), history in sorted(grouped.items()):
        status = "new"
        indep_pass_dates: list[date] = []
        delayed_satisfied = False

        history.sort(key=lambda item: item.entry_date)
        for item in history:
            d = parse_iso_date(item.entry_date)
            is_independent_pass = item.attempt in ("independent", "repair") and item.result == "pass"
            is_independent_fail = item.attempt in ("independent", "repair") and item.result == "fail"

            if status == "solid" and is_independent_fail:
                status = "drilling"
                indep_pass_dates = []
                delayed_satisfied = False
                continue

            if is_independent_pass:
                if indep_pass_dates and d is not None:
                    prev = indep_pass_dates[-1]
                    if (d - prev).days >= 7:
                        delayed_satisfied = True
                if d is not None:
                    indep_pass_dates.append(d)
                else:
                    indep_pass_dates.append(as_of)

                if len(indep_pass_dates) >= 3 and delayed_satisfied:
                    status = "solid"
                else:
                    status = "drilling"
            else:
                if status == "new":
                    status = "drilling"

        latest = history[-1]
        next_review_date = parse_iso_date(latest.next_review)
        if latest.next_review == "30-day maintenance":
            next_review_date = date.fromisoformat(latest.entry_date) + timedelta(days=30)
        due_status = "none"
        days_overdue = 0
        if next_review_date is not None:
            delta = (as_of - next_review_date).days
            if delta > 0:
                due_status = "overdue"
                days_overdue = delta
            elif delta == 0:
                due_status = "due_today"
            else:
                due_status = "upcoming"

        key = f"{item_id}@{rung_key}" if rung_key else item_id
        states[key] = {
            "item_id": item_id,
            "rung": rung_key or None,
            "status": status,
            "attempts": len(history),
            "independent_passes_since_reset": len(indep_pass_dates),
            "delayed_review_satisfied": delayed_satisfied,
            "last_date": latest.entry_date,
            "last_attempt": latest.attempt,
            "last_result": latest.result,
            "next_review": next_review_date.isoformat() if next_review_date else latest.next_review,
            "due_status": due_status,
            "days_overdue": days_overdue,
        }
    return states


def compute_next_review(
    entry_date: date,
    attempt: str,
    result: str,
    prior_status: str,
    after_status: str,
    indep_passes: int,
) -> str:
    if result in ("fail", "partial"):
        return (entry_date + timedelta(days=1)).isoformat()
    if attempt == "guided":
        return (entry_date + timedelta(days=1)).isoformat()
    if prior_status == "solid" and after_status == "solid":
        return (entry_date + timedelta(days=30)).isoformat()
    if after_status == "solid":
        return (entry_date + timedelta(days=14)).isoformat()
    if indep_passes == 1:
        return (entry_date + timedelta(days=2)).isoformat()
    return (entry_date + timedelta(days=7)).isoformat()


def parse_banks(repo: Path) -> tuple[list[dict[str, Any]], dict[str, list[str]]]:
    """Parse ID-bearing rows across practice/cs-bank.md and practice/banks/*.md."""
    rows: list[dict[str, Any]] = []
    declared_rungs: dict[str, list[str]] = {k: list(v) for k, v in KNOWN_RUNGS.items()}

    cs_bank = repo / "practice" / "cs-bank.md"
    if cs_bank.is_file():
        section = ""
        for line_no, raw in enumerate(cs_bank.read_text(encoding="utf-8").splitlines(), start=1):
            stripped = raw.strip()
            if stripped.startswith("### "):
                section = stripped[4:].strip()
                continue
            if not stripped.startswith("|"):
                continue
            cells = [c.strip() for c in stripped.strip("|").split("|")]
            if len(cells) < 3 or cells[0] in ("ID", "Area") or set(cells[0]) <= {"-", ":"}:
                continue
            # Match ID-bearing rows (D01, D01b, C01, L01, P01, R01, etc.).
            if not re.match(r"^[A-Z]+\d+[a-z]?$", cells[0]):
                continue
            item_id = cells[0]
            prompt = cells[1]
            pass_cond = cells[2]
            status = cells[3] if len(cells) >= 4 and cells[3] else "new"
            rungs = RUNG_CODE_RE.findall(pass_cond)
            if rungs:
                declared_rungs[item_id] = sorted(set(declared_rungs.get(item_id, []) + rungs))
            rows.append(
                {
                    "id": item_id,
                    "bank": "cs-bank",
                    "file": str(cs_bank.relative_to(repo)),
                    "line": line_no,
                    "section": section,
                    "prompt": prompt,
                    "pass_condition": pass_cond,
                    "status": status,
                    "opt_in_only": False,
                    "rungs": declared_rungs.get(item_id, []),
                }
            )

    banks_dir = repo / "practice" / "banks"
    if banks_dir.is_dir():
        for md_path in sorted(banks_dir.glob("*.md")):
            if md_path.name == "index.md":
                continue
            opt_in = md_path.name == "ai-platform.md"
            for line_no, raw in enumerate(md_path.read_text(encoding="utf-8").splitlines(), start=1):
                stripped = raw.strip()
                if not stripped.startswith("|"):
                    continue
                cells = [c.strip() for c in stripped.strip("|").split("|")]
                if len(cells) < 7 or cells[0] == "ID" or set(cells[0]) <= {"-", ":"}:
                    continue
                if not re.match(r"^[A-Z]+-\d+$", cells[0]):
                    continue
                item_id = cells[0]
                rungs = RUNG_CODE_RE.findall(cells[4])
                if rungs:
                    declared_rungs[item_id] = sorted(set(declared_rungs.get(item_id, []) + rungs))
                rows.append(
                    {
                        "id": item_id,
                        "bank": md_path.stem,
                        "file": str(md_path.relative_to(repo)),
                        "line": line_no,
                        "mode": cells[1],
                        "difficulty": cells[2],
                        "prompt": cells[3],
                        "pass_condition": cells[4],
                        "source": cells[5],
                        "status": cells[6] or "new",
                        "opt_in_only": opt_in,
                        "rungs": declared_rungs.get(item_id, []),
                    }
                )

    return rows, declared_rungs


def load_exercises(repo: Path) -> dict[str, list[str]]:
    path = repo / "practice" / "exercises.json"
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}
    out: dict[str, list[str]] = {}
    for mod in data.get("modules", []):
        mod_id = mod.get("id")
        variants = [v.get("id") for v in mod.get("variants", []) if isinstance(v, dict) and v.get("id")]
        if mod_id:
            out[mod_id] = variants
    return out


def parse_goals(repo: Path) -> list[str]:
    path = repo / "practice" / "goals.md"
    if not path.is_file():
        return []
    targets: list[str] = []
    in_active = False
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.strip() == "## Active targets":
            in_active = True
            continue
        if in_active and line.startswith("## "):
            break
        if in_active and line.strip().startswith("- "):
            targets.append(line.strip()[2:].strip())
    return targets


def load_sessions_summary(repo: Path, as_of: date) -> dict[str, Any]:
    sessions_dir = repo / "Review sessions"
    sessions: list[dict[str, Any]] = []
    if sessions_dir.is_dir():
        for path in sorted(sessions_dir.glob("*.json")):
            if path.name.startswith("."):
                continue
            try:
                data = json.loads(path.read_text(encoding="utf-8"))
                sdate = datetime.strptime(data["date"], "%d-%m-%Y").date()
            except (OSError, json.JSONDecodeError, KeyError, ValueError):
                continue
            if sdate > as_of:
                continue
            data["_date"] = sdate
            sessions.append(data)
    sessions.sort(key=lambda s: (s["_date"], s.get("session_number", 0)))

    results = Counter()
    total_seconds = 0
    question_count = 0
    practice_days: list[date] = []
    for s in sessions:
        total_seconds += int(s.get("elapsed_seconds", 0) or 0)
        practice_days.append(s["_date"])
        for q in s.get("questions", []):
            question_count += 1
            results[q.get("result", "partial")] += 1

    current_streak = 0
    longest_streak = 0
    last_session_date: str | None = None
    days_since_last: int | None = None
    if practice_days:
        days = sorted(set(practice_days))
        longest_streak = cur = 1
        for prev, day in zip(days, days[1:]):
            if day - prev == timedelta(days=1):
                cur += 1
                longest_streak = max(longest_streak, cur)
            else:
                cur = 1
        latest = days[-1]
        last_session_date = latest.isoformat()
        days_since_last = (as_of - latest).days
        current_streak = cur if days_since_last <= 1 else 0

    return {
        "sessions_count": len(sessions),
        "days_practiced": len(set(practice_days)),
        "problems_attempted": question_count,
        "timed_minutes": total_seconds // 60,
        "current_streak_days": current_streak,
        "longest_streak_days": longest_streak,
        "last_session_date": last_session_date,
        "days_since_last_session": days_since_last,
        "results": dict(results),
    }


def load_open_attempts(repo: Path) -> list[dict[str, Any]]:
    path = repo / "Review sessions" / ".attempts.json"
    if not path.is_file():
        return []
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    raw_attempts = data.get("attempts", []) if isinstance(data, dict) else []
    open_items: list[dict[str, Any]] = []
    for item in raw_attempts:
        if not isinstance(item, dict):
            continue
        if item.get("closedOutcome"):
            continue
        open_items.append(
            {
                "attempt_id": item.get("id", ""),
                "item_id": item.get("rowId") or item.get("exerciseId") or item.get("id", ""),
                "rung": item.get("rung") or None,
                "mode": item.get("mode", ""),
                "updated_at": item.get("updatedAt", ""),
            }
        )
    return open_items


def select_recommendations(
    stage_num: int,
    item_states: dict[str, dict[str, Any]],
    bank_rows: list[dict[str, Any]],
    limit: int = 3,
) -> list[dict[str, Any]]:
    recs: list[dict[str, Any]] = []
    seen_ids: set[str] = set()
    bank_by_id = {row["id"]: row for row in bank_rows}

    def add(item_id: str, rung: str | None, reason: str, priority: int) -> None:
        key = f"{item_id}@{rung}" if rung else item_id
        if key in seen_ids or len(recs) >= limit:
            return
        row = bank_by_id.get(item_id)
        if row and row.get("opt_in_only"):
            return
        seen_ids.add(key)
        recs.append(
            {
                "priority": priority,
                "item_id": item_id,
                "rung": rung,
                "reason": reason,
                "prompt": row["prompt"] if row else "",
            }
        )

    # 1. Failed/partial items whose review is overdue or due today.
    due_failed = [
        st
        for st in item_states.values()
        if st["due_status"] in ("overdue", "due_today") and st["last_result"] in ("fail", "partial")
    ]
    due_failed.sort(key=lambda s: (-s["days_overdue"], s["item_id"]))
    for st in due_failed:
        add(st["item_id"], st["rung"], f"{st['due_status']} {st['last_result']} review (next_review={st['next_review']})", 1)

    # 2. Drilling items whose review is overdue or due today.
    due_drilling = [
        st
        for st in item_states.values()
        if st["due_status"] in ("overdue", "due_today") and st["status"] == "drilling"
    ]
    due_drilling.sort(key=lambda s: (-s["days_overdue"], s["item_id"]))
    for st in due_drilling:
        add(st["item_id"], st["rung"], f"{st['due_status']} drilling review ({st['days_overdue']}d overdue)", 2)

    # Maintenance is due work too, even after mastery.
    maintenance = sorted(
        (st for st in item_states.values() if st["status"] == "solid"
         and st["due_status"] in ("overdue", "due_today")),
        key=lambda st: (-st["days_overdue"], st["item_id"], st["rung"] or ""),
    )
    for st in maintenance:
        add(st["item_id"], st["rung"], "solid maintenance review due", 2)

    # 3. Current stage anchors not yet solid (or not yet attempted).
    anchors = STAGE_ANCHORS_ORDER.get(stage_num, [])
    for anchor_id in anchors:
        matching_states = [st for st in item_states.values() if st["item_id"] == anchor_id]
        rungs = (bank_by_id.get(anchor_id, {}).get("rungs") or KNOWN_RUNGS.get(anchor_id) or [])
        if rungs:
            for rung in rungs:
                state = next((st for st in matching_states if st["rung"] == rung), None)
                if state is None:
                    add(anchor_id, rung, f"stage {stage_num} anchor (rung not attempted yet)", 3)
                elif state["status"] != "solid":
                    add(anchor_id, rung, f"stage {stage_num} anchor (status={state['status']})", 3)
        elif not matching_states:
            add(anchor_id, None, f"stage {stage_num} anchor (not attempted yet)", 3)
        elif any(st["status"] != "solid" for st in matching_states):
            st = next(s for s in matching_states if s["status"] != "solid")
            add(anchor_id, st["rung"], f"stage {stage_num} anchor (status={st['status']})", 3)

    # 4. Active non-opt-in bank items not yet solid.
    for row in bank_rows:
        if row["opt_in_only"]:
            continue
        if row["status"] in ("new", "drilling"):
            rungs = row["rungs"]
            states = [st for st in item_states.values() if st["item_id"] == row["id"]]
            if rungs:
                for rung in rungs:
                    state = next((st for st in states if st["rung"] == rung), None)
                    if state is None or state["status"] != "solid":
                        add(row["id"], rung, f"active bank '{row['bank']}' ({state['status'] if state else 'new'})", 4)
            elif not states or any(st["status"] != "solid" for st in states):
                add(row["id"], None, f"active bank '{row['bank']}' ({row['status']})", 4)

    return recs


def update_bank_status_row(repo: Path, item_id: str, new_status: str, dry_run: bool) -> dict[str, Any] | None:
    """Update the Status cell of an ID-bearing bank row in cs-bank.md or banks/*.md."""
    candidates = [repo / "practice" / "cs-bank.md"]
    banks_dir = repo / "practice" / "banks"
    if banks_dir.is_dir():
        candidates.extend(sorted(p for p in banks_dir.glob("*.md") if p.name != "index.md"))

    for path in candidates:
        if not path.is_file():
            continue
        lines = path.read_text(encoding="utf-8").splitlines(keepends=True)
        for idx, raw in enumerate(lines):
            stripped = raw.strip()
            if not stripped.startswith("|"):
                continue
            cells = [c.strip() for c in stripped.strip("|").split("|")]
            if not cells or cells[0] != item_id:
                continue
            newline = "\n" if raw.endswith("\n") else ""
            if path.name == "cs-bank.md":
                # Preserve 4-column table shape (even on D01/D01b/D01c which omitted cell 4).
                while len(cells) < 4:
                    cells.append("")
                old_status = cells[3] or "new"
                cells[3] = new_status
                updated_line = "| " + " | ".join(cells) + " |" + newline
            else:
                if len(cells) < 7:
                    continue
                old_status = cells[6] or "new"
                cells[6] = new_status
                updated_line = "| " + " | ".join(cells) + " |" + newline

            if not dry_run:
                lines[idx] = updated_line
                path.write_text("".join(lines), encoding="utf-8")
            return {
                "file": str(path.relative_to(repo)),
                "line": idx + 1,
                "old_status": old_status,
                "new_status": new_status,
                "written": not dry_run,
            }
    return None


def regenerate_progress(repo: Path) -> dict[str, Any]:
    """Regenerate <repo>/PROGRESS.md safely inside the target repo only."""
    repo_script = repo / "scripts" / "progress.py"
    if repo_script.is_file():
        proc = subprocess.run(
            [sys.executable, str(repo_script)],
            cwd=str(repo),
            capture_output=True,
            text=True,
        )
        return {
            "regenerated": proc.returncode == 0,
            "method": "scripts/progress.py",
            "returncode": proc.returncode,
            "stderr": proc.stderr.strip(),
        }
    return {"regenerated": False, "method": "missing", "returncode": 0, "stderr": ""}


def compute_status(repo: Path, as_of: date | None = None, limit: int = 5) -> dict[str, Any]:
    ref_date = as_of or date.today()
    roadmap = parse_roadmap(repo)
    entries = [e for e in parse_review_log(repo) if (parse_iso_date(e.entry_date) or date.max) <= ref_date]
    item_states = evaluate_history(entries, ref_date)
    bank_rows, _ = parse_banks(repo)
    sessions_summary = load_sessions_summary(repo, ref_date)
    open_attempts = load_open_attempts(repo)
    goals = parse_goals(repo)

    c01_1_passed = any(
        e.rung == "C01.1" and e.result == "pass"
        for e in entries
    )
    due_reviews = [
        st for st in item_states.values() if st["due_status"] in ("overdue", "due_today")
    ]
    due_reviews.sort(key=lambda s: (-s["days_overdue"], s["item_id"]))

    bank_counts: dict[str, dict[str, int]] = {}
    for row in bank_rows:
        bucket = bank_counts.setdefault(row["bank"], {"total": 0, "new": 0, "drilling": 0, "solid": 0, "deferred": 0})
        bucket["total"] += 1
        st = row["status"]
        bucket[st] = bucket.get(st, 0) + 1

    recs = select_recommendations(
        roadmap.get("current_stage_number", 0),
        item_states,
        bank_rows,
        limit=limit,
    )

    learning_evidence = {}
    for entry in entries:
        bucket = learning_evidence.setdefault(entry.item_id, {"independent_pass": 0, "independent_fail": 0,
                                                               "independent_partial": 0, "guided": 0})
        if entry.attempt in ("independent", "repair") and entry.result in ("pass", "fail", "partial"):
            bucket["independent_" + entry.result] += 1
        elif entry.attempt == "guided":
            bucket["guided"] += 1
    recurring_weaknesses = sorted(
        ({"item_id": item, **counts} for item, counts in learning_evidence.items()
         if counts["independent_fail"] + counts["independent_partial"] >= 2),
        key=lambda item: (-(item["independent_fail"] + item["independent_partial"]), item["item_id"]),
    )
    return {
        "schema_version": SCHEMA_VERSION,
        "repo": str(repo),
        "as_of": ref_date.isoformat(),
        "roadmap": roadmap,
        "calibration": {
            "c01_1_passed": c01_1_passed,
            "stage_0_gate_evaluable": c01_1_passed,
        },
        "sessions_summary": sessions_summary,
        "open_attempts": open_attempts,
        "goals": goals,
        "review_entries_count": len(entries),
        "due_reviews": due_reviews,
        "item_states": item_states,
        "bank_summary": bank_counts,
        "recommended_targets": recs,
        "learning_evidence": learning_evidence,
        "recurring_weaknesses": recurring_weaknesses,
    }


def cmd_status(args: argparse.Namespace, repo: Path) -> int:
    as_of = parse_iso_date(args.date) if args.date else date.today()
    if as_of is None:
        return fail(f"Invalid --date '{args.date}'. Expected YYYY-MM-DD.", 2)
    emit_json(compute_status(repo, as_of=as_of, limit=args.limit))
    return 0


def cmd_log_attempt(args: argparse.Namespace, repo: Path) -> int:
    entry_date = parse_iso_date(args.date) if args.date else date.today()
    if entry_date is None:
        return fail(f"Invalid --date '{args.date}'. Expected YYYY-MM-DD.", 2)

    roadmap = parse_roadmap(repo)
    entries = parse_review_log(repo)
    _, declared_rungs = parse_banks(repo)
    exercises = load_exercises(repo)

    item_id = args.id.strip()
    rung = (args.rung or "").strip()
    exercise = (args.exercise or "").strip()

    # Validate required rung on rung-carrying rows.
    required_rungs = declared_rungs.get(item_id, [])
    if required_rungs:
        if not rung or rung.lower() == "n/a":
            return fail(
                f"Item '{item_id}' declares rung(s) {required_rungs}; --rung is required.",
                2,
            )
        if rung not in required_rungs:
            return fail(
                f"Rung '{rung}' is not valid for '{item_id}'. Expected one of: {required_rungs}.",
                2,
            )

    # Validate curated exercise variant against practice/exercises.json.
    if item_id in exercises:
        valid_variants = exercises[item_id]
        if not exercise:
            return fail(
                f"Item '{item_id}' is a curated module in practice/exercises.json; --exercise is required (variants: {valid_variants}).",
                2,
            )
        if exercise not in valid_variants:
            return fail(
                f"Exercise variant '{exercise}' not found for '{item_id}'. Valid variants: {valid_variants}.",
                2,
            )

    attempt_id = (args.attempt_id or str(uuid.uuid4())).strip()
    existing_ids = {e.attempt_id for e in entries if e.attempt_id}
    if attempt_id in existing_ids:
        return fail(f"Duplicate attempt-id '{attempt_id}' already exists in practice/review-log.md.", 2)

    stage = (args.stage or roadmap.get("current_stage_label") or "0. Diagnostic").strip()
    hints = (args.hints or "none").strip()
    evidence = args.evidence.strip()
    if not evidence:
        return fail("--evidence must be non-empty.", 2)

    # Evaluate status before and after applying this entry.
    rung_key = rung if rung and rung.lower() != "n/a" else ""
    state_key = f"{item_id}@{rung_key}" if rung_key else item_id
    before_states = evaluate_history(entries, entry_date)
    prior_status = before_states.get(state_key, {}).get("status", "new")

    candidate_entry = ReviewEntry(
        entry_date=entry_date.isoformat(),
        item_id=item_id,
        stage=stage,
        rung=rung or "n/a",
        exercise=exercise,
        mode=args.mode,
        attempt=args.attempt,
        result=args.result,
        hints=hints,
        evidence=evidence,
        status_transition="",
        next_review="",
        attempt_id=attempt_id,
    )
    after_states = evaluate_history(entries + [candidate_entry], entry_date)
    after_state = after_states[state_key]
    after_status = after_state["status"]
    indep_passes = after_state["independent_passes_since_reset"]

    next_review = (args.next_review or "").strip()
    if next_review:
        if next_review != "30-day maintenance" and parse_iso_date(next_review) is None:
            return fail("--next-review must be YYYY-MM-DD or '30-day maintenance'.", 2)
    else:
        next_review = compute_next_review(entry_date, args.attempt, args.result, prior_status, after_status, indep_passes)

    lines = [
        f"## {entry_date.isoformat()} - {item_id}",
        "",
        f"- Stage: {stage}",
        f"- Rung: {rung or 'n/a'}",
    ]
    if exercise:
        lines.append(f"- Exercise: {exercise}")
    lines.extend(
        [
            f"- Mode: {args.mode}",
            f"- Attempt: {args.attempt}",
            f"- Result: {args.result}",
            f"- Hints: {hints}",
            f"- Evidence: {evidence}",
            f"- Status: {prior_status} -> {after_status}",
            f"- Next review: {next_review}",
            f"<!-- dojo-attempt:{attempt_id} -->",
        ]
    )
    markdown_block = "\n".join(lines) + "\n"

    review_log_path = repo / "practice" / "review-log.md"
    if not review_log_path.is_file():
        return fail(f"Review log not found at {review_log_path}", 1)

    if not args.dry_run:
        existing_text = review_log_path.read_text(encoding="utf-8")
        sep = "\n" if existing_text.endswith("\n\n") else ("\n\n" if existing_text.endswith("\n") else "\n\n")
        if existing_text.endswith("\n\n"):
            sep = ""
        elif existing_text.endswith("\n"):
            sep = "\n"
        else:
            sep = "\n\n"
        with review_log_path.open("a", encoding="utf-8") as handle:
            handle.write(sep + markdown_block)

    bank_update = None
    if args.update_bank:
        bank_update = update_bank_status_row(repo, item_id, after_status, dry_run=args.dry_run)

    progress_result = None
    if not args.dry_run and not args.skip_progress:
        progress_result = regenerate_progress(repo)

    emit_json(
        {
            "schema_version": SCHEMA_VERSION,
            "dry_run": args.dry_run,
            "written": not args.dry_run,
            "item_id": item_id,
            "rung": rung or None,
            "exercise": exercise or None,
            "attempt_id": attempt_id,
            "status_before": prior_status,
            "status_after": after_status,
            "independent_passes_since_reset": indep_passes,
            "delayed_review_satisfied": after_state["delayed_review_satisfied"],
            "next_review": next_review,
            "markdown": markdown_block,
            "bank_update": bank_update,
            "progress": progress_result,
        }
    )
    return 0


def cmd_log_session(args: argparse.Namespace, repo: Path) -> int:
    entry_date = parse_iso_date(args.date) if args.date else date.today()
    if entry_date is None:
        return fail(f"Invalid --date '{args.date}'. Expected YYYY-MM-DD.", 2)

    log_path = repo / "practice" / "log.md"
    if not log_path.is_file():
        return fail(f"Practice log not found at {log_path}", 1)

    block = "\n".join(
        [
            f"## {entry_date.isoformat()} - {args.mode}",
            "",
            f"- Problems: {args.problems.strip()}",
            f"- Reasoning notes: {args.reasoning.strip()}",
            f"- Bank items: {args.bank_items.strip()}",
            f"- Review log: {args.review_log.strip()}",
            f"- Stage: {args.stage}",
            f"- Commits reviewed: {args.commits.strip()}",
            f"- Next session: {args.next_session.strip()}",
        ]
    ) + "\n"

    if not args.dry_run:
        existing_text = log_path.read_text(encoding="utf-8")
        sep = "" if existing_text.endswith("\n\n") else ("\n" if existing_text.endswith("\n") else "\n\n")
        with log_path.open("a", encoding="utf-8") as handle:
            handle.write(sep + block)

    progress_result = None
    if not args.dry_run and not args.skip_progress:
        progress_result = regenerate_progress(repo)

    emit_json(
        {
            "schema_version": SCHEMA_VERSION,
            "dry_run": args.dry_run,
            "written": not args.dry_run,
            "log_path": str(log_path),
            "markdown": block,
            "progress": progress_result,
        }
    )
    return 0


def find_judge_binary(repo: Path) -> Path | None:
    for rel in ("judge/build/judge", "build/judge/judge"):
        cand = repo / rel
        if cand.is_file() and os.access(cand, os.X_OK):
            return cand
    return None


def cmd_judge(args: argparse.Namespace, repo: Path) -> int:
    binary = find_judge_binary(repo)
    if binary is None:
        return fail(
            "judge binary not built. Build it with: cmake -S judge -B judge/build && cmake --build judge/build -j 8",
            1,
        )

    problem = Path(args.problem)
    if not problem.is_dir():
        candidate = repo / "judge" / "problems" / args.problem
        if candidate.is_dir():
            problem = candidate
        else:
            return fail(f"Problem directory not found: {args.problem}", 2)

    solution = Path(args.solution)
    if not solution.is_file():
        return fail(f"Solution file not found: {args.solution}", 2)

    cmd = [str(binary), "run", str(problem), str(solution)]
    if args.timeout is not None:
        cmd.extend(["--timeout", str(args.timeout)])
    if args.direct:
        cmd.append("--direct")

    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.stdout.strip():
        sys.stdout.write(proc.stdout)
        if not proc.stdout.endswith("\n"):
            sys.stdout.write("\n")
    if proc.stderr.strip():
        sys.stderr.write(proc.stderr)
        if not proc.stderr.endswith("\n"):
            sys.stderr.write("\n")
    return proc.returncode


def pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def cmd_doctor(args: argparse.Namespace, repo: Path) -> int:
    required_files = [
        "practice/roadmap.md",
        "practice/review-log.md",
        "practice/goals.md",
        "practice/log.md",
        "practice/cs-bank.md",
        "practice/banks/index.md",
        "practice/exercises.json",
    ]
    file_status = {rel: (repo / rel).is_file() for rel in required_files}

    exercises_ok = False
    modules_count = 0
    ex_path = repo / "practice" / "exercises.json"
    if ex_path.is_file():
        try:
            ex = json.loads(ex_path.read_text(encoding="utf-8"))
            exercises_ok = ex.get("version") == 2 and isinstance(ex.get("modules"), list)
            modules_count = len(ex.get("modules", [])) if exercises_ok else 0
        except (OSError, json.JSONDecodeError):
            exercises_ok = False

    judge_bin = find_judge_binary(repo)
    server_path = repo / "Review sessions" / ".server.json"
    server_info: dict[str, Any] = {"present": False, "alive": False}
    if server_path.is_file():
        try:
            srv = json.loads(server_path.read_text(encoding="utf-8"))
            pid = int(srv.get("pid", 0) or 0)
            server_info = {
                "present": True,
                "pid": pid,
                "port": srv.get("port"),
                "url": srv.get("url"),
                "alive": pid_alive(pid),
            }
        except (OSError, json.JSONDecodeError, ValueError):
            server_info = {"present": True, "alive": False, "error": "invalid_json"}

    scripts_present = {
        name: (repo / "scripts" / name).is_file()
        for name in ("progress.py", "verify_exercises.py", "verify_lessons.py", "dojo_cli.py")
    }

    emit_json(
        {
            "schema_version": SCHEMA_VERSION,
            "repo": str(repo),
            "files": file_status,
            "all_required_files_present": all(file_status.values()),
            "exercises_valid": exercises_ok,
            "exercises_module_count": modules_count,
            "judge_binary": str(judge_bin) if judge_bin else None,
            "judge_built": judge_bin is not None,
            "scripts": scripts_present,
            "reviewer_server": server_info,
        }
    )
    return 0


def emit_json(payload: dict[str, Any]) -> None:
    print(json.dumps(payload, indent=2, ensure_ascii=False))


def fail(message: str, code: int) -> int:
    print(json.dumps({"error": message, "code": code}, ensure_ascii=False), file=sys.stderr)
    return code


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="dojo-cli", description="Agent-native state, logging, and judge CLI for dojo.")
    parser.add_argument("--repo", help="Path to dojo repository (defaults to script parent)")
    sub = parser.add_subparsers(dest="command", required=True)

    st = sub.add_parser("status", help="Compute roadmap state, due reviews, shortfalls, and recommended targets")
    st.add_argument("--date", help="Reference date YYYY-MM-DD (default: today)")
    st.add_argument("--limit", type=int, default=3, help="Max recommended targets (default: 3)")
    st.add_argument("--json", action="store_true", default=True, help="JSON output (default)")

    la = sub.add_parser("log-attempt", help="Validate and append one review attempt to practice/review-log.md")
    la.add_argument("--id", required=True, help="Bank ID or NeetCode slug")
    la.add_argument("--stage", help="Stage label (default: current roadmap stage)")
    la.add_argument("--rung", help="Rung ID (required when bank row declares rungs, e.g. C01.1)")
    la.add_argument("--exercise", help="Curated variant ID (required when item is in practice/exercises.json)")
    la.add_argument("--mode", required=True, choices=VALID_MODES)
    la.add_argument("--attempt", required=True, choices=VALID_ATTEMPTS)
    la.add_argument("--result", required=True, choices=VALID_RESULTS)
    la.add_argument("--hints", default="none")
    la.add_argument("--evidence", required=True)
    la.add_argument("--next-review", dest="next_review", help="YYYY-MM-DD or '30-day maintenance' (auto if omitted)")
    la.add_argument("--date", help="Entry date YYYY-MM-DD (default: today)")
    la.add_argument("--attempt-id", dest="attempt_id", help="Idempotency UUID (auto-generated if omitted)")
    la.add_argument("--update-bank", action="store_true", help="Also update Status cell in matching bank table")
    la.add_argument("--skip-progress", action="store_true", help="Skip PROGRESS.md regeneration")
    la.add_argument("--dry-run", action="store_true", help="Preview entry and transitions without writing")
    la.add_argument("--json", action="store_true", default=True)

    ls = sub.add_parser("log-session", help="Append one coached session summary to practice/log.md")
    ls.add_argument("--mode", required=True, choices=VALID_SESSION_MODES)
    ls.add_argument("--problems", required=True)
    ls.add_argument("--reasoning", required=True)
    ls.add_argument("--bank-items", dest="bank_items", default="none")
    ls.add_argument("--review-log", dest="review_log", default="none")
    ls.add_argument("--stage", default="unchanged", choices=VALID_STAGE_OUTCOMES)
    ls.add_argument("--commits", default="none")
    ls.add_argument("--next-session", dest="next_session", required=True)
    ls.add_argument("--date", help="Session date YYYY-MM-DD (default: today)")
    ls.add_argument("--skip-progress", action="store_true")
    ls.add_argument("--dry-run", action="store_true")
    ls.add_argument("--json", action="store_true", default=True)

    jg = sub.add_parser("judge", help="Run the C++17 sanitizer+O2 judge and emit verdict JSON")
    jg.add_argument("problem", help="Problem slug under judge/problems/ or directory path")
    jg.add_argument("solution", help="Path to C++ solution file")
    jg.add_argument("--timeout", type=float, help="Per-test timeout in seconds")
    jg.add_argument("--direct", action="store_true", help="Compile solution as standalone program")

    dr = sub.add_parser("doctor", help="Check dojo files, exercises schema, judge binary, and reviewer server")
    dr.add_argument("--json", action="store_true", default=True)

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    repo = Path(args.repo).expanduser().resolve() if args.repo else default_repo_root()

    if args.command == "status":
        return cmd_status(args, repo)
    if args.command == "log-attempt":
        return cmd_log_attempt(args, repo)
    if args.command == "log-session":
        return cmd_log_session(args, repo)
    if args.command == "judge":
        return cmd_judge(args, repo)
    if args.command == "doctor":
        return cmd_doctor(args, repo)
    return fail(f"Unknown command: {args.command}", 2)


if __name__ == "__main__":
    raise SystemExit(main())

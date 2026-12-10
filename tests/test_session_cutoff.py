import json
import sys
from datetime import date
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from dojo_cli import load_sessions_summary


def test_historical_session_summary_excludes_future(tmp_path):
    folder = tmp_path / "Review sessions"
    folder.mkdir()
    for n, day in enumerate(("01-11-2026", "02-11-2026", "10-11-2026")):
        (folder / f"{n}.json").write_text(json.dumps({"date": day, "elapsed_seconds": 60, "questions": []}))
    result = load_sessions_summary(tmp_path, date(2026, 11, 2))
    assert result["sessions_count"] == 2
    assert result["current_streak_days"] == 2
    assert result["last_session_date"] == "2026-11-02"
    assert result["timed_minutes"] == 2

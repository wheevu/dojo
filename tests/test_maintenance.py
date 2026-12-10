import sys
from datetime import date
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from dojo_cli import ReviewEntry, evaluate_history, compute_next_review, select_recommendations


def entry(d, next_review):
    return ReviewEntry(d,"C01","1","C01.1","","practice","independent","pass","","","",next_review,"")


def test_legacy_maintenance_and_future_entries():
    entries = [entry("2026-10-01","2026-10-03"), entry("2026-10-03","2026-10-10"),
               entry("2026-10-10","30-day maintenance"), entry("2027-01-01","2027-02-01")]
    states = evaluate_history(entries,date(2026,11,10))
    state = states["C01@C01.1"]
    assert state["status"] == "solid"
    assert state["attempts"] == 3
    assert state["due_status"] == "overdue"
    assert state["days_overdue"] == 1
    assert select_recommendations(1,states,[],limit=1)[0]["reason"] == "solid maintenance review due"
    assert compute_next_review(date(2026,11,10),"independent","pass","solid","solid",4) == "2026-12-10"


def test_missing_anchor_rungs_are_explicit():
    state = {"item_id":"C01","rung":"C01.1","status":"solid","due_status":"none","last_result":"pass","days_overdue":0}
    rows = [{"id":"C01","rungs":["C01.1","C01.2","C01.3"],"prompt":"test","opt_in_only":False,"status":"solid","bank":"cs-bank"}]
    result=select_recommendations(1,{"C01@C01.1":state},rows,limit=2)
    assert [item["rung"] for item in result]==["C01.2","C01.3"]

#!/usr/bin/env bash
# dojo daily reminder. Notifies only when practice is stale.
#
#   dojo-reminder.sh          notify if stale, otherwise exit 0 quietly
#   dojo-reminder.sh --check  print the day count and STALE or CURRENT, notify nothing
#   dojo-reminder.sh --test   send the notification now, whatever the state
#
# Staleness mirrors scripts/progress.py: no session file, or the latest practice
# day two or more days before today. DOJO_ROOT overrides the repo location.
# Install and changes: scripts/reminder/README.md

set -euo pipefail

DOJO_ROOT="${DOJO_ROOT:-$HOME/projects/main/dojo}"

usage() {
    echo "usage: $(basename "$0") [--check|--test]" >&2
    echo "  --check  print the day count and STALE or CURRENT; notify nothing" >&2
    echo "  --test   send the notification now, whatever the state" >&2
    exit 2
}

mode=run
case "${1:-}" in
    "") ;;
    --check) mode=check ;;
    --test) mode=test ;;
    *) usage ;;
esac
if [ "$#" -gt 1 ]; then
    usage
fi

# One pass: read the "date" field (dd-MM-yyyy) of every session file, keep the
# newest, print the days since it. "none" means no readable session file.
days="$(
    DOJO_ROOT="$DOJO_ROOT" python3 - <<'PY'
import glob
import json
import os
from datetime import date, datetime

latest = None
for path in glob.glob(os.path.join(os.environ["DOJO_ROOT"], "Review sessions", "*.json")):
    if os.path.basename(path).startswith("."):
        continue
    try:
        with open(path) as handle:
            value = json.load(handle)["date"]
        day = datetime.strptime(value, "%d-%m-%Y").date()
    except (OSError, ValueError, KeyError, TypeError):
        continue
    if latest is None or day > latest:
        latest = day

print("none" if latest is None else (date.today() - latest).days)
PY
)"

stale=0
message=""
case "$days" in
    none) stale=1; message="Start with a short C++ exercise. About 12 minutes." ;;
    0) ;;
    1) message="Ready for 12 minutes of C++ practice?" ;;
    2) stale=1; message="Your next C++ exercise is ready. Pick up where you left off." ;;
    *) stale=1; message="Come back to one short C++ exercise. Your progress is saved." ;;
esac

if [ "$mode" = "check" ]; then
    if [ "$stale" = 1 ]; then
        echo "$days STALE"
    else
        echo "$days CURRENT"
    fi
    exit 0
fi

if [ "$mode" = "run" ] && [ "$stale" = 0 ]; then
    exit 0
fi

if [ -z "$message" ]; then
    message="Test notification. Nothing stale in dojo today."
fi

osascript -e "display notification \"$message\" with title \"dojo\" sound name \"Submarine\""

if [ "$days" = "none" ]; then
    echo "dojo-reminder: no session on record, notified: ${message}"
else
    echo "dojo-reminder: ${days} day(s) since the last session, notified: ${message}"
fi

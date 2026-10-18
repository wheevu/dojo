# dojo reminder

A LaunchAgent that nudges once a day when practice has gone stale.
It runs `dojo-reminder.sh`, which reads the newest `Review sessions/*.json` and sends a macOS notification only when the last practice day is two or more days behind today.

## Staleness rule

The rule mirrors `scripts/progress.py`, the same condition under which it reports current streak 0:

- no session file at all, or
- the latest practice day is two or more days before today.

Session files are read as `Review sessions/*.json`; dot-files such as `.server.json` are skipped.

Messages per state, sent with the Submarine sound:

| Days since last session | Message |
|---|---|
| none on record | Start with a short C++ exercise. About 12 minutes. |
| 1 day | Ready for 12 minutes of C++ practice? |
| 2 days | Your next C++ exercise is ready. Pick up where you left off. |
| 3 or more | Come back to one short C++ exercise. Your progress is saved. |

At one day the streak is still alive, so the scheduled run stays quiet; the one-day message only goes out when you force one with `--test`.

## Usage

```sh
bash scripts/reminder/dojo-reminder.sh          # notify only when stale, otherwise exit 0 quietly
bash scripts/reminder/dojo-reminder.sh --check  # print "<days> STALE" or "<days> CURRENT", notify nothing
bash scripts/reminder/dojo-reminder.sh --test   # send the notification now, whatever the state
```

`DOJO_ROOT` points the script at another checkout or a fixture:

```sh
DOJO_ROOT=/tmp/fixture bash scripts/reminder/dojo-reminder.sh --check
```

## Install

```sh
cp scripts/reminder/com.wheevu.dojo-reminder.plist ~/Library/LaunchAgents/
launchctl load ~/Library/LaunchAgents/com.wheevu.dojo-reminder.plist
launchctl list | grep dojo
```

Status: installed on this Mac on 2026-10-17 as label `com.wheevu.dojo-reminder`.

The plist fires daily at 20:00 and has `RunAtLoad` on, so a load or login runs it once as well.

## Notification permission

macOS routes `osascript` notifications through Script Editor and asks for permission the first time.
Run the test once and allow the prompt:

```sh
bash scripts/reminder/dojo-reminder.sh --test
```

If no banner appears, open System Settings > Notifications > Script Editor, allow notifications, and run the test again.

## Change the hour

Edit `Hour` and `Minute` in `StartCalendarInterval` in the plist, then reinstall:

```sh
cp scripts/reminder/com.wheevu.dojo-reminder.plist ~/Library/LaunchAgents/
launchctl unload ~/Library/LaunchAgents/com.wheevu.dojo-reminder.plist
launchctl load ~/Library/LaunchAgents/com.wheevu.dojo-reminder.plist
```

## Unload

```sh
launchctl unload ~/Library/LaunchAgents/com.wheevu.dojo-reminder.plist
```

Add `rm ~/Library/LaunchAgents/com.wheevu.dojo-reminder.plist` to remove it for good.

## If notifications never show

The script can only ask for a banner.
If Focus or a denied permission swallows it:

- Sound only: replace the `osascript` line with `afplay /System/Library/Sounds/Submarine.aiff` and you get the chime with no banner.
- Banner via its own app: install `terminal-notifier` (`brew install terminal-notifier`) and replace the `osascript` line with `terminal-notifier -title dojo -message "$message" -sound Submarine`. It registers as its own app, so its own notification permission applies.

## Moving the repo

The plist holds absolute paths for the script and for the log, and the installed copy in `~/Library/LaunchAgents/` does not follow repo edits.
If the checkout moves, edit both paths in the plist, re-copy it, and reload.
The paths currently assume `/Users/nguyenhuyvu/projects/main/dojo`.

## Logs

Scheduled runs append stdout and stderr to `scripts/reminder/last-run.log`, a runtime file that is not committed.
An empty or missing log just means the job has not fired yet.

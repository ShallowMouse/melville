#!/usr/bin/env python3
"""Starts the meter bridge (the version 'current' points at). Installed once and never updated, so a
bad update can't break it: if a new version keeps failing to start (three tries), it goes back to
the one before."""
import json
import os
import subprocess
import sys
import time

ROOT = "/opt/meterbridge"
STATE = "/var/lib/meterbridge"
TRIAL = os.path.join(STATE, "trial.json")


def main():
    current = os.path.join(ROOT, "current")
    try:
        trial = json.load(open(TRIAL))
    except (OSError, ValueError):
        trial = None
    if trial:
        trial["tries"] = trial.get("tries", 0) + 1
        if trial["tries"] > 3 and os.path.isdir(trial.get("previous", "")):
            # the new one won't run: back to the one before
            link = current + ".tmp"
            if os.path.lexists(link):
                os.remove(link)
            os.symlink(trial["previous"], link)
            os.replace(link, current)
            os.remove(TRIAL)
        else:
            json.dump(trial, open(TRIAL, "w"))
    started = time.time()
    code = subprocess.call([sys.executable, os.path.join(current, "meterbridge.py")])
    if code != 0 and time.time() - started < 5:
        time.sleep(2)        # (a quick failure: don't spin)
    sys.exit(code)


if __name__ == "__main__":
    main()

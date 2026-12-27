#!/usr/bin/env python3
"""Report what changed in PebbleOS, pebble-tool and the Pebble SDK since the last review.

Usage: check.py          print the report
       check.py --ack    record the latest versions as reviewed
Needs git and the gh CLI. Changes nothing that is installed.
"""
import json
import re
import subprocess
import sys
import urllib.request
from pathlib import Path

STATE = Path(__file__).with_name("state.json")
CLONE = Path.home() / ".cache" / "pebble-updates" / "PebbleOS.git"
# Firmware paths whose changes can alter how a third party app builds, draws or gets data.
# The firmware moved from src/fw/ to pebble/ after 4.44, so both locations are listed.
APP_PATHS = [f"{root}/{name}" for root in ("pebble", "src/fw") for name in ("applib", "process_management", "process_state")]
APP_PATHS.append("tools/generate_native_sdk")
SYMBOLS = "tools/generate_native_sdk/exported_symbols.json"


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout.strip()


def fetch(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "pebble-updates"}), timeout=60) as response:
        return json.load(response)


def key(version):
    return tuple(int(n) for n in re.findall(r"\d+", version))


def latest_firmware():
    # Maintenance branches publish after newer versions, so take the highest number, not the newest date.
    tags = run("gh", "api", "repos/coredevices/PebbleOS/releases?per_page=100", "--jq", ".[]|select(.prerelease|not)|.tag_name")
    return max((t for t in tags.split() if re.fullmatch(r"v\d+\.\d+\.\d+", t)), key=key).lstrip("v")


def latest_tool():
    return fetch("https://pypi.org/pypi/pebble-tool/json")["info"]["version"]


def installed_tool():
    try:
        match = re.search(r"pebble-tool v([\d.]+)", run("uv", "tool", "list"))
        return match.group(1) if match else "not found"
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def active_sdk():
    try:
        link = Path.home() / "Library/Application Support/Pebble SDK/SDKs/current"
        return link.resolve(strict=True).name
    except OSError:
        return "unknown"


def tool_notes(seen):
    notes = json.loads(run("gh", "api", "repos/coredevices/pebble-tool/releases?per_page=30"))
    for release in notes:
        if key(release["tag_name"]) > key(seen):
            print(f"\n### {release['tag_name']} ({release['published_at'][:10]})\n{release['body'].strip()}")


def firmware_changes(seen, latest):
    if not CLONE.exists():
        CLONE.parent.mkdir(parents=True, exist_ok=True)
        run("git", "clone", "--bare", "--filter=blob:none", "https://github.com/coredevices/PebbleOS.git", str(CLONE))
    git = ("git", "-C", str(CLONE))
    run(*git, "fetch", "--quiet", "--tags", "origin")
    log = run(*git, "log", "--no-merges", "--format=%h %s", f"v{seen}..v{latest}", "--", *APP_PATHS)
    print(f"\nCommits in {', '.join(APP_PATHS)}:\n{log or 'none'}")
    api = run(*git, "diff", "-U6", f"v{seen}", f"v{latest}", "--", SYMBOLS)
    print(f"\nPublic API list ({SYMBOLS}):\n{api or 'unchanged'}")
    print(f"\nRead one with: git -C '{CLONE}' show <hash>")


def main():
    state = json.loads(STATE.read_text())
    latest = {"firmware": latest_firmware(), "tool": latest_tool(), "sdk": fetch("https://dash.repebble.com/api/sdk/latest")["version"]}

    if "--ack" in sys.argv:
        STATE.write_text(json.dumps(latest, indent=2) + "\n")
        print("Recorded as reviewed:", latest)
        return

    print("| | reviewed | latest | installed here |\n|---|---|---|---|")
    print(f"| PebbleOS | {state['firmware']} | {latest['firmware']} | on the watch |")
    print(f"| pebble-tool | {state['tool']} | {latest['tool']} | {installed_tool()} |")
    print(f"| SDK | {state['sdk']} | {latest['sdk']} | {active_sdk()} |")

    if key(latest["tool"]) > key(state["tool"]):
        print("\n## pebble-tool release notes")
        tool_notes(state["tool"])
    if key(latest["sdk"]) > key(state["sdk"]):
        print(f"\n## SDK changelog\nRead https://developer.repebble.com/sdk/changelogs/{latest['sdk']}/")
    if key(latest["firmware"]) > key(state["firmware"]):
        print(f"\n## PebbleOS {state['firmware']} to {latest['firmware']}")
        firmware_changes(state["firmware"], latest["firmware"])


if __name__ == "__main__":
    main()

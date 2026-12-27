---
name: pebble-updates
description: Check for new PebbleOS, pebble-tool and Pebble SDK versions, then report what changed and how it affects the watchfaces and watchapps in this repo. Use when asked to check for Pebble updates, what is new in PebbleOS or the SDK, or whether an update breaks a face.
---

# Pebble updates

1. Run `python3 .claude/skills/pebble-updates/check.py` from the repo root. The first run clones PebbleOS into `~/.cache/pebble-updates`.
2. If the SDK is newer, read the changelog page it prints. If PebbleOS is newer, read the commits that could touch a face with `git show`: drawing, fonts, text layout, framebuffer, layers and unobstructed area, animation and timers, tick service, AppMessage, persist, health, memory limits, and anything removed or changed in `tools/generate_native_sdk`. Firmware branches diverge, so a listed commit can already be in the previous version: check the SDK changelog before calling it new. An API added in the firmware cannot be used until an SDK ships it.
3. Check each candidate against the code before calling it an impact: grep the `src/` of every face and watchapp directory in the working tree for the API it changes. `aura-led-CGW-50` writes polygons straight into the framebuffer, so look at it first for graphics changes.
4. Report a version table, then the changes that matter, then one line per face: no impact, needs testing (say what to test) or needs a change. Say what was only read in the commits and not run on an emulator or a watch. A newer PebbleOS tag does not mean the watch has received it.
5. Do not upgrade, install or publish anything. Offer the command instead.
6. After reporting, run the script with `--ack` so the next run starts from these versions.

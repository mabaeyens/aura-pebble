# Distribution: publishing to apps.repebble.com

The Pebble appstore for faces is [apps.repebble.com/faces](https://apps.repebble.com/faces). Publishing is done through the developer portal at [developer.repebble.com/dashboard](https://developer.repebble.com/dashboard).

> Some of Core Devices' publishing docs are inherited from the original Pebble and Rebble, and a few URLs 404. The flow below is what the current tooling and 2026 blog posts describe; verify exact dashboard field names against the live portal at submission time.

## What you need first

- A **Pebble developer account** on the portal (GitHub sign-in).
- A built **`.pbw`**, the single artifact the store takes. `pebble build` produces `build/<face>.pbw`, and it bundles every platform in `targetPlatforms` (so one file covers Time 2 and the legacy watches).
- **At least one screenshot per supported platform.** For `emery`: `pebble screenshot shot.png --emulator emery`. `pebble publish` can also auto-generate these.
- A **25x25 PNG menu image** shown on the Pebble's main menu. White foreground on a transparent background (the launcher tints it). Kept at [`docs/store/menu-icon.png`](store/menu-icon.png) — the Aura "A" with its wind swish.
- A **public source-code URL** (this GitHub repo) and a **support email**.

## Three ways to publish

1. **`pebble publish`** (CLI, newest): builds, auto-generates per-platform screenshots and GIFs, and uploads. Lowest friction.
2. **CloudPebble** ([cloudpebble.repebble.com](https://cloudpebble.repebble.com)): publish straight from the browser IDE.
3. **Web dashboard** (manual): "Add a Watchface", then title, source URL and support email, then upload the screenshots and the `.pbw`, then confirm. Watchfaces need a screenshot but not a promo banner (watchapps differ).

No formal human review gate is documented; a listing goes live once the assets and `.pbw` are uploaded.

## Release checklist (per face)

- [ ] `package.json`: `displayName`, a real v4 `uuid` (`uuidgen`), `version` = `major.minor.0`, `emery` present in `targetPlatforms`, `watchapp.watchface = true`.
- [ ] `package.json` has a `usesPermissions` entry (with `reason` and `required`) for every host and API the face uses; see Permissions below.
- [ ] `pebble build` clean; check the memory-usage report is within budget.
- [ ] Sanity-check on the `emery` emulator, plus at least the round `chalk` layout.
- [ ] Screenshot(s) captured for each supported platform.
- [ ] 25x25 PNG menu image ready (`docs/store/menu-icon.png`).
- [ ] README and source URL current; version bumped.
- [ ] Publish, then confirm the live listing renders and installs on the real watch.

## Permissions (manifest v2)

Since SDK 4.44 the `.pbw` is marked `manifestVersion: 2` and the Pebble app asks the user to approve each declared permission when the face is installed. Without a declaration a v2 app has no internet and no location, so weather silently stops. Declare them in `package.json` under `pebble.usesPermissions`, once, with a short reason and whether the face works without it:

```json
"usesPermissions": [
  { "name": "Internet", "parameters": { "domains": ["api.open-meteo.com"] }, "reason": "To get the weather forecast", "required": true },
  { "name": "Internet", "parameters": { "domains": ["geocoding-api.open-meteo.com"] }, "reason": "To search for a city in settings", "required": false },
  { "name": "Location", "reason": "To show the weather where you are", "required": false }
]
```

Each Internet host is its own entry and covers its subdomains. Add `Health` for steps and heart rate. Keep `capabilities` too. List the same permissions in the README Privacy section and on the website privacy page. Minimum phone app: Pebble mobile app **2.0.0 or later** (permissions are on for everyone from 2.0.0; `reason` and `required` need 1.18.0.1 and are ignored by older apps; behaviour on apps older than 1.16 is not documented). After building, check `appinfo.json` in the `.pbw` for `manifestVersion` 2 and the permission list. The emulator does not enforce permissions, so the first install on a real watch (mobile app 2.0.0 or later) is the real test: accept the prompt, then confirm weather, GPS and, where used, health.

**Never publish without an explicit go-ahead.** It's outward-facing and hard to walk back.

## CloudPebble and this monorepo

CloudPebble ([cloudpebble.repebble.com](https://cloudpebble.repebble.com)) syncs a GitHub repo and builds the Pebble project at the **repository root**. This repo is a monorepo: each face lives in its own subdirectory (`aura-essential/`, `aura-led-CGW-50/`, `aura-sky/`, `aura-cityscape/`) and there is no project at the root, so a direct GitHub sync just builds the first subdir it finds (`aura-cityscape`, alphabetically) and ignores the rest. CloudPebble has no "build this subdirectory" setting; naming the CloudPebble project after a face does not select it.

Two ways around it:

- **Per-face deploy branch (keeps GitHub sync).** Point CloudPebble at a branch whose root *is* the face, generated with the helper:

  ```bash
  scripts/sync-cloudpebble.sh essential      # -> pushes branch cloudpebble-essential
  ```

  Then set the CloudPebble GitHub branch to `cloudpebble-<face>` and pull. Re-run the helper after committing changes to that face on `main`; it force-pushes the regenerated split (the branch is a mirror, not shared work, so the force push is expected). Commit the face's changes *first* — the split only captures committed content.

- **Zip import (no GitHub).** Import `<face>-<version>-cloudpebble.zip` (built with `git archive HEAD:<face>`, so the project sits at the zip root). Builds the right face immediately; re-import to update.

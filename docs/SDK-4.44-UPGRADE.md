# SDK 4.44 upgrade plan (done, real-watch checks pending)

Status (2026-12-13): done for all four live apps, released as Aura LCD 1.7.0, Aura Essential 1.7.0, Aura Sky 1.1.0 and Aura Cityscape 1.1.0. `usesPermissions` is written by hand in each `package.json` (`convert-manifest` merges the Internet hosts and drops the reasons, so only its `characterRegex` change was taken). SDK 4.44 is the active SDK and pebble-tool is 5.3.3. Still outstanding: real-watch checks on all four (permission prompt, weather, GPS, Health on Essential, AEMET and the Clay or openURL settings page on Sky and Cityscape), the CloudPebble build of `cloudpebble-essential` (synced, not yet built), and a real-device test on an app older than 2.0.0 if one is at hand (the minimum itself is documented below). Phase 4 (toolchain notes) is done: `CLAUDE.md`, `docs/DISTRIBUTION.md` and the release skill carry the permission rules.

## Why

4.44 adds nothing the faces need (the microphone is for watchapps only, and nothing in the changelog touches battery). Manifest v1 is deprecated and may stop building in a future SDK, so this is about not being caught out later.

## Phase 0: setup

1. Keep 4.44 installed, but release with 4.33.1 until a face is converted.
2. Work on a branch per face (`sdk-444-<face>`), not on main.
3. Check whether CloudPebble (pebble-tool 5.0.39) accepts manifest v2. Essential has a `cloudpebble-essential` deploy branch that would break if it does not.
4. Ask before using the emulator, pass `--vnc` and batch the runs.

## Phase 1: Aura LCD (pilot, 1.6.1)

1. `pebble convert-manifest`, then read the diff. It rewrites `characterRegex` from literal private-use glyphs to `\u` escapes; confirm the glyphs still render.
2. Clean build on 4.44, check the `.pbw` manifest and that the uuid is unchanged.
3. Install on the real Time 2 and run the checklist below.
4. Release as 1.6.1 with the `/pebble-release` steps only after the checklist passes.

## Real-watch checklist (every face)

- Weather loads on a fresh install.
- GPS location works, then city search, then a settings save that refetches at once.
- Forecast and sun times update.
- The Clay settings page opens and saves (untested so far).
- The face renders in native emery mode.

## Phase 2: Essential (1.5.1)

Same recipe. Settle the CloudPebble question first. Also check whether the heart-rate complication needs a permission.

## Phase 3: Sky and Cityscape

They also call `air-quality-api.open-meteo.com` and `opendata.aemet.es`. `convert-manifest` only finds URLs written literally in the JS, so read the provider code for dynamic URLs. Test both Open-Meteo worldwide and AEMET in Spain. Sky first, then Cityscape (they share the provider code).

## Phase 4: wrap-up

Update the toolchain notes in `CLAUDE.md` (the `pebble clean` rule may be obsolete, but only drop it after a rebuild proves it), `docs/DISTRIBUTION.md` and the release skill, add BACKLOG entries per face, then make 4.44 the default.

## Risks

- A missed domain makes weather stop silently on the phone; the checklist is the only guard.
- **Minimum phone app version (2026-12-13).** Pebble's plugin and permissions guide (developer.repebble.com/guides/plugins/preview) gives the anchors: permissions exist from mobile app 1.16 (preview, switched on in Settings, Plugins, Plugins / permissions preview, in 1.16 to 1.18) and are on for everyone from **2.0.0**. `reason` and `required` in `usesPermissions` need **1.18.0.1**, and older app versions ignore both, so on 1.18.0 the prompt still works and just has no reasons or Required/Optional split. So the supported minimum is **Pebble mobile app 2.0.0 or later**. The guide does not say what a manifest v2 `.pbw` does on an app older than 1.16, and the store listing data has no minimum-app field (only `compatibility.ios.min_js_version: 1`), so that case is unverified.
- Rollback is a normal patch release that reverts the manifest.

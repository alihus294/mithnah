# core/update (work order 6B)

Update packages for Mithnah: the `.mup` format, Ed25519 verification, full and file-level delta, staging for the launcher, quiet-time
policy, USB scan, signed online feed and resumable download. QtCore only (plus vendored Monocypher and miniz, and `core/storage`'s `FileOps` for flushing). Design source:
`docs/rebuild/spec/DIRECTOR-VERDICT.md` "Updates"; ruling 14 in `docs/rebuild/PHASE4-6-ORDERS.md`; launcher contract `launcher/README.md`.

| File | What |
|---|---|
| `package.h` | `.mup` verification (`verifyPackage`, `verifyAndExtract`); the order of checks is documented there |
| `manifest.h` | the signed manifest (format 1): complete target tree, `full`/`delta`, `source` package/base |
| `path_rules.h` | which relative paths a package may name (`..`, absolute, `C:`, UNC, `\`, ADS `:`, devices, 8.3 aliases, length, `.mithnah-tree`): `docs/rebuild/UPDATE-PACKAGE-RULES.md` |
| `crypto.h` | Ed25519 check (RFC 8032, Monocypher `crypto_ed25519_check`), trusted keys (two slots), SHA-512 |
| `staging.h` | writes `update\staging.tmp` -> `update\staging` + `staging.txt` exactly as `launcher/README.md` section 3 says; reads the launcher's `bad-versions.txt` and `last-result.txt` (`readApplyResult`) |
| `arming.h` | writes `update\armed`, the app's permission for the launcher to apply the staged update now (`launcher/README.md` section 3b) |
| `quiet_time.h` | when a staged update may be applied (activity, prayer margins, 02:00-03:30, startup/operator, 48 h grace) |
| `usb_scan.h` | finds `.mup` files on removable drives and verifies them; reports our empty or oversized files as refused, unopened |
| `usb_verdict.h` | which refused package the wall speaks about, if any (what counts as ours, the order, the start), and the memory of files already announced; verifies nothing |
| `feed.h` | signed `latest.json` + `latest.json.sig`; package choice (delta for this base, else full); URL policy (https only) |
| `http_client.h`, `resumable_download.h` | the one network seam and the portable resume/verify logic above it |
| `wininet_http_client.h` | Windows implementation over WinINet (no TLS library shipped). **Unverified on real Windows until CI**; one manual run of this source under Wine 6 passed (Range, cut, redirect, abort) |
| `update_errors.h` | stable `update.*` error codes |

## Package format (`.mup`)
A zip with exactly: `mithnah-update.json` (manifest, canonical JSON), `mithnah-update.sig` (64 raw bytes, Ed25519 over the manifest
bytes), and `files/<path>` for every manifest file with `"source":"package"`. Built by `tools/update/mkupdate.py`, signed by
`tools/update/sign.py` (see `tools/update/README.md`).

- The manifest always lists the **complete new tree**. A delta lists unchanged files with `"source":"base"`: their bytes come from the
  installed `app\` and must hash to the listed SHA-512 (otherwise `update.wrong_base`), and `baseVersion` must equal the installed version.
- The signature is checked over the raw manifest bytes **before** the manifest is parsed. Nothing is written outside the work directory
  before every check has passed.
- Version policy: strictly newer than the installed version (`update.not_newer` for a downgrade and for the same version), never a version
  in the launcher's `bad-versions.txt` (`update.bad_version`).

## Trusted keys (ruling 14)
`productionTrustedKeys()` returns the keys given at configure time: `-DMITHNAH_UPDATE_PUBKEY_A=<64 hex>` (and `_B`, the rotation slot).
The repository build sets none, so it trusts nothing and rejects every package and feed (`update.no_trusted_key`, fail closed).
The test keys in `tools/update/test-keys/` are only ever injected by tests. `release.yml` (6C) passes the
production public key(s) from the repository variables of the same names; the owner sets those after generating the key offline.

## Staging layout
Exactly `launcher/README.md` sections 1, 3 and 7 (6A's contract; this module originally proposed a different layout and adopted 6A's
when it landed):
```
R\update\staging.tmp\           work area (deleted at the start of each staging run, ignored by the launcher)
R\update\staging\staging.txt    mithnah-staging 1 / version V / [base B] / file <sha512> <size> <path> ... (every file of the new tree)
R\update\staging\files\<path>   payload files; a path absent here is taken from app\<path> by the launcher
R\update\bad-versions.txt       written by the launcher; read with readBadVersions() into VerifyContext::badVersions
```
Replacement order: fill and verify `staging.tmp\`, flush it to the disk, delete `staging\`, rename `staging.tmp\` -> `staging\`, flush the update folder. A
failed staging leaves a previously staged update untouched.

**On the disk before it is published** (ruling 99). Each payload file and `staging.txt` is flushed before it is closed, then every folder, inner ones first
(`storage::FileOps`: `FlushFileBuffers` / `fsync`). Without that, a power cut soon after staging can leave a `staging\` that looks complete and holds
zeros. A flush that fails is `update.io`, and nothing is published. On Windows the folder flush is best effort (phase 4-6 ruling 5); if the names are lost
anyway, the launcher finds a file missing or zeroed, throws the package away and counts it.
Cost: one flush for each payload file, one for `staging.txt`, one for each folder. An estimate, not a measurement: 10 to 50 ms each on an old hard disk, so a
full package of about 400 files takes 4 to 20 s longer, and a delta of a few files under a second; on an SSD it is hardly noticed. The time is spent inside `stagePackage`, which
belongs on the update worker thread and nowhere else: a hard disk that is busy flushing must not hold up the UI thread's event loop. `cancel` is looked
at between blocks of data, so a flush that has begun is finished first. `tests/unit/update/test_update_roundtrip.cpp` applies staged full and delta packages with the
launcher's real `UpdateApplier` (over 6A's in-memory file system) and compares the result with the new tree byte for byte.

Staging alone changes nothing. At a quiet moment (`quiet_time.h`) the app calls `armStagedUpdate(updateDir, common::systemClock(),
launcher::LauncherClient::uptimeMs())` and, only if that succeeded, exits with code 75 at once (Phase 7 wiring). The launcher applies a
staged update only with that marker, at most 10 minutes old; any other start leaves the update staged. Pass the raw PC clock, not a
corrected app time: the launcher compares the marker with the PC clock.

## Quiet-time policy
See `quiet_time.h`. Assumptions recorded for the director:
- The prayer margins (10 min before, 30 min after fajr/dhuhr/asr/maghrib/isha) apply to both triggers, the schedule and an operator's
  "install now": a restart must never blank the wall around an adhan. The armed marker enforces it: the launcher never applies an update by
  itself. There is no "at the next start" trigger (ruling 138): after a start the app waits for the window or the operator like any time.
- While the clock is unset (before this app's build), or when the time shown would be lost at a restart, nothing goes by itself: neither an update nor
  the weekly restart (R9, rulings 567 and 641; `ClockHold`). A person's own act does: "install now", or "yes" to a USB package ("check now" only prepares
  the update then). Under an unset clock the caller gives no prayer times, so that act waits for no prayer computed from a wrong date. In Doubt, or with only
  Windows' zone differing, the night window and the prayer margins work as always, on the time shown. The whole table:

  | State | By itself (update, weekly restart) | 48 h grace (update) | "install now", «نعم» to a stick | "check now" |
  |---|---|---|---|---|
  | Trusted, Zone | night window, outside the prayer margins | counts | outside the prayer margins | prepares, then as "install now" |
  | Doubt | the same, on the time shown | does not count | the same | the same |
  | not Unset, but lost at a restart | held, `clock_lost_at_restart` | held | outside the prayer margins | only prepares |
  | Unset | held, `clock_unset` | held, no stamp taken | goes ahead, no prayer times used | only prepares |

  A request to install is valid for the hold that was on the screen when it was made, and for no worse one (`requestStands`; rulings 700, 750, 751).
  One that ends is named in the log; the settings give the clock's reason again, and the person presses again under it:

  | The screen said when he asked | Now: no hold | Now: lost at a restart | Now: Unset |
  |---|---|---|---|
  | no hold | stands | ends (751) | ends (700) |
  | lost at a restart | stands | stands | ends (700) |
  | Unset | stands | ends (751) | stands |

- Unknown prayer times (polar guard, bad location) skip the prayer rule, so an update is never blocked forever.
- "Preferably 02:00-03:30": after 48 h staged without a window opportunity, any quiet moment qualifies (at high latitudes fajr can fall
  inside the window every night). The 48 h count on one clock, the one `now` comes from. A staging stamp that cannot be true (after now, before
  this app's build) or that was taken while the time was in Doubt or Unset is unknown: no grace, only the night window (ruling 626). Nor is there any
  grace while the present time is in Doubt or Unset (ruling 642). Windows' zone differing from the mosque's, alone, changes nothing: both ends are
  read the same way (ruling 655). Staging the waiting version again (the feed offers it at every start) keeps a valid stamp and never puts a worse
  one in its place (ruling 659).

## Download
`downloadResumable` resumes a `.part` file with `Range`, accepts 206 only with a matching `Content-Range`, restarts on a server that
ignores Range (200), 416, or a lying Content-Range, keeps the part on a cut connection (also across restarts), and publishes the file only
after size and SHA-512 equal the signed feed. Plain http is refused except for loopback when a test opts in. Tests:
`tests/unit/update/test_update_download.cpp` against `local_http_server.cpp` (portable socket client double on every platform, the real
WinINet client as well on Windows).

## Notes for the Phase 7 wiring
- `choosePackage` prefers a delta. If its staging fails with `update.wrong_base`, call it again with `DeltaPolicy::FullOnly`.
- Stage only after the app has given its healthy signal: until then the launcher may still be using or deleting `update\staging\`
  (`launcher/README.md` sections 1 and 3).
- Read `last-result.txt` (`readApplyResult(updateDir)`) after a start, act on it, then delete it. The values and what to do are the table in
  `launcher/README.md` section 7. Three of them need code:
  - `BaseMismatch`: the launcher threw the delta away because it does not fit the installed files. The version is **not** bad: call `choosePackage` with
    `DeltaPolicy::FullOnly`, stage and arm the full package of the same version. Remember "full only" for that version until it is confirmed, or the next
    check stages the same delta again.
  - `Postponed` with reason `kReasonBuildInterrupted`: the power went while the launcher was building; the update is still staged. Arm it again at the next
    quiet moment. From `count >= kMaxInterruptedBuilds` (3 in a row) stop arming this version by itself and show "needs attention" in the settings; arm only
    when the operator asks for it or a USB package is put in. Keep that decision with the version in the app's own state: the file is deleted after
    reading, and the launcher writes it again only after another cut.
  - `Rejected` with `count > 0`: the launcher threw a package away that was damaged after staging, or that could not be built or swapped in. The version is
    **not** bad: stage it again. From `count >= kMaxDiscards` (3) on stop staging this version by itself, show "needs attention", and go on only when the
    operator asks or a USB package is put in. `Rejected` with `count == 0`: staging it again is of no use.
  - The two counts are two series: `kind` tells them apart (`Postponed` = builds cut, still staged, stop arming; `Rejected` = packages thrown away, stop
    staging). Neither resets the other, so keep them apart in the app's state too.
- A package that fails its own signed manifest (`update.hash_mismatch`, or any other error of `stagePackage`) is a bad download, not a bad version:
  `stagePackage` has removed its work folder and written nothing to `bad-versions.txt`. **7-INT**: delete the `.mup`, and count it in the app's own state
  for the same back-off (3 in a row for one version; another version or a confirmed one resets it). The launcher never sees these, so its `count` does not
  hold them.
- `downloadResumable` makes no request when the finished file is already there with the feed's size and SHA-512 (ruling 669); it is staged and
  checked like a fresh one. The app fetches it anew, once, if it cannot be staged, and deletes the finished files of versions not newer than
  the installed one when the launcher has confirmed that one (ruling 673).
- `bad-versions.txt` lists versions that failed their trial, nothing else. Arm a staged update at most once per quiet window: an app that re-arms right
  after a failed build uses its three attempts up in one night.
- An update can also stay staged after exit 75 without a `last-result.txt`: not armed, not enough free space (twice the new tree), an unreadable
  `bad-versions.txt` or `app\.mithnah-tree`, or an ordinary build error. Try again at the next quiet window.
- `staging\` gone and no `last-result.txt`: the launcher refused the update but could not write the file (full disk). Check `bad-versions.txt`; a
  version that is not listed may be staged again.
- `VerifyContext::installedAppDir` is the running app's own folder (`applicationDirPath()`): during a blocked rollback that is `app.old\`.
- `stagePackage` blocks (hashing, flushing every file to the disk, up to 750 ms of pauses per retried directory step): worker thread only, never the UI
  thread (cost: "Staging layout").
- `latest.json` pins the bytes of the signed `.mup`: sign packages first, then build the feed (`tools/update/README.md`).
- `removableDriveRoots()` lists `DRIVE_REMOVABLE` only; large USB disks that Windows reports as fixed are not scanned.
- **1.0.4 (lane U).**
  - `readStagedFor(updateDir, installed)` is `readStaged` with the launcher's own refusals (ruling 689): a staged version that is not newer than
    `installed`, or is in `bad-versions.txt`, reads as nothing staged (`not_newer` / `bad_version`). The app offers and arms only what this returns.
    `armStagedUpdate(..., installed)` uses it, so no marker is written for a version the launcher would throw away. The app never deletes `staging\`; the
    launcher does at its next start (ruling 855 Q3).
  - `verifyManifestOnly(mupPath, ctx)` runs checks 1 to 6 of `stagePackage` (signature, manifest, bad versions, base) and no extraction. It is the same code:
    both call the one `checksOneToSix` (ruling 855 Q10).
  - `checkStaged(mupPath, ctx, updateDir)` says whether `staging\` is still exactly what that signed package stages: `staging.txt` byte for byte as
    `renderStagingDescriptor` writes it, no other entry under `staging\`, `files\` holding exactly the package's files, each with its SHA-512. `why` names
    the first check that failed (`package <code>`, `descriptor`, `files`, `hash <path>`, `cancelled`). The automatic check uses it so that the version
    staged now is not rewritten every day, and is staged afresh only when it is damaged (rulings 659, 668).

## Not here (Phase 7 / other orders)
The update state machine and UI binding (check at start/midnight, offline retry, state shown in settings), drive-arrival notification,
the Arabic prompt, and exit code 75 are app wiring. Signing ceremony and release upload are 6C/owner.

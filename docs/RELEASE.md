# Release playbook

How to cut a release of Mithnah (the Qt rebuild) that installed screens will accept as an update.
This replaces the Electron-era playbook (electron-builder, `latest.yml`, `npm`), which is obsolete.

Sources: `.github/workflows/release.yml`, `.github/workflows/rehearsal.yml`, `docs/KEYS-PROCEDURE.md`, `tools/update/README.md`.
Anything marked **(not verified)** was written from reading those files or from general GitHub behaviour, not from running it.

## What a release is

A tag `v<major>.<minor>.<patch>` makes `release.yml` build a **draft** GitHub release with:

| File | What |
|---|---|
| `Mithnah-<ver>-setup.exe` | the per-user installer (this is what an operator downloads) |
| `Mithnah-<ver>-full.mup` | the full update package |
| `Mithnah-<prev>-to-<ver>-delta.mup` | delta from the previous published release (absent when there is none; the first release of the rebuild has none, and the Electron-era releases v0.1.0 to v0.6.0 are skipped) |
| `Mithnah-<ver>-card-ar.html` | the printable Arabic card (a copy of `docs/card/card-ar.html`; the release fails when that file is missing) |
| `SHA256SUMS` | checksums of every `Mithnah-*` file |

The `.mup` packages built by CI are **unsigned**: installed screens reject them. The owner signs them offline, builds the update feed
(`latest.json` and `latest.json.sig`), and only then publishes. The workflow never publishes, pushes or tags by itself.

## One-time prerequisites

1. **The repository is public.** `release.yml` declares `permissions: contents: write` itself (it creates the draft and uploads assets), so the
   repository's default "Read and write" workflow setting is not needed. It matters only if an organisation or repository policy caps the token's
   permissions below what the workflow asks for **(not verified: no such cap was looked for)**; then raise it for this workflow.
2. **Signing keys** exist and are kept as `docs/KEYS-PROCEDURE.md` says (private keys never enter the repository or any cloud service).
3. **Repository variables** (Settings, Secrets and variables, Variables). The release stops with an error when a required one is wrong:
   - `MITHNAH_UPDATE_PUBKEY_A`: the production public key, 64 lowercase hex characters (the `.pub` file from `tools/update/keygen.py`).
     Required. Test keys committed in the repository are refused (`tools/ci/check_release_keys.py`).
   - `MITHNAH_UPDATE_PUBKEY_B`: the second (reserve) public key, 64 lowercase hex characters, different from A. Required (ruling 440): it is the
     only way to update the installed screens if key A is lost or leaked.
   - `MITHNAH_UPDATE_FEED_URL`: `https://github.com/<owner>/<repo>/releases/latest/download/latest.json`. Required.
   - `MITHNAH_REGION_PROFILE`: the region profile id (a file in `content/profiles/`). Default `ahsa`. A place still marked `"proposed": true`
     in the profile stops the release.
   - `MITHNAH_RELEASE_WITHOUT_UPDATE_KEY=true`: lets a release be built with no update key. Such a release can **never** accept an update. Do not set it
     for a real release.
   - `MITHNAH_RELEASE_SINGLE_KEY=true`: lets a release be built with key A only (B unset). If A is lost or leaked, such installs can never be updated
     again. Do not set it for a real release. Each override must be exactly lowercase `true` and prints a warning in the release log
     (`docs/KEYS-PROCEDURE.md` section 6).
4. **No code signing certificate yet.** Windows SmartScreen shows an "unknown publisher" warning on first install (see
   `docs/SIGNPATH-APPLICATION.md`). `docs/FOR-MOSQUE-OPERATORS.md` explains the two buttons to the operator.

## Per-release procedure

1. **Bump the version** in `CMakeLists.txt` (`project(Mithnah VERSION x.y.z ...)`, line 3; it was `1.0.1` when this was written). Semver. Never reuse a version
   number: go forward, not back. Commit and push the branch.
2. **Wait for `ci.yml` to go green on exactly that commit.** `release.yml` refuses a SHA with no successful `ci.yml` run. (`fast.yml`, the short answer on a working branch, does not count.)
   - **Green is not enough: the start gates must have been measured (ruling 579).** Look for `START GATES: MEASURED, PASS` in the log of the `start-gates` job.
     The release reads the verdict that job uploaded (`start-gates-verdict`, checked by `tools/ci/check_start_gates.py`) and refuses when the run did not measure
     (a noisy runner), or when the verdict has expired or belongs to another commit, run or attempt.
   - **How to make a fresh verdict:** re-run the whole `ci.yml` run of that commit, or its `start-gates` job alone (`clock-set` re-runs with it; after 7 days the files of `windows-build` have expired, so re-run the whole run), wait for the same line, and then re-run the failed `release` run
     (Actions > release > Re-run all jobs; the tag is already on GitHub, so pushing it again starts nothing). Re-running only another failed `ci.yml` job (`windows-gates`, `windows-tests` or `acceptance` too) turns the run green but leaves the old verdict, and the release refuses it: re-run `start-gates` as well.
   - Tried on GitHub with a small workflow (`docs/rebuild/phase8/START-GATES-EXPERIMENT.md`): a failed run, a verdict of an earlier attempt, a whole re-run, one
     job re-run. **(not verified on GitHub: an expired verdict; a real release that reads a verdict of the real `start-gates` job.)**
2a. **Reconcile the release's list with the commits (the gate, ruling 541; from 1.0.3 on).** Before the tag, list every row of
   `docs/rebuild/phase8/UX-AUDIT-TABLE.md` and every coherence finding or ruled item that is assigned to this release, and beside each the commit that
   closes it (check with `git merge-base --is-ancestor <sha> <the SHA of record>` and by reading what the commit changed). A row with no commit is built or moved
   to a later release with a line in the table, by a ruling. Put the list in `docs/rebuild/phase7/FINAL-TABLE.md`, as it stands for 1.0.2 under "Reconciliation of 1.0.2 as shipped".
3. **Tag and push the tag**, `v<version>` (it must equal the version in `CMakeLists.txt`, or the workflow stops):
   ```sh
   git tag -a v<version> -m "Mithnah v<version>"
   git push origin v<version>
   ```
4. **Watch the `release` workflow.** In order, it checks the tag against `CMakeLists.txt`, the card, the region profile, the green `ci.yml`, the measured start gates, the update key and
   feed variables; builds with Qt 5.15.2 and MinGW 8.1 (32-bit); runs the full ctest; checks that the release exe holds no acceptance switch and no test key;
   stages the tree; runs the Qt provenance check (W1) and the PE audit (W3); builds the installer with the pinned NSIS; builds the full package and the delta;
   writes `SHA256SUMS` and the release notes; creates (or refreshes) the **draft**. It also uploads the files as a workflow artifact.
5. **Sign offline, on the owner's machine** (`docs/KEYS-PROCEDURE.md`, section 3, is the checklist; the draft's notes print the same commands with the real names).
   Download the draft's files into one folder, then, in this order:
   ```sh
   python tools/update/sign.py --key key-a.key --mup Mithnah-<ver>-full.mup
   python tools/update/sign.py --key key-a.key --mup Mithnah-<prev>-to-<ver>-delta.mup          # only when there is a delta
   python tools/update/sign.py --verify --pub key-a.pub --mup Mithnah-<ver>-full.mup           # one line per package: signed with the right key?
   python tools/update/sign.py --verify --pub key-a.pub --mup Mithnah-<prev>-to-<ver>-delta.mup   # only when there is a delta
   python tools/update/mkupdate.py latest --full Mithnah-<ver>-full.mup --full-url <tag URL>/Mithnah-<ver>-full.mup \
       [--delta ... --delta-url ...] --out latest.json --key key-a.key
   python tools/ci/check_release_feed.py feed latest.json <owner>/<repo> v<ver> --assets Mithnah-<ver>-full.mup[,<delta>]
   python tools/update/sign.py --verify --pub key-a.pub latest.json
   sha256sum Mithnah-* > SHA256SUMS      # in the folder holding EVERY Mithnah-* file (setup.exe, signed .mup files, the card)
   ```
   The `--verify` lines check the signature against the **public** key, the package rules and every payload hash: a package signed with the wrong key, or one
   that a device would refuse, is found here and not after publishing. Do not publish when one says `INVALID`.
   The order matters: signing rewrites the `.mup`, and `latest.json` pins that file's size and SHA-512. Package URLs in the feed name the release tag
   (`releases/download/v<ver>/`), never `latest`. If `check_release_feed.py` fails, do not publish.
6. **Replace** the draft's `.mup` files and `SHA256SUMS` with the signed ones, **attach** `latest.json` and `latest.json.sig`, and write the human release
   notes (the generated notes are instructions for the owner; editing them is optional **(not verified: re-running the workflow refreshes the notes)**).
7. **Publish** the release. From then on `releases/latest/download/latest.json` serves the new feed.
8. **Rehearsal.** `rehearsal.yml` runs every night at 00:30 Riyadh time. For the latest published release that has not been rehearsed it installs the
   previous release's installer, lets the shipped wall find, download, verify, stage and apply the update at its quiet hour, and quotes the logs as
   evidence. Check its run (step summary; two jobs, `previous` by the delta and `two-back` by the full package; artifacts `rehearsal-<tag>-from-<base>-ok` or `-failed`; input `only` runs one job). A run can be started by hand (`workflow_dispatch`, input `force`)
   between 22:30 and 02:15 Riyadh time. It needs a previous published release of the rebuild; with none it ends green and does nothing.

## If a release is bad

- Never reuse the version. Cut the next patch version with the fix and publish it; screens update from the feed.
- A screen whose update fails its trial rolls back by itself to the earlier version (`launcher/README.md`).
- To stop new screens fetching a bad published release, remove it from the "latest" slot: mark it pre-release or delete the release, so
  `releases/latest/download/latest.json` no longer resolves to it **(not verified: relies on GitHub's "latest release" excluding drafts and pre-releases)**.
- Keys lost or leaked: `docs/KEYS-PROCEDURE.md`, section 4.

## Not verified when this was written

- Nothing in this file was run. The workflow steps are described from `release.yml` and `rehearsal.yml` as they were committed.
- The GitHub behaviours marked above, and the exact page layout of the Releases UI.
- That the nightly schedule of `rehearsal.yml` has rehearsed a release by itself. The schedule has fired every night since 2026-12-15 (runs 49653785522 to 50542700108, all green), but each of those runs only planned and found nothing to rehearse. The real rehearsals are run 50178688125 (1.0.0 to 1.0.1, by the delta package) and run 50546805389 (1.0.2: job `previous` by the delta package from 1.0.1, job `two-back` by the full package from 1.0.0), both started by hand and green; their evidence is in `docs/rebuild/phase7/FINAL-TABLE.md`.

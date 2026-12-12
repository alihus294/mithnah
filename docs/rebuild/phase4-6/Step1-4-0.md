## Status
- PASS: build of the whole tree (Ninja, `mithnah-qt-dev`, 403 targets, warnings as errors) with the resumed worker's files.
- PASS: 10 of 10 4-0 ctest targets on the normal build. They are content_custom_store, content_fold, content_pack_reader, content_deck_builder, content_real_pack, content_library, slideshow, tracker, tracker_select and appstate.
- PASS: the same 10 under `tools/ci/ctest-tz.sh` (UTC, Asia/Baghdad, America/New_York). Each TZ printed "100% tests passed, 0 tests failed out of 10".
- PASS: the same 10 under ASan (`-DMITHNAH_SANITIZE=ON`) after one fix, below. Last run was "100% tests passed, 0 tests failed out of 10".
- PASS: `tools/ci/hygiene.sh` prints "hygiene OK". A grep of my core files found no QtGui/QtWidgets, system clock, `throw`, private header or `<filesystem>`.
- NOT RUN: the full ctest suite. Other workers' tests are mid-flight, so I ran only my modules.

## What I did on resume
The resumed worker's files were complete and compiled. I treated them as unverified and ran everything myself. Two defects turned up, both in tests:
1. `tests/unit/content/test_content_real_pack.cpp` failed on deck `samat`. F3-core ruling 13 now makes `pack.py` give samat the hidden reason `missing-glyph`, but the test only accepted `incomplete`. The test now accepts `incomplete`, `missing-glyph` and `pending-quran-text-review`. The comment on `PackRecord::hiddenReason` in `core/content/pack_reader.h` is updated too. The reader itself already passed the reason through unchanged.
2. `tests/unit/content/test_content_library.cpp` `browsePaging()` held a `const LibraryEntry&` into a temporary `LibraryPage`. ASan reported a heap-use-after-free. It is now a copy. Only the test was wrong.

## Evidence
- Real-pack test, normal build: "test_content_real_pack ... Passed 0.16 sec". It builds `real-content.pack` with `tools/content/pack.py --no-validate` and checks:
  - every deck round-trips byte for byte against its source file (SHA-256);
  - `loadDeck` slide counts, kind, title and subtitle match;
  - the C++ fold equals the Python `titleFolded` stored in the pack;
  - deck ids are path-safe and `custom-` is not used;
  - kind counts are dua 542, ziyarah 12, taqib 6;
  - `contentSha256` recomputes;
  - open reads only the header and index.
- The shared fold vectors in `tests/content/fold_vectors.json` run in `test_content_fold`.
- Coverage of the spec list is present by test name:
  - Slideshow (`test_slideshow`, against `fake_paginator.h`): open and replace, clamped start page, close, next, prev, first, last, goto clamped, blank toggle and explicit, every navigation clears blank (also when the page cannot move), single-page deck, reopening the same deck is a no-op, customDeckPages, `tasbihIsOnePageWhateverThePageSize`, realDeckWalk, repaginate, and a fake-paginator contract check.
  - AppState: `slideshowNoOpsDoNotBroadcast`, `trackerNoOpsDoNotBroadcast`, one counter across topics, `ifRev` conflicts per topic, no-deck beating conflict, rejections, crash-resume open at a page, observers seeing the same sequence, and a re-entrant command from an observer.
  - Content: custom deck layout and limits (id 80, title 200, source 120, body 20,000), custom ids matching the protocol, tasbih deck layout.
  - Tracker: `afterMidnightIsYesterdaysIsha`, `fridayDhuhrSlotIsJumuah`, and `openClearsDisplayOnly`.
- AppState uses one counter per epoch, as protocol README section 2 specifies. Each topic (dashboard, slideshow, tracker) remembers the rev of its own last change, and `ifRev` is compared against that.

## Files written (all of the 4-0 order)
- Commit `aad05a5`, "feat(4-0): shared app state ...".
  - core/content: `deck.{h,cpp}`, `pack_reader.{h,cpp}`, `search.{h,cpp}`, `library_index.{h,cpp}`, `deck_builder.{h,cpp}`, and an extended `CMakeLists.txt`. `custom_store` is untouched.
  - core/slideshow: `slideshow.{h,cpp}`, `paginator.h`.
  - core/tracker: `tracker.{h,cpp}`, `prayer_select.{h,cpp}`.
  - core/appstate: `app_state.{h,cpp}`.
  - Tests: `tests/unit/{content,slideshow,tracker,appstate}/**`, covering the content tests listed above plus `pack_test_util.h` and `fake_paginator.h`.
- Commit `2f96979`, the test-only ASan fix to `test_content_library.cpp`.
- Both commits are local. My rules forbid pushing, so the main session must run `git pull --rebase origin rebuild && git push origin rebuild` and the Windows CI.
- I did not touch the other workers' uncommitted files.

## Verified vs assumed
- Verified by running the checks above: the Linux x86_64 build, tests, ASan and the 3-TZ matrix.
- Assumed or not verified:
  - MinGW 8.1 and the 32-bit Windows build have not been exercised. The code uses no `std::filesystem` and no libm, but treat it as unverified until CI.
  - I did not re-audit the AppState command order against protocol README 3.3 steps 10 to 13 line by line. The code checks no-deck or tracker-closed, then conflict, then rejection, then no-change or applied, and the tests cover that order.
  - The real Paginator (app/slideshow, 4-3) is not written. The fake only checks the contract documented in `core/slideshow/paginator.h`.

## Open items for the director
1. `tracker.setRakahs` while the tracker is closed is accepted and changes the snapshot, so it bumps the tracker rev. This follows the protocol table ("works while closed"). Please confirm.
2. `dashboardChanged(fingerprint)` only counts a change when the fingerprint differs. 4-2 and 5A must pass a hash of the payload without the server clock, or the minute tick will broadcast.
3. Custom deck protocol ids are mapped from the store's `custom:<id>` by `customDeckIdFor` to `custom-[a-z0-9]{1,73}`. Two different store ids could in theory collide after lowercasing and stripping. `customIdCollisionsStayUnique` covers the library side. 5A should treat the mapping as one-way.

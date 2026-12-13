Everything in this round is committed, and all checks I could run pass. Nothing is pushed.

**Commits**
- **Ruling 138 (b8cdd82):** removed the unused `AtStartup` arming trigger, and corrected `quiet_time.h`, `core/update/README.md` and the quiet-time test.
- **Ruling 137 (a712dd9):** the `--test-hooks` reader check now scans every file under app/, core/, remote/ and launcher/ (docs and images skipped).
- **CR-2 B1 (611cffc), B2 (93f5966), rulings 142–144 (f9a3f74, 50b6bdc, cc6c839, c1084ee):** I already reported these to you mid-task. c1084ee fixes a MinGW compile failure in cc6c839 (`std::mutex`, `QThread::create`).
- **Ruling 135 (fe319f4):**
  - The option `MITHNAH_ACCEPTANCE_BUILD` is in the top-level CMakeLists.txt, off by default.
  - With it on, `app/integration/acceptance_switches.*` and `#ifdef` blocks in main.cpp add the four switches. Each needs `--test-hooks`.
  - With it off, none of the four names is in the exe. `int_acceptance_names` scans the built exe in both configurations.

**Red, then green:** each fix fails its test when broken in a copy and passes on the real code. That covers B1, B2, 137, 142, 144 and a switch name planted in the shipped build. For 143, the new hygiene rule fails on the old tree.

**Checks**
- Every commit builds on its own.
- Full suite at fe319f4: 124/124.
- Acceptance-build tests: 5/5 pass.
- hygiene.sh and its self-test pass.
- ASan on the touched tests: 7/7, run on cc6c839 before c1084ee; not re-run since.
- MinGW cross-compile: no compile errors.

**Decisions for you**
1. P's feed step names packages `file:///`, which core/update refuses. The loopback feed serves `http://127.0.0.1/latest.json` from the folder, and the packages must be named `http://127.0.0.1/<file>`. P's `url` lambda needs that change.
2. Contrary to the ruling's wording, no test key is compiled in: the acceptance build takes the public key from a file passed with `--test-update-pub`, as `contract.json` describes.
3. Speeding up the clock does not shorten timers that wait in real milliseconds.
4. The remote testhost includes `secrets_store.h` indirectly, through the app's adapter. The text-based hygiene rule passes, but that is a loophole.

**Not verified until Windows CI:** the detached prompt thread and the start-up rule check.

**Re-check at c1084ee: ACCEPTED.** The fixes in 611cffc, 93f5966, f9a3f74, 50b6bdc, cc6c839 and c1084ee hold. I built a `git archive` of c1084ee in mithnah-qt-dev: test_int_update 19/19, test_int_app 44/44, test_int_remote 54/54 and test_remote_server 79/79 pass, and `hygiene.sh` is OK.

- **B1 fixed.** `update_controller.cpp:66-76`: while the version is stopped, every resting phase now becomes Failed with `update.needs_attention`. My two probes, now `theNoticeSurvivesARestart` and `theNoticeSurvivesAnOfflineCheck`, pass. They check both the phase and the code, so no other wrong state can pass them. Only "check now" or an operator-confirmed USB package clears the counts.
- **B2 fixed.** `integration.cpp:325-328`: no exit while any overlay is open (`count()==0`, which includes the PIN pad, quit dialog, time panel and USB question) or the slideshow is on. This covers both exit 75 and exit 76. Arming is not stuck: nothing is saved while blocked, so the next tick goes ahead (the test closes the overlay and gets the exit).
- **142.** `commands.cpp:158`: only the phone's mutating commands are refused. Wall actions never pass through the server.
- **143.** No object of `mithnah_remote_server` includes `secrets_store.h`, `pin_worker.h`, `usb_pin_reset.h` or `security/pin.h`, even indirectly; I checked with `ninja -t deps`. The adapter keeps the store private (`device_store_adapter.h`), and `app/` is not on the server target's include path. Only the testhost, which is test code and never linked into the app, owns a SecretsStore.
- **144.** `integration.cpp:196-216`: the firewall job's answer is posted only under the mutex while the owner exists, so there is no use-after-free. The quit-within-2 s test passes.

**Not blocking:**
- A screen left open with no idle close (I found no auto-close timer for settings or library) blocks exit 75 and 76 indefinitely, with nothing on the panel to say so. This follows ruling 141 as written; add it to the residual risks.
- A phone's `time.sync` can hold the time panel open for up to 60 s, after which the 10-minute quiet period applies. That is a negligible delay.
- The B2 test has no slideshow or time-panel rows.
- Real Windows was not checked.

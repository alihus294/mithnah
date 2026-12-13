Commit 20783f5 (not pushed). Only my 3 paths were committed; other agents' modified files (ci.yml, release.yml, integration.cpp, update_controller.cpp, ...) were left alone. The update_controller.cpp changes are uncommitted and postdate aa839a7, so the guide's update text may need a re-check against them.

Files (all Arabic): docs/FOR-MOSQUE-OPERATORS.md (replaced, 9 sections), docs/rebuild/RESIDUAL-RISKS.md (new), docs/rebuild/OWNER-HANDOVER.md (new). Ruling 145 is in RESIDUAL-RISKS section ب, first row.

Checks: a script matched every «quoted» string in the guide against app/*.cpp, core/errors/*.cpp and the NSIS file. Result: 0 mismatches except the items below, plus 3 strings built in code from pieces and checked by hand. I did not build or run anything.

Unverified, written conservatively:
- Windows SmartScreen wording «مزيد من المعلومات» / «تشغيل على أي حال» (from the old guide), and the Explorer label «امتدادات أسماء الملفات».
- The Windows "date and time" window and the time-zone choice in it (only the code's steps up to "Date and time" are quoted).
- Autostart "after Windows sign-in", inferred from the HKCU Run key.
- When a USB update installs after Enter: the code says "operator request at the next quiet moment" and at most once per night, so exact timing is unconfirmed.
- Bottom-left "القائمة" button position, from code geometry (no golden shows it).
- That the old program's own settings file is left untouched (I dropped that claim).
- Whether the clock warning clears after "نعم، صحيحان" in every case (a warning for a clock earlier than the build date needs a Windows fix).
- Several risk rows in RESIDUAL-RISKS use qualitative likelihoods from the reports. The "was run on the shipped exe" claims for the 135 tests are worded as planned, since I did not confirm any CI result.

Screen text unclear for elderly readers (suggestions only):
- core/errors/messages_ar.cpp:179-180: the hint «فعّل القفل من الإعدادات» refers to the kiosk lock toggle that decision 3 removed.
- app/settings/strings_ar.cpp:152 and :164: "USB" and "PIN" in Latin letters; a bare «تعذّر فحص التحديث» with no next step.
- app/pairing/strings_ar.cpp:40: «جدار حماية ويندوز» with no steps; in the real app that state is the Missing screen with a button.
- app/wall/wall_strings.cpp:42: the restore warning does not say what happened or that it clears after opening F3.
- app/settings/strings_ar.cpp:209: «اضغط السهم للأسفل» is easy to miss.

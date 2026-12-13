## Visual verdict at 1aa36d1: RETURNED

Status per group: wall ACCEPTED, pairing ACCEPTED, slideshow ACCEPTED, tracker ACCEPTED. Settings, onboarding, library and help are RETURNED for the blocking findings below.

### Blocking
1. **The time warning focuses the wrong next step.** Seen in `tests/visual/settings/golden/settings-time-warning.png`, `-1366x768.png` and `-1920x1080.png`. The red line says the date is wrong, but the only visible button is «نعم، صحيحان», and it has the focus. The «إن كانا خاطئين» steps are below the fold at all three sizes (they are visible only in `settings-time.png`). An operator who presses Enter confirms a wrong clock. This is DOC #5, and it is real. Source: `app/settings/strings_ar.cpp` (TimeQuestion) and the time-tab layout and focus in `app/settings`.
2. **Raw technical values are shown to the operator.**
   - `onboarding/golden/onboarding-confirm.png` shows «الدولة IQ» and «Asia/Baghdad» on the very screen that asks «هل هذا موقع المسجد؟».
   - The same `Asia/Baghdad` appears in `settings-location-default-warning.png` and `help/golden/help-bottom.png`. The coordinates there use a Latin comma.
   - `onboarding-search-results.png` and the Windows `first-run-1920x1080.png` show "IQ", "IN" and the Latin "Najafgarh".
   - Source: `app/onboarding/location_overlay.cpp:100,108,507`, plus the settings and help value rows.
3. **The library editor body is flush left.** In `library/golden/editor-1280x720.png` the Arabic body text sits at the left edge of the box, while the title and source fields are right-aligned. Source: the QPlainTextEdit at `app/library/library_dialogs.cpp:129-143`. Setting `setLayoutDirection` there does not right-align the document.
4. **Help names the keys in English.** `help-full-1280x720-middle.png`, `help-full-1366x768-middle.png` and `help-full-settings-open-1280x720-middle.png` say "Up / Down / Left / Right / Enter / Space / PgDn". The slideshow footer, by contrast, says «السهم الأيسر». An operator who reads no English cannot use the settings keys, and those keys matter because left increases a value and right decreases it.

### Non-blocking
- **One PIN, four names:** «رمز PIN» (`settings-gate.png`), «الرمز السري» (`settings-gate-wrong.png`), «الرقم السري» (`pairing-gate.png`) and «رمز الحماية (PIN)» (`settings-advanced.png`). "PNG" appears in `settings-basics.png` and "GPS" in `settings-choice-list.png`.
- **Month names differ:** settings shows «تشرين الأول» (`settings-time.png`, from `app/settings/strings_ar.cpp:250`), while the wall shows «ديسمبر/مارس» (`app/wall/wall_strings.cpp`).
- **Primary button side is inconsistent:** «فتح» is on the left in the gates but on the right in the onboarding, pairing and editor screens. Close is top-left in most screens, red and top-right in `slideshow/chrome-*.png`, and bottom-right in `tracker/*`.
- **Restore warning has no key:** `wall/restore-incomplete-1280x720.png` says «افتح الإعدادات» with no F3, unlike the other wall warnings. DOC #4 (`wall_strings.cpp:42`) is partly real: the text gives the reason and F3, but does not say the warning clears.
- **Crowded wall text shrinks:** in `restored-`, `restore-incomplete-` and `crowded-1280x720.png`, the dates line drops to about 11 px and the card times shrink sharply. The 20 px floor (`wall_layout.cpp:14-15`) covers only the location line and the warnings.
- **Number agreement is wrong:** «٤ ساعة», «٧ دقيقة و ٩ ثانية», «بعد ٩ يوم» (`countdown-1920x1080.png`, Windows wall). This follows the spec (`spec-renderer-2.md:27`) and the legacy app.
- **Small wording and display issues:**
  - The skip label «تخطّي (ستعمل…)» is ungrammatical (`onboarding/strings_ar.cpp:29`).
  - The onboarding search box has no placeholder.
  - `unavailable-1366x768.png` gives no next step.
  - The tracker imam combo text is left-aligned and has no arrow (`tracker/*`).
  - «قائمة الأئمة ٠» reads as a dot.
  - The shahadah theme's rose text is low-contrast.
- **The Windows wall has a «القائمة» pill** that covers the bottom-left corner ornament and frame. The goldens do not show it (`app/shell/floating_menu.cpp:126`).

### DOC items
- #1 (kiosk-lock hint, `messages_ar.cpp:179-180`): real. Settings has no lock row (`settings_model.cpp:219`). No screen shows it.
- #2 (USB, «تعذّر فحص التحديث»): real in source, no screen shows it. The PIN part is covered above.
- #3: moot. The real app sets only Allowed or Missing (`integration.cpp:223-226`), so `pairing-lan-firewall.png` shows a state the real app does not reach.
- #4: partly real (see above).
- #5: real, and blocking (finding 1).

### Opened
- Windows: all 8. Arabic shaping and diacritics are correct and match the goldens.
- Wall: 13 of 17 OK, apart from the notes above.
- Settings: 16 of 16. Onboarding: 6 of 6. Pairing: 9 of 9 OK. Library: 8 of 8.
- Slideshow: 7 of 10 OK, with heavy diacritics correct.
- Tracker: 6 of 6 OK. Help: 9 of 11.
- `tests/golden/**` holds no PNGs.

Not opened: wall `eid-1920`, `normal-1920`, `shahadah-1366`, `wiladah-1366`; slideshow `chrome-1920`, `text-1366`, `text-1920`; help `help-top`, `help-full-1366x768-top`.

### Could not judge
- `overlay-*.png` and `no-firewall-run.png` are 1024x768 crops of a window laid out at 1920x1080 (`acceptance.py:45`, `:790-803`). On Windows, the settings, library, help and tracker screens were seen only in part.
- There are no Windows captures of pairing, the gates or 1366x768.
- Both Windows wall shots show the clock-date warning on a correct date. The likely cause is the acceptance seed having no confirmed time store (`wall_state.cpp:9`, CorrectionUnconfirmed), but this is UNCERTAIN.
- I did not view the font-size floors on a real monitor.

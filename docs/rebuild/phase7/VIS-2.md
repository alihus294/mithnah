Verdict: ACCEPTED. No blocker. Everything below is judged by eye on the goldens, not measured.

Checked and OK:
- Focus is visible everywhere as a gold border.
- onboarding-confirm, onboarding-confirm-place, onboarding-confirm-manual and onboarding-region default to «نعم، احفظ» / «نعم، المسجد هنا». That is acceptable because the place was chosen at the wall.
- place-confirm-no.png (phone-sent) puts focus on «لا، رجوع», and the test names this "ruling 166". place-confirm-yes.png is the wall case.
- onboarding-skip-confirm defaults to «لا، متابعة الاختيار» (safe choice).
- settings-time-warning defaults to «لا، غير صحيحين».
- RTL, clipping and overlap are fine on all 28 images viewed.
- The line «قرب: النجف الأشرف، ١٫٨ كم» (onboarding-confirm-manual) is readable.
- The five prayer times are present on the confirm cards.

Should fix (polish, non-blocking):
1. Confirm cards (onboarding-confirm*, place-confirm-*): the prayer names and times are about 20–22px, and the names are dim grey. For elderly users on a wall display, raise the times to 28px or more and make the names brighter.
2. Raw values still show: «العرض ٢٥٫٣٦٤٧، الطول …» and «غرينتش +٣» on onboarding-region, the confirm cards, settings-location-default-warning and help-bottom. Also «الفجر الفلكي ١٨°» in settings-prayer and help-bottom. Fix: for a named place show only name and country; for a manual place show coordinates only on the manual card. Use «بتوقيت مكة»-style wording for the zone, or move the raw values to the advanced section.
3. onboarding-coords-error: the field text "99" and "44.3" is in Latin digits and a serif font, while the screen uses Arabic-Indic digits and the app font. Use one font and one digit style.
4. settings-time-warning: the lower half (question and step text) is in a serif fallback font, while the upper half uses the app font. It also shows "(Enter)", and only step 1 is visible with no scrollbar. Set the font explicitly, use «زر الإدخال» without the English name, and add a scroll cue. I could not tell from the golden whether the remaining steps exist.
5. onboarding-search-results and onboarding-search-empty: the text field and the selected row both have gold borders, so it is unclear which has focus. Use a thinner or dimmer border on the field once focus is in the list. «Najafgarh» appears in English in the list, so show an Arabic transliteration or a hint.
6. help-full-settings-open middle: «زر الإدخال (Enter) / زر المسافة (Space)» wraps to two lines inside the keycap with loose line spacing. English key names remain in parentheses (Esc, PgUp, PgDn). The phone number in help-bottom is in Latin digits, unlike the other numbers. Widen the keycap or shorten the label.
7. onboarding-region and onboarding-skip-confirm: large empty card areas. onboarding-region shows no prayer times.

Not checked:
- Other goldens: settings basics/advanced/gate and the 1366/1920 variants, pairing, library, the help-top/help-bottom files.
- The scrolled-off parts of the settings and help screens.
- Contrast ratios (measured numerically).
- The live app and the code's focus logic beyond confirm_overlay.cpp line 18 and the golden test.

ACCEPTED. All three returned items are fixed at 15e967d.

- `help-full-settings-open-1280x720-middle.png`: Enter and the space bar now each have their own cap, and nothing wraps. There is no label next to the space-bar cap, which is a cosmetic gap and not worth returning for.
- `settings-time-warning.png`: both fix steps are visible at 1280x720. The scrollbar is shown, and the gold mark is only on the focused «لا، غير صحيحين».
- `settings-advanced.png`: the gold mark is only on the focused first row. The selected tab is teal only.

Nothing else was checked.

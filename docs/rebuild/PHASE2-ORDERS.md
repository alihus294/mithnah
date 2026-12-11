# Phase 1 verdict + Phase 2 orders (director)

Verdict: Phase 1 accepted. Fix order F-A first, then 2A, 2B, 2C, F-B, F-D in parallel. No stack change.

## Rulings
1. No waqf transform ships. Remove waqf_transform, its pack flag and test_waqf.py (spikes/arabic evidence stays). 262/264 sites follow "١" = IndoPak carrier, a Quran-text question.
2. Validator auto-hides any deck containing (a) a digit immediately followed by an Arabic combining mark or (b) a digit immediately before U+06DD, reason `pending-quran-text-review`, every site listed in a review file (~17 decks expected).
3. Line box: one uniform line pitch per page = max(font extents, measured ink of any line on that page) + 0.05 em; public Qt API only (QRawFont/QGlyphRun). Phase 4 proves no ink outside line box over the whole corpus offscreen.
4. Other non-Arabic letters (U+0672, U+06D2, U+06BA, U+06D4, final ی): source untouched; folded for search only; listed per deck for review; confirm no missing glyphs in Scheherazade New.
5. Exceptions policy accepted.
6. Production exe must not use Qt private headers.
7. .gitattributes required now.
8. Cold start is an open risk: F-A measures; Phase 6 launcher paints an instant splash regardless.
9. Keep GeoNames; UI shows Arabic name if present else English; search matches both; merge Arabic names from old city + preset lists; trim only if packed city data > 1 MB.
10. QR `#p=` fragment allowed for the one-use 2-minute pairing token (page clears it after use). No token in path/query ever; device token never in any URL.
11. Connection-bound auth allowed: every message requires an authenticated connection; revocation closes that device's connections in the same event-loop turn.
12. Fix all 7 protocol issues now. time.sync never applies by itself: < 2 min ignored; larger shows proposed date/time on the wall and needs a key press at the wall; phone time earlier than build date rejected. 9th connection: evict oldest idle connection of the device holding the most; if none idle, refuse with a defined error code.
13. Each session uses its own attribution trailer; main session may push. Re-run failed commit security review before Phase 2 merges.

Owner questions (non-blocking): replace hidden sura text with a verified Uthmani source (licence check first); day-30 events in 29-day months shown on the 29th (religious reviewer).

## Orders
- F-A (builder) FIRST: .gitattributes (LF for content/, tests/golden/, remote/protocol/), ci.yml (wire 1B+1C checks, W2 linker OS/subsystem asserts, CI grep failing on private/ includes under app/ and core/, actions pinned by SHA), app/main.cpp top-level catch + no private headers, cmake/, CONVENTIONS.md, core/common/{civil_date.h,result.h,clock.h} + tests (CivilDate{y,m,d}, day-number conversions, UtcMs; injectable clock: UTC now, OS wall-clock fields, OS offset). Cold first paint: 5 runs each uncapped/capped, with/without Defender exclusion; uncapped cold <= 5 s gated. Fresh Windows clone reproduces pack SHA-256.
- 2A core/prayer (critical-builder): line-faithful adhan 4.4.3 port + fdlibm + -msse2 -mfpmath=sse; civil date + coords -> UTC ms; no TZ/OS calls; prayer_service = old calculator semantics + ruling-7 validity guard; qibla. Zero mismatches vs layer-1 (None+Nearest) and layer-2 fixtures; Tromso -> unavailable; green under 3 TZ and Windows CI. Non-zero mismatch -> director immediately.
- 2B core/time (critical-builder): RFC 8536 reader over content/tz/ incl. footer rule; wall->UTC (gap shift forward, overlap first); time_source per Phase 0 time model with injected clock; correction only via ruling-12 confirmed path. 76 zones zero diff; unit tests gap/overlap/dead CMOS/offset disagreement/correction; malformed TZif rejected under ASan.
- 2C core/hijri + core/events (critical-builder): gen-hijri.mjs fixtures (ICU islamic-umalqura + islamic-civil, ICU version recorded); Umm al-Qura table; ids jafari(UQ base)/umm-al-qura/islamic-civil, dropped ids mapped; precedence operator month correction > shipped month-start data > base; maghrib pivot takes maghrib instant as parameter; upcoming with real date arithmetic (40 days, limit 3, skip today, year wrap, day-30 rule constant); occasion + auto-content from content/data/. Zero diff; round-trip every day; fractional cases fixed.
- F-B (builder): rulings 1, 2, 4, 9. validate.py reports auto-hidden decks with sites; no matching deck visible; pack deterministic; glyph coverage script; packed city size reported.
- F-D (critical-builder): rulings 10-12 + reviewer's 7 issues in remote/protocol/ and tools/protocol/validate.mjs; new invalid examples for every accepted probe.
- Reviews: reviewer (F-A, F-B); critical-reviewer 1 (2A line-by-line vs adhan + refuter on any mismatch); critical-reviewer 2 (2B, 2C, F-D).

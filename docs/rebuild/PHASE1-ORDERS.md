# Phase 0 gate verdict + Phase 1 orders (director)

Verdict: Qt GO, no Electron fallback, no blocking fix round. 0a-2 runs alongside Phase 1 and gates Phase 4 text work.

## Decisions
1. Text pipeline: path A (Qt-native QTextLayout), not path B (own line breaking/bidi on vendored HarfBuzz = text engine forever; also breaks s51 and digit+waqf).
2. Fonts: Scheherazade New for dua/Quranic text; Noto Naskh Arabic for UI. Amiri out. Display/heading font decided in Phase 4 via same compare gate.
3. Remaining 11 items fixed in content pipeline: pack-time transform moves waqf marks following a digit to before the digit. Source decks unchanged; listed for religious review. Unproven until 0a-2. If it fails: custom Qt5Gui build against current HarfBuzz; path B last.
4. Engine: FreeType, hinting off, set explicitly. Line box from font extents, checked on held-out set.
5. W6 under contention not a gate. 250 ms applies to app alone under cap; under contention: no crash, minute rollover <= 2 s late, recovery when hog stops. Record adverse result in 0b-env-footprint.md.
6. Warm-up rule accepted + first paint within 5 s under cap is a separate criterion.
7. Tromso asr: core port reproduces adhan exactly; service layer adds validity guard (times in order, asr between dhuhr and maghrib) -> same friendly "not available at this latitude" state as polar guard.
8. Remote server rules (Phase 5): connections owned by server, referenced by id or QPointer, every handler returns early once closing; auth attempts rate-limited; token never in URL or command line; bounded write queues; pre-auth connections capped per IP; CSP connect-src self; gate: flood test 20 consecutive runs under ASan, suite also on Windows.
9. Phase 1 CI: W1 compares against Qt's published archive hashes. Remaining W3 gaps stay in disclosed residual risk.
10. Re-run the incomplete security review once on Phase 1 head.

## Phase 1 work orders (parallel, disjoint paths)
- 1A Skeleton+CI (builder): CMakeLists.txt, cmake/, core/ (lib stub + version unit), app/main.cpp (from hello-wall, FreeType flag), launcher/ (stub), tests/unit/, tools/env/Dockerfile, tools/pe-audit/ (moved from spikes/), packaging/nsis/mithnah.nsi, .github/workflows/ci.yml, docs/rebuild/CONVENTIONS.md; W6 contention result into docs/rebuild/phase0/0b-env-footprint.md. Linux: build, ctest, ASan+UBSan. Windows: build, ctest, installer, PE audit, W1 vs published hashes, footprint regression.
- 1B Content pipeline (builder): tools/content/{migrate,validate,pack,fold}.py, content/schema/deck.schema.json, content/decks/*.json, content/review/{yeh-review,digit-waqf-review,incomplete}.tsv, tests/content/. 542 files + 12 ziyarat + 6 taqibat by script; ھ/ہ->ه only; final ی to review list; review metadata; waqf transform as pack-time option, off. Checks: validate 560 decks; migrate idempotent; codepoint histogram diff only ھ ہ ه; pack/unpack byte-exact, deterministic SHA-256.
- 1C Data files (builder): tools/content/extract-legacy.mjs, content/data/{events,marjas,methods,regions,tasbih,auto-content,aliases,display-order,cities}.json, content/tz/, content/review/events-review.tsv, tests/data/. Mechanical extraction, event dates unchanged (review list). TZif from IANA tzdata. GeoNames: verify licence+size, record source+hash. Checks: deep-compare vs old exports (37 events, 13 marjas, 16 methods); Python TZif reader reproduces tests/golden/tz-offsets.json exactly.
- 1D Remote protocol (critical-builder): remote/protocol/{remote-protocol.schema.json,README.md,examples/{valid,invalid}/*.json}, tools/protocol/validate.mjs. Message catalogue, pairing/auth states, error codes, wall-only vs phone-allowed, decision 8 normative, mapping of every must-keep remote function. Check: validate.mjs passes valid, fails invalid, mapping has no empty row.
- 0a-2 Arabic confirmation (builder): spikes/arabic/transform.py, heldout_strings.json (40 new incl. long wrapped lines), compare.py + spike-arabic.yml updates. Path A + Scheherazade New on transformed strings, line box from font extents, held-out wrapped at wall width. Check: compare.py --require-native --font ScheherazadeNew --transform exits 0 (zero glyph diffs vs modern reference on all 447, no clipping on held-out, both platforms).
- Reviews: reviewer (1A,1B,1C); critical-reviewer (1D + vision review of 0a-2).

#!/usr/bin/env python3
"""Phase 0a Arabic gate: compares arabic-render outputs from Linux and Windows. Standard library only.

  python3 spikes/arabic/compare.py out/arabic/linux out/arabic/windows [--report-dir out/arabic/report] [--strict]

Each directory holds one sub-directory per render configuration (<dir>/<config>/glyphs.json + png/...).

Checks (thresholds are fixed here, before looking at the data):
  G0  integrity     font files == fonts/SHA256SUMS and == the tables Qt loaded (cmap+GSUB+GPOS digest); no fallback font; no .notdef glyph.
  G1  glyph+cluster Qt's per-item glyph ids, cluster starts and logical-cluster map == HarfBuzz (modern, pinned uharfbuzz) for the same
                    items (reference-modern.json); where those are equal, advances/offsets within 0.5 px.
  G1L method check  same comparison against HarfBuzz 1.7.4 = the version Qt 5.15.2 bundles. Must be exact: proves the Qt dump and the
                    reference recipe are the same pipeline, so a G1 difference is HarfBuzz-version drift and not a test artefact.
  G2  clipping      for every wrapped line, ink (gray <= 223) measured from the bands.gray.z pixels must lie inside the line box
                    ([0,wrap width] x [0,line height]); any overshoot of 1 px or more fails. Two kinds of run: "native" (box = QTextLine
                    height, i.e. the font's own ascent+descent: reported, with the headroom it would need) and "policy" (render run with
                    --policy line-box-policy.json, box = QTextLine height + the per-font room above/below: this is the gate).
  G3  pixels        Linux-FreeType vs Windows-FreeType natural.png (native runs): same size, ink bbox edges within 1 px, and at most 0.5% of the
                    union-ink pixels differ by more than 64/255.
  G4  engine proof  the Windows run with -platform windows:fontengine=freetype reports QFontEngine::Freetype, the Windows default run
                    reports a different engine (GDI or DirectWrite), Linux reports Freetype.
  G5  determinism   shaping (items, glyph ids, clusters) is identical in every configuration of every platform.
Two render paths are compared. Path A: Qt shapes (QTextLayout; Qt 5.15.2 bundles HarfBuzz 1.7.4). Path B: the app links HarfBuzz 15.0.0
itself, shapes Qt's items and draws with QGlyphRun. G1 is evaluated for both; the exit code gates path B (the production candidate); path A is
reported (and gates with --require-native).
Exit code 0 iff G0, G1L, G3, G4, G5 hold and at least one font passes G1 (all configurations) and G2 (all gating configurations) on path B;
--strict: every font; --require-native: path A as well.

Phase 0a-2 (path A is the decision; text is transformed at pack time):
  --transform     evaluates the runs that rendered transform.py(strings.json) (73 strings, 56 px, width 1600) and transform.py(heldout_strings.json)
                  (40 strings never used to build the transform or the line box, wall size, wrapped at 1920 px); --marks waqf|arabic picks the
                  transform.py mark set the renders used; references are reference-{modern,hb174}[-heldout]-transformed-{waqf,arabic}.json. Path A becomes the gated path, both sets and both platforms are required.
  --font KEY      restricts every check and the verdict to fonts whose key starts with KEY (e.g. ScheherazadeNew)
  Line boxes (meta.line_box of a run): native = QTextLine box (reported); extents = ascent/descent/lineGap/side from the font's own hhea, OS/2 and
  head tables; measured = extents united with the real glyph bounds of each wrapped line; policy = the old fitted numbers. --gate-box picks the one
  whose G2 gates (default policy, extents with --transform); the others are reported with the room they lack. Any ink outside the gating box
  by 1 px or more fails.
  --exempt-ring-digit: G1 exemption EXEMPT_RING_DIGIT (listed in the output, counted in the report); off by default: see the constant below.
  Checks that do not depend on the strings (G4) use every run found; G3/G5 are evaluated per path and per set.
"""
import argparse, glob, hashlib, json, os, random, re, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import read_gray, read_png_gray, sha256_file, tables_sha256

HERE = os.path.dirname(os.path.abspath(__file__))
INK_MAX = 223            # gray value <= 223 counts as ink (>= 12.5% coverage)
PIX_MATERIAL = 64        # |a-b| > 64/255 is a material pixel difference
PIX_MAX_FRAC = 0.005
BBOX_TOL = 1
POS_TOL = 0.5            # px at the 56 px test size: glyph advances / offsets (only compared where glyph ids are equal)

INK_TABLE = bytes(1 if v <= INK_MAX else 0 for v in range(256))

def ink_bbox(w, h, data, y0=0, y1=None):
    """(left, top, right, bottom) inclusive of the ink pixels in rows [y0,y1) or None."""
    y1 = h if y1 is None else y1
    top = bot = None
    left, right = w, -1
    for y in range(y0, y1):
        row = data[y * w:(y + 1) * w].translate(INK_TABLE)
        i = row.find(b'\x01')
        if i < 0:
            continue
        j = row.rfind(b'\x01')
        if top is None: top = y
        bot = y
        left = min(left, i); right = max(right, j)
    return None if top is None else (left, top, right, bot)

def load_configs(d):
    out = {}
    for g in sorted(glob.glob(os.path.join(d, '*', 'glyphs.json'))):
        out[os.path.basename(os.path.dirname(g))] = (os.path.dirname(g), json.load(open(g, encoding='utf8')))
    return out

def index_results(doc):
    return {(r['font'], r['id']): r for r in doc['results']}

def shape_sig(r):
    return [(it['start'], it['length'], it['script'], it['bidi_level'], tuple(it['glyphs']), tuple(it['log_clusters']), tuple(it['cluster_start']))
            for it in r['shape']['items']]

# ---------------------------------------------------------------- checks

def check_integrity(name, doc, fonts_dir, sums):
    fails = []
    for f in doc['fonts']:
        path = os.path.join(fonts_dir, f['file'])
        if f['file_sha256'] != sums.get(f['file']):
            fails.append((f['key'], '-', 'file sha256 %s != SHA256SUMS %s' % (f['file_sha256'][:12], str(sums.get(f['file']))[:12])))
        if f['engine'].get('tables_sha256') != tables_sha256(path):
            fails.append((f['key'], '-', 'font tables Qt loaded differ from the TTF (cmap+GSUB+GPOS digest)'))
        if f['missing_codepoints']:
            fails.append((f['key'], '-', 'cmap lacks ' + ' '.join(f['missing_codepoints'])))
    for r in doc['results']:
        for it in r['shape']['items']:
            if it['fallback_engine_used']:
                fails.append((r['font'], r['id'], 'fallback font used'))
            if 0 in it['glyphs']:
                fails.append((r['font'], r['id'], '.notdef glyph at item %d' % it['start']))
    return fails

def check_glyphs(doc, ref, texts=None, exempt=None, exempt_enabled=True, with_positions=False):
    """Returns (fails, max_adv_diff_px, max_off_diff_px, exempts).
    exempts: glyph/cluster differences in items whose text satisfies exempt(item_text) (see EXEMPT_RING_DIGIT): listed, not failed, only when exempt_enabled;
    otherwise they are failures tagged RING_CLASS_TAG."""
    R = index_results(ref)
    fails, exempts, madv, moff = [], [], 0.0, 0.0
    subpx = {f['key']: f['engine'].get('subpixel_positions', True) for f in doc['fonts']}
    for r in doc['results']:
        rr = R[(r['font'], r['id'])]
        q, h = r['shape']['items'], rr['items']
        if len(q) != len(h):
            fails.append((r['font'], r['id'], 'item count %d != %d' % (len(q), len(h)))); continue
        for a, b in zip(q, h):
            if (a['start'], a['length'], a['script'], a['bidi_level']) != (b['start'], b['length'], b['script'], b['bidi_level']):
                fails.append((r['font'], r['id'], 'item boundaries/script/level differ at %d' % a['start'])); continue
            why = []
            if a['glyphs'] != b['glyphs']: why.append('glyph ids')
            if a['cluster_start'] != b['cluster_start']: why.append('cluster starts')
            if a['log_clusters'] != b['log_clusters']: why.append('cluster map')
            if why:
                msg = '%s differ in item @%d len %d (%s, level %d): qt=%s ref=%s' % (
                    '+'.join(why), a['start'], a['length'], a['script'], a['bidi_level'], a['glyphs'][:10], b['glyphs'][:10])
                if exempt and texts and exempt(texts[r['id']][a['start']:a['start'] + a['length']]):
                    if exempt_enabled:
                        exempts.append((r['font'], r['id'], msg))
                    else:
                        fails.append((r['font'], r['id'], msg + RING_CLASS_TAG))
                else:
                    fails.append((r['font'], r['id'], msg))
            else:
                da = max([abs(x - y) for x, y in zip(a['advances'], b['advances'])] or [0])
                # Qt's y axis points down: its offsets_y is the negation of HarfBuzz's y_offset
                do = max([abs(x - y) for x, y in zip(a['offsets_x'], b['offsets_x'])] + [abs(x + y) for x, y in zip(a['offsets_y'], b['offsets_y'])] or [0])
                madv, moff = max(madv, da), max(moff, do)
                # engines without sub-pixel positioning (GDI with default hinting) round every advance to whole pixels by design
                # (QTextEngine::shapeTextWithHarfbuzzNG): positions are reported but not gated for them
                if (da > POS_TOL or do > POS_TOL) and subpx[r['font']]:
                    fails.append((r['font'], r['id'], 'glyph positions differ in item @%d: max advance diff %.2f px, offset diff %.2f px' % (a['start'], da, do)))
    return fails, madv, moff, exempts

def check_clipping(cdir, doc):
    """Ink outside the line box, measured from pixels. Returns (fails, stats per font)."""
    fails, stats = [], {}
    for r in doc['results']:
        w, h, data = read_gray(os.path.join(cdir, r['bands_gray']))
        for li, ln in enumerate(r['lines']):
            bb = ink_bbox(w, h, data, ln['band_y'], ln['band_y'] + ln['band_h'])
            if bb is None:
                continue
            l, t, rt, b = bb
            over = dict(top=max(0, ln['box_y'] - t), bottom=max(0, b - (ln['box_y'] + ln['box_h'] - 1)),
                        left=max(0, ln['box_x'] - l), right=max(0, rt - (ln['box_x'] + ln['box_w'] - 1)))
            s = stats.setdefault(r['font'], dict(top=0, bottom=0, left=0, right=0, lines=0, failing_lines=0))
            s['lines'] += 1
            for k, v in over.items(): s[k] = max(s[k], v)
            if any(over.values()):
                s['failing_lines'] += 1
                fails.append((r['font'], r['id'], 'line %d ink outside line box by %s px (box h=%d, ascent=%.0f, descent=%.0f)' % (
                    li, {k: v for k, v in over.items() if v}, ln['box_h'], ln['line_ascent'], ln['line_descent'])))
    return fails, stats

def diff_images(a, b):
    """-> dict(identical, size_ok, bbox_delta, union_ink, material, frac, mean_abs)"""
    (wa, ha, da), (wb, hb, db) = a, b
    if (wa, ha) != (wb, hb):
        return dict(size_ok=False, identical=False, size=((wa, ha), (wb, hb)))
    if da == db:
        return dict(size_ok=True, identical=True, bbox_delta=0, union_ink=0, material=0, frac=0.0, mean_abs=0.0)
    union = material = tot = 0
    for x, y in zip(da, db):
        if x != y:
            d = x - y if x > y else y - x
            tot += d
            if d > PIX_MATERIAL: material += 1
        if x <= INK_MAX or y <= INK_MAX: union += 1
    ba, bb = ink_bbox(wa, ha, da), ink_bbox(wb, hb, db)
    bd = 0 if ba == bb else (999 if (ba is None or bb is None) else max(abs(p - q) for p, q in zip(ba, bb)))
    return dict(size_ok=True, identical=False, bbox_delta=bd, union_ink=union, material=material,
                frac=material / union if union else 0.0, mean_abs=tot / max(1, union))

def check_pixels(dir_a, doc_a, dir_b, doc_b):
    fails, per_font = [], {}
    A, B = index_results(doc_a), index_results(doc_b)
    for key, ra in A.items():
        rb = B.get(key)
        if rb is None:
            fails.append((key[0], key[1], 'missing in second run')); continue
        d = diff_images(read_gray(os.path.join(dir_a, ra['natural_gray'])), read_gray(os.path.join(dir_b, rb['natural_gray'])))
        s = per_font.setdefault(key[0], dict(images=0, identical=0, max_frac=0.0, max_mean_abs=0.0, max_bbox_delta=0, size_differs=0))
        s['images'] += 1
        if not d['size_ok']:
            s['size_differs'] += 1
            fails.append((key[0], key[1], 'image size differs %s' % (d['size'],))); continue
        s['identical'] += d['identical']
        s['max_frac'] = max(s['max_frac'], d['frac']); s['max_mean_abs'] = max(s['max_mean_abs'], d['mean_abs'])
        s['max_bbox_delta'] = max(s['max_bbox_delta'], d['bbox_delta'])
        if d['bbox_delta'] > BBOX_TOL or d['frac'] > PIX_MAX_FRAC:
            fails.append((key[0], key[1], 'pixel diff: bbox delta %s px, %.3f%% material of %d ink px, mean abs %.2f' % (
                d['bbox_delta'], 100 * d['frac'], d['union_ink'], d['mean_abs'])))
    return fails, per_font

def png_spot_check(cdir, doc, n=3):
    """The PNGs people look at must equal the .gray.z data the checks use (stdlib PNG decode; a deterministic sample)."""
    rs = sorted(doc['results'], key=lambda r: (r['font'], r['id']))
    random.Random(5).shuffle(rs)
    bad = []
    for r in rs[:n]:
        for png, gz in ((r['natural_png'], r['natural_gray']), (r['bands_png'], r['bands_gray'])):
            if read_png_gray(os.path.join(cdir, png)) != read_gray(os.path.join(cdir, gz)):
                bad.append(png)
    return bad

# ---------------------------------------------------------------- self test

def selftest():
    from common import qt_cluster_map
    assert qt_cluster_map([0, 0, 2, 3], 4) == ([0, 0, 2, 3], [1, 0, 1, 1]), qt_cluster_map([0, 0, 2, 3], 4)
    w, h = 20, 30
    img = bytearray([255]) * (w * h)
    for y in range(10, 15):
        for x in range(5, 9): img[y * w + x] = 0
    assert ink_bbox(w, h, bytes(img)) == (5, 10, 8, 14)
    assert ink_bbox(w, h, bytes(img), 0, 10) is None
    other = bytearray(img)
    other[12 * w + 6] = 255
    d = diff_images((w, h, bytes(img)), (w, h, bytes(other)))
    assert not d['identical'] and d['material'] == 1 and d['bbox_delta'] == 0, d
    assert diff_images((w, h, bytes(img)), (w, h, bytes(img)))['identical']
    # G1 exemption: a glyph difference in an item holding a digit directly before U+06DD is listed, any other difference fails
    import transform as T
    mk = lambda gl: dict(start=0, length=2, script='Arabic', bidi_level=2, glyphs=gl, cluster_start=[1, 1], log_clusters=[0, 1], advances=[1.0, 1.0], offsets_x=[0, 0], offsets_y=[0, 0])
    doc = dict(fonts=[dict(key='F', engine={})], results=[dict(font='F', id='a', shape=dict(items=[mk([1, 2])])), dict(font='F', id='b', shape=dict(items=[mk([1, 2])]))])
    ref = dict(results=[dict(font='F', id='a', items=[mk([1, 3])]), dict(font='F', id='b', items=[mk([1, 3])])])
    texts = {'a': '\u0664\u06dd', 'b': '\u0664\u0645'}
    fl, _, _, ex = check_glyphs(doc, ref, texts, T.is_ring_adjacent_item, True)
    fl2, _, _, ex2 = check_glyphs(doc, ref, texts, T.is_ring_adjacent_item, False)
    assert not ex2 and [x[1] for x in fl2] == ['a', 'b'] and fl2[0][2].endswith(RING_CLASS_TAG)
    assert [x[1] for x in ex] == ['a'] and [x[1] for x in fl] == ['b'], (fl, ex)
    print('selftest ok')

# ---------------------------------------------------------------- main

FAMILY_NAME = {'qt-bundled-harfbuzz': 'A', 'app-harfbuzz': 'B'}
FAMILY_TITLE = {'A': 'path A: Qt shapes (QTextLayout, HarfBuzz 1.7.4 bundled in Qt 5.15.2)',
                'B': 'path B: app-owned HarfBuzz 15.0.0 shapes, QGlyphRun draws'}
# Which line box is the G2 gate. Default: the fitted "policy" box without --transform, the font-extents box (hhea/OS/2/head only) with --transform.
# --gate-box measured: extents united with the real glyph bounds of each wrapped line. Every other box is measured and reported with the room it lacks.
DEFAULT_GATE_BOX = {False: 'policy', True: 'extents'}
# G1 exemption EXEMPT_RING_DIGIT (off unless --exempt-ring-digit): a shaping item holding a digit directly followed by U+06DD. Observation: for such items
# HarfBuzz 15 returns other glyph ids / advances than HarfBuzz 1.7.4 (Qt) and moving marks away does not change that (2 sites in the legacy corpus, s51 and h32 here).
# Not root-caused; whether the source text is wrong and which output is right is for the director and the religious review.
EXEMPT_RING_DIGIT = 'digit directly before U+06DD (HarfBuzz 15 and 1.7.4 disagree; cause not analysed)'
RING_CLASS_TAG = ' [digit-before-U+06DD class]'

def load_strings(path):
    return {s['id']: s['text'] for s in json.load(open(path, encoding='utf8'))['strings']}

def box_kind(meta):
    return meta.get('line_box') or ('policy' if meta.get('policy') else 'native')

def filter_doc(doc, font_prefix):
    if not font_prefix:
        return doc
    keep = {f['key'] for f in doc['fonts'] if f['key'].startswith(font_prefix)}
    return dict(doc, fonts=[f for f in doc['fonts'] if f['key'] in keep], results=[r for r in doc['results'] if r['font'] in keep])

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dirs', nargs='*')
    ap.add_argument('--fonts', default=os.path.join(HERE, 'fonts'))
    ap.add_argument('--reference', default=os.path.join(HERE, 'reference-modern.json'))
    ap.add_argument('--reference-legacy', default=os.path.join(HERE, 'reference-hb174.json'))
    ap.add_argument('--report-dir', default=None)
    ap.add_argument('--strict', action='store_true', help='every font must pass G1 and G2 (default: at least one)')
    ap.add_argument('--require-native', action='store_true', help='path A (Qt-native shaping) must pass G1 too (default: reported only)')
    ap.add_argument('--font', default=None, help='restrict every check and the verdict to the fonts whose key starts with this (e.g. ScheherazadeNew)')
    ap.add_argument('--transform', action='store_true', help='evaluate the runs that rendered transform.py(strings.json) and transform.py(heldout_strings.json) '
                    '(default: the runs of the untransformed strings.json); path A is then the gated path and the held-out set is required')
    ap.add_argument('--marks', choices=['waqf', 'arabic'], default='waqf', help='with --transform: which transform.py mark set the renders used (waqf = U+06D6..U+06DC, the canonical rule; arabic = the proposed amendment)')
    ap.add_argument('--gate-box', choices=['policy', 'extents', 'measured'], default=None,
                    help='line box whose G2 result gates (default: policy; extents with --transform). measured = font extents united with the measured glyph bounds of each line')
    ap.add_argument('--exempt-ring-digit', action='store_true', help='list, do not fail, G1 differences of items with a digit directly before U+06DD (EXEMPT_RING_DIGIT)')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        selftest(); return 0
    a.gate_box = a.gate_box or DEFAULT_GATE_BOX[a.transform]
    if len(a.dirs) != 2:
        ap.error('need LINUX_DIR WINDOWS_DIR')
    import transform as T
    linux, windows = load_configs(a.dirs[0]), load_configs(a.dirs[1])
    if not linux or not windows:
        print('no glyphs.json found under', a.dirs); return 2
    sums = {}
    for line in open(os.path.join(a.fonts, 'SHA256SUMS'), encoding='utf8'):
        if line.strip():
            h, n = line.split(None, 1); sums[n.strip().lstrip('*')] = h

    # what was supposed to be rendered: (set -> strings file, text map, sha256 of the exact bytes the renderer read)
    main_file, held_file = os.path.join(HERE, 'strings.json'), os.path.join(HERE, 'heldout_strings.json')
    expect = {}
    tdir = None
    if a.transform:
        import tempfile
        tdir = tempfile.mkdtemp(prefix='arabic-transformed-')
        for st, f in (('main', main_file), ('heldout', held_file)):
            b = T.transformed_strings_bytes(f, a.marks)
            tp = os.path.join(tdir, os.path.basename(f))
            open(tp, 'wb').write(b)
            expect[st] = dict(path=tp, sha=hashlib.sha256(b).hexdigest(), texts=load_strings(tp))
    else:
        expect['main'] = dict(path=main_file, sha=sha256_file(main_file), texts=load_strings(main_file))
    refname = lambda eng, st: os.path.join(HERE, 'reference-%s%s%s.json' % (eng, '' if st == 'main' else '-' + st, '-transformed-' + a.marks if a.transform else ''))
    if not a.transform:
        refs = {'main': (a.reference, a.reference_legacy)}
    else:
        refs = {st: (refname('modern', st), refname('hb174', st)) for st in expect}
    ref_docs = {}
    for st, (pm, pl) in refs.items():
        ref_docs[st] = (json.load(open(pm, encoding='utf8')), json.load(open(pl, encoding='utf8')))
        for r in ref_docs[st]:
            assert r['meta']['strings_sha256'] == expect[st]['sha'], 'reference %s was built from different strings (set %s): regenerate it' % (r['meta'].get('engine'), st)
            for k, v in r['meta']['fonts_sha256'].items():
                assert any(v == x for x in sums.values()), 'reference font hash unknown: ' + k
    ref_m0 = json.load(open(a.reference, encoding='utf8'))    # references of the untransformed main set: for the "formerly failing" table

    allcfg, configs, skipped = [], [], []
    for pl, cs in (('linux', linux), ('windows', windows)):
        for n, (d, doc) in cs.items():
            m = doc['meta']
            c = dict(name=pl + '/' + n, dir=d, doc=doc, platform=pl, box=box_kind(m), set=m.get('set', 'main'), sha=m.get('strings_sha256', ''),
                     fam=FAMILY_NAME.get(m.get('shaper', 'qt-bundled-harfbuzz'), '?'))
            c['policy'] = c['box'] == a.gate_box
            allcfg.append(c)
            # runs made before arabic-render recorded strings_sha256 (no field) are the untransformed main set
            legacy = not c['sha'] and not a.transform and c['set'] == 'main'
            if c['set'] in expect and (legacy or c['sha'] == expect[c['set']]['sha']):
                configs.append(c)
            else:
                skipped.append(c)
    if not configs:
        print('no render configuration matches the expected strings (%s): nothing to check' % ', '.join('%s %s' % (k, v['sha'][:12]) for k, v in expect.items())); return 2
    for c in configs:
        c['doc'] = filter_doc(c['doc'], a.font)
    fonts = [f['key'] for f in configs[0]['doc']['fonts']]
    if not fonts:
        print('no font matches --font', a.font); return 2
    fams = sorted({c['fam'] for c in configs})
    report = dict(configs={}, thresholds=dict(ink_max=INK_MAX, pixel_material=PIX_MATERIAL, pixel_max_fraction=PIX_MAX_FRAC, bbox_tol=BBOX_TOL, position_tol_px=POS_TOL),
                  options=dict(font=a.font, transform=a.transform, require_native=a.require_native, strict=a.strict))
    lines = []
    def out(s=''):
        lines.append(s); print(s)

    out('== options: marks = %s, gate box = %s, ring-digit exemption %s, require-native %s, font %s' % (a.marks if a.transform else '-', a.gate_box, 'ON' if a.exempt_ring_digit else 'off', a.require_native, a.font or 'all'))
    out('== inputs: %s; fonts: %s; strings: %s' % ('TRANSFORMED strings (transform.py --marks %s)' % a.marks if a.transform else 'untransformed strings.json', ', '.join(fonts),
        ', '.join('%s=%s (%d)' % (k, v['sha'][:12], len(v['texts'])) for k, v in expect.items())))
    out('   %d configurations evaluated, %d ignored (other strings or set): %s' % (len(configs), len(skipped), ', '.join(c['name'] for c in skipped) or '-'))
    g0 = True
    g1l = True
    ok_font = {fam: {f: True for f in fonts} for fam in 'AB'}     # G1 on every config + G2 on every gating config
    n_gate = {}
    exempt_all = []
    out('== per configuration')
    for c in configs:
        doc, d, m = c['doc'], c['dir'], c['doc']['meta']
        ex = expect[c['set']]
        ref_m, ref_l = ref_docs[c['set']]
        eng = sorted({f['engine']['type'] for f in doc['fonts']})
        out('%s [%s, set %s, line box %s]: Qt %s, platform=%s, hinting=%s, engine=%s, %d fonts x %d strings, %dpx wrap %d%s' % (
            c['name'], c['fam'], c['set'], c['box'], m['qt_version'], m['platform'], m['hinting'], '/'.join(eng), len(doc['fonts']), len(doc['results']) // len(doc['fonts']),
            m['pixel_size'], m['wrap_width'], ', policy=' + m['policy'] if c['policy'] else ''))
        out('    cmd: ' + m['command_line'])
        rec = report['configs'][c['name']] = dict(family=c['fam'], set=c['set'], line_box=c['box'], policy=m.get('policy') or None, engines=eng)
        f0 = check_integrity(c['name'], doc, a.fonts, sums)
        f1, madv, moff, e1 = check_glyphs(doc, ref_m, ex['texts'], T.is_ring_adjacent_item, a.exempt_ring_digit)
        bad_png = png_spot_check(d, doc)
        f2, st2 = check_clipping(d, doc)
        g0 &= not f0 and not bad_png
        out('  G0 integrity: %s%s' % ('PASS' if not f0 and not bad_png else 'FAIL', '' if not (f0 or bad_png) else '  ' + '; '.join('%s/%s: %s' % x for x in f0[:5]) + (' PNG!=gray.z: %s' % bad_png if bad_png else '')))
        by1 = {}
        for fl in f1: by1.setdefault(fl[0], []).append(fl)
        n_items = {f: sum(len(r['shape']['items']) for r in doc['results'] if r['font'] == f) for f in fonts}
        out('  G1 vs HarfBuzz %s: %s   (max |advance| diff %.3f px, offset diff %.3f px)' % (ref_m['meta']['harfbuzz'], ', '.join(
            '%s %s' % (f, 'PASS' if f not in by1 else 'FAIL(%d items)' % len(by1[f])) + ' [%d items]' % n_items[f] for f in fonts), madv, moff))
        if e1:
            out('    exempt (%s): %s' % (EXEMPT_RING_DIGIT, ', '.join('%s/%s' % (x[0], x[1]) for x in e1)))
            exempt_all += [(c['name'],) + x for x in e1]
        for x in f1[:6]: out('    ! %s/%s %s' % x)
        rec.update(G0=len(f0), png_mismatch=bad_png, G1=len(f1), G1_failures=[dict(font=x[0], id=x[1], why=x[2]) for x in f1], G1_exempt=[dict(font=x[0], id=x[1], why=x[2]) for x in e1],
                   G0_failures=[dict(font=x[0], id=x[1], why=x[2]) for x in f0], max_adv_diff_px=madv, max_offset_diff_px=moff, items=n_items)
        if c['fam'] == 'A':
            f1l, madv_l, moff_l, e1l = check_glyphs(doc, ref_l, ex['texts'])
            g1l &= not f1l
            out('  G1L vs HarfBuzz 1.7.4 (the version bundled in Qt): %s   (max |advance| diff %.3f px, offset diff %.3f px)' % ('PASS' if not f1l else 'FAIL(%d)' % len(f1l), madv_l, moff_l))
            rec.update(G1L=len(f1l), G1L_failures=[dict(font=x[0], id=x[1], why=x[2]) for x in f1l])
        by2 = {}
        for fl in f2: by2.setdefault(fl[0], []).append(fl)
        out('  G2 clipping, %s line box: %s' % (c['box'].upper() if c['policy'] else c['box'], ', '.join('%s %s' % (f, 'PASS (%d lines)' % st2[f]['lines'] if f not in by2 else (
            'FAIL(%d/%d lines)' % (st2[f]['failing_lines'], st2[f]['lines'])) + ('' if c['policy'] else ' needs +%d px above, +%d below, +%d left, +%d right (%.2f / %.2f em)' % (
                st2[f]['top'], st2[f]['bottom'], st2[f]['left'], st2[f]['right'], st2[f]['top'] / m['pixel_size'], st2[f]['bottom'] / m['pixel_size']))) for f in fonts)))
        rec.update(G2=len(f2), G2_failures=[dict(font=x[0], id=x[1], why=x[2]) for x in f2], clipping=st2, gating_box=c['policy'])
        for f in fonts:
            if f in by1 or (c['policy'] and f in by2): ok_font[c['fam']][f] = False
        if c['policy']:
            n_gate[(c['fam'], c['set'], c['platform'])] = n_gate.get((c['fam'], c['set'], c['platform']), 0) + 1

    out('== G5 shaping identical across configurations of the same path and set')
    g5 = True
    for fam in fams:
        for st in expect:
            cs = [c for c in configs if c['fam'] == fam and c['set'] == st]
            if len(cs) < 2: continue
            BR = index_results(cs[0]['doc'])
            for c in cs[1:]:
                diffs = [k for k, r in index_results(c['doc']).items() if shape_sig(r) != shape_sig(BR[k])]
                out('  [%s/%s] %s vs %s: %s' % (fam, st, c['name'], cs[0]['name'], 'PASS' if not diffs else 'FAIL %d (font,string) pairs, e.g. %s' % (len(diffs), diffs[:3])))
                g5 &= not diffs

    out('== G4 font engine proof (QFontEngine::type() of the engine that shaped/drew the text, native runs; strings do not matter, so all runs are used)')
    native = [c for c in allcfg if c['box'] == 'native']
    for c in native:
        c['types'] = sorted({f['engine']['type'] for f in c['doc']['fonts']})
    for c in native:
        out('  %-36s [%s] %-12s QT_QPA_PLATFORM=%s platform=%s hinting=%s%s' % (c['name'], c['fam'], '/'.join(c['types']), c['doc']['meta']['env_QT_QPA_PLATFORM'] or '-', c['doc']['meta']['platform'], c['doc']['meta']['hinting'], '' if c in configs else '  (not evaluated: other strings)'))
    g4 = True
    for fam in fams:
        wft = [c['name'] for c in native if c['fam'] == fam and c['platform'] == 'windows' and c['types'] == ['Freetype']]
        wot = [c['name'] for c in native if c['fam'] == fam and c['platform'] == 'windows' and c['types'] != ['Freetype']]
        lft = [c['name'] for c in native if c['fam'] == fam and c['platform'] == 'linux' and c['types'] == ['Freetype']]
        okf = bool(wft and wot and lft)
        g4 &= okf
        out('  G4 [%s]: %s (windows FreeType: %s; windows other engine: %s; linux FreeType: %s)' % (fam, 'PASS' if okf else 'FAIL', wft, wot, lft))
        # the command line must really contain the option that selected the engine
        for c in native:
            if c['fam'] == fam and c['platform'] == 'windows':
                has = 'fontengine=freetype' in c['doc']['meta']['command_line']
                if has != (c['types'] == ['Freetype']):
                    out('  ! %s: command line %s fontengine=freetype but engine is %s' % (c['name'], 'has' if has else 'lacks', c['types'])); g4 = False

    out('== G3 pixels: Linux FreeType vs Windows FreeType (natural.png, native line box, hinting none)')
    g3 = True
    pix = report['pixel_stats'] = {}
    for fam in fams:
        for st in expect:
            nat = [c for c in configs if c['box'] == 'native' and c['fam'] == fam and c['set'] == st]
            lin = [c for c in nat if c['platform'] == 'linux' and c['doc']['meta']['hinting'] == 'none' and sorted({f['engine']['type'] for f in c['doc']['fonts']}) == ['Freetype']]
            win = [c for c in nat if c['platform'] == 'windows' and c['doc']['meta']['hinting'] == 'none' and sorted({f['engine']['type'] for f in c['doc']['fonts']}) == ['Freetype']]
            if not (lin and win):
                out('  [%s/%s] no Linux/Windows FreeType pair of native runs' % (fam, st)); g3 = False; continue
            f3, per_font = check_pixels(lin[0]['dir'], lin[0]['doc'], win[0]['dir'], win[0]['doc'])
            g3 &= not f3
            pix['%s/%s' % (fam, st)] = per_font
            out('  [%s/%s] %s vs %s: %s' % (fam, st, lin[0]['name'], win[0]['name'], 'PASS' if not f3 else 'FAIL (%d images)' % len(f3)))
            for f, stt in per_font.items(): out('      %-26s %d images, %d bit-identical, max material-pixel fraction %.4f%%, max mean|diff| %.3f, max bbox delta %d px' % (
                f, stt['images'], stt['identical'], 100 * stt['max_frac'], stt['max_mean_abs'], stt['max_bbox_delta']))
            for x in f3[:6]: out('      ! %s/%s %s' % x)
            report.setdefault('G3_failures', {})['%s/%s' % (fam, st)] = [dict(font=x[0], id=x[1], why=x[2]) for x in f3]
            if st == 'main' and not a.transform:
                wf = win[0]
                for oc in [c for c in configs if c['box'] == 'native' and c['fam'] == fam and c['platform'] == 'windows' and sorted({f['engine']['type'] for f in c['doc']['fonts']}) != ['Freetype']]:
                    _, pf = check_pixels(wf['dir'], wf['doc'], oc['dir'], oc['doc'])
                    for f, stt in pf.items(): out('      (info) %s vs FreeType, %-24s %d images, %d identical, %d with a different image size (other line metrics), over the %d same-size ones: max material fraction %.3f%%, max mean|diff| %.3f, max bbox delta %d px' % (
                        oc['name'], f, stt['images'], stt['identical'], stt['size_differs'], stt['images'] - stt['size_differs'], 100 * stt['max_frac'], stt['max_mean_abs'], stt['max_bbox_delta']))

    formerly = []
    if a.transform:
        out('== the items that failed G1 on path A before the transform (untransformed strings.json, same fonts) and what they do now')
        orig = [c for c in skipped if c['set'] == 'main' and c['fam'] == 'A' and c['sha'] == sha256_file(main_file) and c['box'] == 'native']
        if not orig:
            out('  (no untransformed path A run among the inputs: table not available)')
        else:
            oc = orig[0]
            fo, _, _, _ = check_glyphs(filter_doc(oc['doc'], a.font), ref_m0, load_strings(main_file))
            formerly = sorted({(x[0], x[1]) for x in fo})
            now = {}
            for c in configs:
                if c['set'] == 'main' and c['fam'] == 'A':
                    f1, _, _, e1 = check_glyphs(c['doc'], ref_docs['main'][0], expect['main']['texts'], T.is_ring_adjacent_item, a.exempt_ring_digit)
                    for x in f1: now[(x[0], x[1])] = 'FAIL'
                    for x in e1: now.setdefault((x[0], x[1]), 'EXEMPT')
            for f, i in formerly:
                st = now.get((f, i), 'PASS')
                out('  %-26s %s  before: FAIL (%s)  after: %s   source text had %d digit+mark runs moved' % (f, i, oc['name'], st, len(T.moves(load_strings(main_file)[i], T.MARK_SETS[a.marks]))))
            out('  %d formerly failing (font,item) pairs from %s' % (len(formerly), oc['name']))
        report['formerly_failing'] = [dict(font=f, id=i) for f, i in formerly]

    out('== verdict per font (G1 on every configuration + G2 on every gating configuration of that path)')
    for fam in fams:
        out('  %s' % FAMILY_TITLE[fam])
        for f in fonts: out('    %-26s %s' % (f, 'PASS' if ok_font[fam][f] else 'FAIL'))
    passing = {fam: [f for f in fonts if ok_font[fam][f]] for fam in fams}
    need = lambda fam: (len(passing[fam]) == len(fonts)) if a.strict else bool(passing[fam])
    # coverage: every present path needs a gating line box on every platform for every expected set
    cover = {}
    for fam in fams:
        cover[fam] = all(n_gate.get((fam, st, pl), 0) >= 1 for st in expect if any(c['fam'] == fam and c['set'] == st for c in configs) for pl in ('linux', 'windows'))
        cover[fam] &= all(any(c['fam'] == fam and c['set'] == st for c in configs) for st in expect) if a.transform else True
    path_ok = {fam: need(fam) and cover[fam] for fam in fams}
    gate = set()
    if 'B' in fams and not a.transform: gate.add('B')
    if 'A' in fams and (a.require_native or a.transform): gate.add('A')
    ok = g0 and g1l and g3 and g4 and g5 and bool(gate) and all(path_ok[f] for f in gate)
    report['gates'] = dict(G0=g0, G1L=g1l, G3=g3, G4=g4, G5=g5, fonts_passing=passing, path_ok=path_ok, gated_paths=sorted(gate), coverage=cover, require_native=a.require_native, strict=a.strict, transform=a.transform,
                           exempt=[dict(config=x[0], font=x[1], id=x[2], why=x[3]) for x in exempt_all])
    out('== G1 exemptions used: %d  (%s; %s)' % (len(exempt_all), EXEMPT_RING_DIGIT, 'enabled' if a.exempt_ring_digit else 'not enabled: such items count as failures'))
    for x in sorted({(x[1], x[2]) for x in exempt_all}): out('     %s/%s' % x)
    out('== RESULT: %s   (G0 %s, G1L %s, G3 %s, G4 %s, G5 %s; %s)' % (
        'PASS' if ok else 'FAIL', *('ok' if x else 'FAIL' for x in (g0, g1l, g3, g4, g5)),
        '; '.join('path %s %s with %d/%d fonts passing G1+G2, coverage %s%s' % (fam, 'PASS' if path_ok[fam] else 'FAIL', len(passing[fam]), len(fonts), 'ok' if cover[fam] else 'INCOMPLETE',
                                                                                  '' if fam in gate else ', reported only') for fam in fams) or 'no path'))
    vision = vision_list(configs, a, formerly, expect)
    for v in vision['summary']: out(v)
    rd = a.report_dir or os.path.join(os.path.dirname(os.path.abspath(a.dirs[0])), 'report')
    os.makedirs(rd, exist_ok=True)
    report['result'] = 'PASS' if ok else 'FAIL'
    json.dump(report, open(os.path.join(rd, 'compare-report%s.json' % ('-transform' if a.transform else ''), ), 'w', encoding='utf8'), indent=1, ensure_ascii=False)
    open(os.path.join(rd, 'compare-report%s.txt' % ('-transform' if a.transform else '')), 'w', encoding='utf8').write('\n'.join(lines) + '\n')
    if vision['files']:
        open(os.path.join(rd, 'vision-review.txt'), 'w', encoding='utf8').write('\n'.join(vision['files']) + '\n')
    return 0 if ok else 1

def vision_list(configs, a, formerly, expect):
    """PNG paths for the human/vision review: the formerly failing items and every held-out string, per platform (path A, gating line box)."""
    files, summary = [], []
    if not a.transform:
        return dict(files=files, summary=summary)
    for pl in ('linux', 'windows'):
        for st in ('main', 'heldout'):
            cs = [c for c in configs if c['platform'] == pl and c['set'] == st and c['fam'] == 'A']
            cs = [c for c in cs if c['box'] == a.gate_box] or cs
            if not cs: continue
            c = cs[0]
            keys = [(f['key']) for f in c['doc']['fonts']]
            ids = [r['id'] for r in c['doc']['results'] if r['font'] == keys[0]]
            if st == 'main':
                ids = sorted({i for f, i in formerly})
            for k in keys:
                for i in ids:
                    files.append(os.path.join(c['dir'], 'png', k, i + '.png'))
                    files.append(os.path.join(c['dir'], 'png', k, i + '.bands.png'))
                if st == 'heldout':
                    files += [os.path.join(c['dir'], sh) for sh in next(f for f in c['doc']['fonts'] if f['key'] == k)['sheets']]
            summary.append('vision review [%s %s]: %s/png/<font>/<id>.png (+ .bands.png) for %s%s' % (
                pl, st, c['dir'], ('the %d formerly failing ids: ' % len(ids) + ' '.join(ids)) if st == 'main' else 'all %d held-out strings %s..%s' % (len(ids), ids[0], ids[-1]),
                '' if st == 'main' else '; sheets: %s/sheets/<font>-NN.png' % c['dir']))
    return dict(files=files, summary=summary)

if __name__ == '__main__':
    sys.exit(main())

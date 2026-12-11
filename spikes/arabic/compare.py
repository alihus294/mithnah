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
Exit code 0 iff G0, G1L, G3, G4, G5 hold and at least one font passes G1 (all configurations) and G2 (all policy configurations); --strict: every font.
"""
import argparse, glob, json, os, random, re, sys, zlib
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

def check_glyphs(doc, ref, with_positions=False):
    """Returns (fails, max_adv_diff_px, max_off_diff_px)."""
    R = index_results(ref)
    fails, madv, moff = [], 0.0, 0.0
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
                fails.append((r['font'], r['id'], '%s differ in item @%d len %d (%s, level %d): qt=%s ref=%s' % (
                    '+'.join(why), a['start'], a['length'], a['script'], a['bidi_level'], a['glyphs'][:10], b['glyphs'][:10])))
            else:
                da = max([abs(x - y) for x, y in zip(a['advances'], b['advances'])] or [0])
                # Qt's y axis points down: its offsets_y is the negation of HarfBuzz's y_offset
                do = max([abs(x - y) for x, y in zip(a['offsets_x'], b['offsets_x'])] + [abs(x + y) for x, y in zip(a['offsets_y'], b['offsets_y'])] or [0])
                madv, moff = max(madv, da), max(moff, do)
                if da > POS_TOL or do > POS_TOL:
                    fails.append((r['font'], r['id'], 'glyph positions differ in item @%d: max advance diff %.2f px, offset diff %.2f px' % (a['start'], da, do)))
    return fails, madv, moff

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
        s = per_font.setdefault(key[0], dict(images=0, identical=0, max_frac=0.0, max_mean_abs=0.0, max_bbox_delta=0))
        s['images'] += 1
        if not d['size_ok']:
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
    print('selftest ok')

# ---------------------------------------------------------------- main

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dirs', nargs='*')
    ap.add_argument('--fonts', default=os.path.join(HERE, 'fonts'))
    ap.add_argument('--reference', default=os.path.join(HERE, 'reference-modern.json'))
    ap.add_argument('--reference-legacy', default=os.path.join(HERE, 'reference-hb174.json'))
    ap.add_argument('--report-dir', default=None)
    ap.add_argument('--strict', action='store_true', help='every font must pass G1 and G2 (default: at least one)')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        selftest(); return 0
    if len(a.dirs) != 2:
        ap.error('need LINUX_DIR WINDOWS_DIR')
    linux, windows = load_configs(a.dirs[0]), load_configs(a.dirs[1])
    if not linux or not windows:
        print('no glyphs.json found under', a.dirs); return 2
    ref_m, ref_l = json.load(open(a.reference, encoding='utf8')), json.load(open(a.reference_legacy, encoding='utf8'))
    sums = {}
    for line in open(os.path.join(a.fonts, 'SHA256SUMS'), encoding='utf8'):
        if line.strip():
            h, n = line.split(None, 1); sums[n.strip().lstrip('*')] = h
    strings_sha = sha256_file(os.path.join(HERE, 'strings.json'))
    for r in (ref_m, ref_l):
        assert r['meta']['strings_sha256'] == strings_sha, 'reference was built from different strings.json: regenerate it'
        for k, v in r['meta']['fonts_sha256'].items():
            assert any(v == s for s in sums.values()), 'reference font hash unknown: ' + k
    configs = [('linux/' + n, d, doc) for n, (d, doc) in linux.items()] + [('windows/' + n, d, doc) for n, (d, doc) in windows.items()]
    fonts = [f['key'] for f in configs[0][2]['fonts']]
    report = dict(configs={}, gates={}, thresholds=dict(ink_max=INK_MAX, pixel_material=PIX_MATERIAL, pixel_max_fraction=PIX_MAX_FRAC, bbox_tol=BBOX_TOL))
    lines = []
    def out(s=''):
        lines.append(s); print(s)

    font_ok = {f: True for f in fonts}
    g0 = g1l = g5 = True
    n_policy = 0
    out('== per configuration')
    for name, d, doc in configs:
        m = doc['meta']
        eng = sorted({f['engine']['type'] for f in doc['fonts']})
        out('%s: Qt %s, platform=%s, hinting=%s, engine=%s, %d fonts x %d strings, cmd: %s' % (
            name, m['qt_version'], m['platform'], m['hinting'], '/'.join(eng), len(doc['fonts']), len(doc['results']) // len(doc['fonts']), m['command_line'].split(' ', 1)[1] if ' ' in m['command_line'] else ''))
        c = report['configs'][name] = {}
        f0 = check_integrity(name, doc, a.fonts, sums)
        f1, madv, moff = check_glyphs(doc, ref_m)
        f1l, madv_l, moff_l = check_glyphs(doc, ref_l)
        f2, st2 = check_clipping(d, doc)
        bad_png = png_spot_check(d, doc)
        is_policy = bool(m.get('policy'))
        c.update(policy=m.get('policy') or None, G0=len(f0), G1=len(f1), G1L=len(f1l), G2=len(f2), png_mismatch=bad_png, max_adv_diff_px_vs_modern=madv, max_offset_diff_px_vs_modern=moff,
                 max_adv_diff_px_vs_hb174=madv_l, max_offset_diff_px_vs_hb174=moff_l, clipping=st2)
        g0 &= not f0 and not bad_png
        g1l &= not f1l
        out('  G0 integrity: %s%s' % ('PASS' if not f0 and not bad_png else 'FAIL', '' if not (f0 or bad_png) else '  ' + '; '.join('%s/%s: %s' % x for x in f0[:5]) + (' PNG!=gray.z: %s' % bad_png if bad_png else '')))
        by_font = {}
        for fl in f1: by_font.setdefault(fl[0], []).append(fl)
        out('  G1 vs HarfBuzz %s: %s' % (ref_m['meta']['harfbuzz'], ', '.join('%s %s' % (f, 'PASS' if f not in by_font else 'FAIL(%d items)' % len(by_font[f])) for f in fonts)))
        out('  G1L vs HarfBuzz 1.7.4 (Qt-bundled): %s   (max |advance| diff %.3f px, offset %.3f px vs 1.7.4; %.3f / %.3f vs modern)' % (
            'PASS' if not f1l else 'FAIL(%d)' % len(f1l), madv_l, moff_l, madv, moff))
        by2 = {}
        for fl in f2: by2.setdefault(fl[0], []).append(fl)
        out('  G2 clipping, %s line box%s: %s' % ('POLICY' if is_policy else 'native', ' (%s)' % m['policy'] if is_policy else '', ', '.join('%s %s' % (f, 'PASS' if f not in by2 else (
            'FAIL(%d/%d lines)' % (st2[f]['failing_lines'], st2[f]['lines'])) + ('' if is_policy else ' needs +%d px above, +%d below (%.2f / %.2f em)' % (
                st2[f]['top'], st2[f]['bottom'], st2[f]['top'] / m['pixel_size'], st2[f]['bottom'] / m['pixel_size']))) for f in fonts)))
        for f in fonts:
            if f in by_font or (is_policy and f in by2): font_ok[f] = False
        if is_policy: n_policy += 1
        c['G1_failures'] = [dict(font=x[0], id=x[1], why=x[2]) for x in f1]
        c['G1L_failures'] = [dict(font=x[0], id=x[1], why=x[2]) for x in f1l]
        c['G2_failures'] = [dict(font=x[0], id=x[1], why=x[2]) for x in f2]
        c['G0_failures'] = [dict(font=x[0], id=x[1], why=x[2]) for x in f0]

    out('== G5 shaping identical across configurations')
    base_name, _, base = configs[0]
    BR = index_results(base)
    for name, _, doc in configs[1:]:
        diffs = [k for k, r in index_results(doc).items() if shape_sig(r) != shape_sig(BR[k])]
        out('  %s vs %s: %s' % (name, base_name, 'PASS' if not diffs else 'FAIL %d (font,string) pairs, e.g. %s' % (len(diffs), diffs[:3])))
        g5 &= not diffs

    out('== G4 font engine proof (QFontEngine::type() of the engine that shaped and drew the text)')
    types = {n: sorted({f['engine']['type'] for f in doc['fonts']}) for n, _, doc in configs if not doc['meta'].get('policy')}
    for n, _, doc in configs:
        if n in types: out('  %-34s %-12s QT_QPA_PLATFORM=%s platform=%s hinting=%s' % (n, '/'.join(types[n]), doc['meta']['env_QT_QPA_PLATFORM'] or '-', doc['meta']['platform'], doc['meta']['hinting']))
    win_ft = [n for n in types if n.startswith('windows/') and types[n] == ['Freetype']]
    win_other = [n for n in types if n.startswith('windows/') and types[n] != ['Freetype']]
    lin_ft = [n for n in types if n.startswith('linux/') and types[n] == ['Freetype']]
    g4 = bool(win_ft and win_other and lin_ft)
    out('  G4: %s (windows freetype runs: %s; windows runs on another engine: %s; linux freetype: %s)' % ('PASS' if g4 else 'FAIL', win_ft, win_other, lin_ft))

    out('== G3 pixels: Linux FreeType vs Windows FreeType (natural.png, hinting none)')
    g3 = False
    pix = {}
    if lin_ft and win_ft:
        la = [c for c in configs if c[0] == lin_ft[0]][0]
        for wname in win_ft:
            wc = [c for c in configs if c[0] == wname][0]
            f3, per_font = check_pixels(la[1], la[2], wc[1], wc[2])
            g3 = not f3
            pix[wname] = per_font
            out('  %s vs %s: %s' % (la[0], wname, 'PASS' if not f3 else 'FAIL (%d images)' % len(f3)))
            for f, s in per_font.items(): out('    %-26s %d images, %d bit-identical, max material-pixel fraction %.4f%%, max mean|diff| %.3f, max bbox delta %d px' % (
                f, s['images'], s['identical'], 100 * s['max_frac'], s['max_mean_abs'], s['max_bbox_delta']))
            for x in f3[:8]: out('    ! %s/%s %s' % x)
        report['gates']['G3_failures'] = [dict(font=x[0], id=x[1], why=x[2]) for x in f3]
    report['pixel_stats'] = pix
    if win_other and win_ft:
        out('  informational, same Windows machine: other engine vs FreeType')
        wf = [c for c in configs if c[0] == win_ft[0]][0]
        for wname in win_other:
            wc = [c for c in configs if c[0] == wname][0]
            _, per_font = check_pixels(wf[1], wf[2], wc[1], wc[2])
            for f, s in per_font.items(): out('    %s %-26s %d images, %d identical, max material fraction %.3f%%, max mean|diff| %.3f, max bbox delta %d px' % (
                wname, f, s['images'], s['identical'], 100 * s['max_frac'], s['max_mean_abs'], s['max_bbox_delta']))

    out('== verdict per font (G1 + G2 on every configuration)')
    for f in fonts: out('  %-26s %s' % (f, 'PASS' if font_ok[f] else 'FAIL'))
    any_font = any(font_ok.values())
    all_font = all(font_ok.values())
    gates = dict(G0=g0, G1L=g1l, G3=g3, G4=g4, G5=g5, fonts_passing=[f for f in fonts if font_ok[f]], fonts_failing=[f for f in fonts if not font_ok[f]])
    report['gates'].update(gates)
    ok = g0 and g1l and g3 and g4 and g5 and n_policy >= 2 and (all_font if a.strict else any_font)
    out('== RESULT: %s   (G0 %s, G1L %s, G3 %s, G4 %s, G5 %s, fonts passing G1+G2: %d/%d%s)' % (
        'PASS' if ok else 'FAIL', *('ok' if x else 'FAIL' for x in (g0, g1l, g3, g4, g5)), sum(font_ok.values()), len(fonts), ', strict' if a.strict else ''))
    rd = a.report_dir or os.path.join(os.path.dirname(os.path.abspath(a.dirs[0])), 'report')
    os.makedirs(rd, exist_ok=True)
    report['result'] = 'PASS' if ok else 'FAIL'
    json.dump(report, open(os.path.join(rd, 'compare-report.json'), 'w', encoding='utf8'), indent=1, ensure_ascii=False)
    open(os.path.join(rd, 'compare-report.txt'), 'w', encoding='utf8').write('\n'.join(lines) + '\n')
    return 0 if ok else 1

if __name__ == '__main__':
    sys.exit(main())

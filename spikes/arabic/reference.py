#!/usr/bin/env python3
"""HarfBuzz reference for the Phase 0a Arabic spike (uharfbuzz, version pinned in requirements-reference.txt).

Qt itemizes (bidi + script), then shapes every item on its own (QTextEngine::shapeTextWithHarfbuzzNG, qtbase v5.15.2):
direction = bidi level parity, script from the item, no language, no outer context, features: only kern=on,
HB output reversed for RTL so that glyph arrays are in logical order, cluster map derived by Qt's own loop.
This script repeats exactly that recipe with an independent HarfBuzz and the same TTF files, taking the item
boundaries (start, length, script, bidi level) from a Qt glyphs.json (the "plan"); compare.py then checks that every
platform produced the same items and the same glyphs/clusters.

Usage: python3 reference.py --plan out/arabic/linux/freetype-hintnone/glyphs.json [--engine modern|hb174] [--out FILE]
--engine modern: uharfbuzz (pinned).  --engine hb174: HarfBuzz 1.7.4 = the version bundled in Qt 5.15.2 (see hb174/).
"""
import argparse, json, os, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import SCRIPT_TAG, qt_cluster_map, sha256_file, upem as font_upem

HERE = os.path.dirname(os.path.abspath(__file__))

def finish(infos_gid, clusters, advs, offx, offy, text_len, k):
    lc, cs = qt_cluster_map(clusters, text_len)
    return dict(glyphs=infos_gid, clusters=clusters, log_clusters=lc, cluster_start=cs,
                advances=[v * k for v in advs], offsets_x=[v * k for v in offx], offsets_y=[v * k for v in offy])

def build(plan_path, strings_path, fonts_dir, engine, hb174_bin):
    plan = json.load(open(plan_path, encoding='utf8'))
    strings = {s['id']: s['text'] for s in json.load(open(strings_path, encoding='utf8'))['strings']}
    px = plan['meta']['pixel_size']
    fpaths = {f['key']: os.path.join(fonts_dir, f['file']) for f in plan['fonts']}
    fshas = {k: sha256_file(v) for k, v in fpaths.items()}
    upems = {k: font_upem(v) for k, v in fpaths.items()}
    jobs = []        # (font key, string id, item)
    for r in plan['results']:
        for it in r['shape']['items']:
            jobs.append((r['font'], r['id'], it))
    shaped = []
    if engine == 'modern':
        import uharfbuzz as hb
        import importlib.metadata as md
        fonts = {}
        for k, path in fpaths.items():
            fonts[k] = hb.Font(hb.Face(hb.Blob.from_file_path(path)))
        for fk, sid, it in jobs:
            sub = strings[sid][it['start']:it['start'] + it['length']]
            buf = hb.Buffer()
            buf.add_str(sub)
            buf.direction = 'rtl' if it['bidi_level'] % 2 else 'ltr'
            buf.script = SCRIPT_TAG[it['script']]
            hb.shape(fonts[fk], buf, {'kern': True})
            infos, poss = list(buf.glyph_infos), list(buf.glyph_positions)
            if it['bidi_level'] % 2:
                infos.reverse(); poss.reverse()
            shaped.append(finish([i.codepoint for i in infos], [i.cluster for i in infos], [p.x_advance for p in poss],
                                 [p.x_offset for p in poss], [p.y_offset for p in poss], len(sub), px / upems[fk]))
        version = dict(library='uharfbuzz ' + md.version('uharfbuzz'), harfbuzz=hb.version_string(),
                       source='PyPI wheel (pinned in requirements-reference.txt)')
    else:
        lines = []
        for fk, sid, it in jobs:
            sub = strings[sid][it['start']:it['start'] + it['length']]
            lines.append('\t'.join([fpaths[fk], SCRIPT_TAG[it['script']], 'rtl' if it['bidi_level'] % 2 else 'ltr',
                                     ' '.join('%x' % ord(c) for c in sub)]))
        out = subprocess.run([hb174_bin], input='\n'.join(lines) + '\n', capture_output=True, text=True, check=True).stdout.splitlines()
        assert len(out) == len(jobs), (len(out), len(jobs))
        for (fk, sid, it), line in zip(jobs, out):
            cols = [tuple(int(x) for x in g.split(':')) for g in line.split()]
            sub_len = it['length']
            shaped.append(finish([c[0] for c in cols], [c[1] for c in cols], [c[2] for c in cols], [c[3] for c in cols],
                                 [c[4] for c in cols], sub_len, px / upems[fk]))
        version = dict(library='HarfBuzz 1.7.4 (upstream release tarball, built by hb174/build.sh)', harfbuzz='1.7.4',
                       source='https://github.com/harfbuzz/harfbuzz/releases/download/1.7.4/harfbuzz-1.7.4.tar.bz2')
    results = {}
    for (fk, sid, it), d in zip(jobs, shaped):
        d.update(start=it['start'], length=it['length'], script=it['script'], bidi_level=it['bidi_level'])
        results.setdefault((fk, sid), []).append(d)
    meta = dict(engine=engine, pixel_size=px, plan=os.path.basename(os.path.dirname(plan_path)), strings_sha256=sha256_file(strings_path),
                fonts_sha256=fshas, recipe='kern=on only; no language; no outer context; RTL iff bidi level odd; script from the Qt item; '
                'output reversed for RTL (logical order); cluster map = port of Qt loop', **version)
    return dict(meta=meta, results=[dict(font=k[0], id=k[1], items=v) for k, v in results.items()])

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--plan', required=True, help='a Qt glyphs.json: supplies the item boundaries')
    ap.add_argument('--engine', choices=['modern', 'hb174'], default='modern')
    ap.add_argument('--hb174-bin', default=os.path.join(HERE, '..', '..', 'out', 'arabic', 'hb174-shape'))
    ap.add_argument('--strings', default=os.path.join(HERE, 'strings.json'))
    ap.add_argument('--fonts', default=os.path.join(HERE, 'fonts'))
    ap.add_argument('--out')
    a = ap.parse_args()
    a.out = a.out or os.path.join(HERE, 'reference-modern.json' if a.engine == 'modern' else 'reference-hb174.json')
    ref = build(a.plan, a.strings, a.fonts, a.engine, a.hb174_bin)
    with open(a.out, 'w', encoding='utf8', newline='\n') as fh:
        json.dump(ref, fh, ensure_ascii=False, indent=1, sort_keys=True)
        fh.write('\n')
    print(f"reference[{a.engine}]: {len(ref['results'])} (font,string) pairs, {ref['meta']['library']} -> {a.out}")

if __name__ == '__main__':
    main()

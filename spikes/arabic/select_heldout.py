#!/usr/bin/env python3
"""Deterministically pick the 40 HELD-OUT Arabic test strings (Phase 0a-2): lines that are NOT in strings.json, never used to fit the
line box or the transform. Output: spikes/arabic/heldout_strings.json (same schema as strings.json, ids h01..h40).

Run: python3 spikes/arabic/select_heldout.py [--data DIR] [--out FILE]
Deterministic: files are sorted, ties are broken by (file, slide, field); no randomness. Source: src/main/shia-content/data/*.json
(the legacy corpus), whitespace collapsed exactly like select_strings.py. Strings that also occur in strings.json (same text, or the same
first 40 characters) are excluded. Synthetic strings are flagged and written in this file.

Composition (what the wall will really show, and what hurts most):
  long-dua            5  the longest unused lines (>= 150 chars), then 3 evenly spaced by length among 110..250 chars (one per file)
  long-dua-joined     3  4 consecutive slides of one dua file joined with a space (300..700 chars: a wall paragraph of 5..10 wrapped lines)
  tashkeel-dense      4  highest marks per base letter, not used in strings.json
  mark-stack          3  deepest mark stacks on one base letter
  digit-waqf          9  a verse number followed by marks, one string per distinct mark sequence class found in the corpus
  digit-waqf-synth    3  synthetic: multi-digit number + waqf, ASCII digit + waqf, number + waqf at the very start of the text
  ayah-sign           4  U+06DD with 1..3 digit numbers; includes the corpus case of a stray digit directly before U+06DD (the other one is s51)
  ligature            3  U+FDF2 lines with marks (every corpus line with U+FDFA is already in strings.json)
  persian-rare        3  Persian letters / rare marks
  ui-synthetic        3  announcement / prayer-time style lines with Latin and Arabic-Indic digits, long enough to wrap
"""
import argparse, json, os, re, sys, unicodedata as ud
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from select_strings import load, marks_per_base, DEF_DATA, HONOR, PERSIAN

HERE = os.path.dirname(os.path.abspath(__file__))
DIG = '٠-٩۰-۹'
MARKS = 'ؐ-ًؚ-ٰٟۖ-ۭ'
DW = re.compile('([%s])([%s]+)' % (DIG, MARKS))

SYNTHETIC = [
    # (category, text)
    ('digit-waqf-synth', 'وَمَا أَدْرَاكَ مَا هِيَهْ ١٢ۚ وَمَا أَدْرَاكَ مَا الْقَارِعَةُ ٣٤ۖۗ نَارٌ حَامِيَةٌ ١٠٦ۙ۬'),
    ('digit-waqf-synth', 'قُلْ هُوَ اللّٰهُ اَحَدٌ 1ۗ اَللّٰهُ الصَّمَدُ 2ۖ لَمْ يَلِدْ وَلَمْ يُوْلَدْ 3ۚ'),
    ('digit-waqf-synth', '١ۚ بِسْمِ اللّٰهِ الرَّحْمٰنِ الرَّحِيْمِ'),
    ('ui-synthetic', 'تُقام صلاة الجماعة في الساعة 6:45 مساءً — يرجى إغلاق الهواتف المحمولة، والتزام الهدوء، وعدم المرور بين يدي المصلين. موعد درس الأخلاق يوم الخميس ٢٢ جمادى الآخرة ١٤٤٩ هـ بعد صلاة المغرب مباشرة.'),
    ('ui-synthetic', 'الفجر 04:35 — الشروق 05:58 — الظهر 12:07 — العصر 15:22 — المغرب 18:48 — العشاء 20:11 — منتصف الليل 23:59 — إمساك 04:25 — أذان الصبح غداً الساعة ٠٤:٣٦'),
    ('ui-synthetic', 'السبت 28 رجب 1448 هـ الموافق 2027/01/09 م — ذكرى المبعث النبوي الشريف: ستقام الليلة مراسم الاحتفال في قاعة المسجد الكبرى بعد صلاة العشاء، والجميع مدعوون للمشاركة'),
]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', default=DEF_DATA)
    ap.add_argument('--out', default=os.path.join(HERE, 'heldout_strings.json'))
    a = ap.parse_args()
    main_strings = json.load(open(os.path.join(HERE, 'strings.json'), encoding='utf8'))['strings']
    used_text = {s['text'] for s in main_strings}
    used_head = {s['text'][:40] for s in main_strings}
    C = [c for c in load(a.data) if c['text'] not in used_text and c['text'][:40] not in used_head]
    key = lambda c: (c['file'], c['slide'], c['field'])
    chosen = {}
    def add(c, cat):
        k = key(c)
        if k in chosen:
            if cat not in chosen[k]['category']: chosen[k]['category'].append(cat)
        else:
            chosen[k] = dict(category=[cat], **c)
        used_text.add(c['text']); used_head.add(c['text'][:40])
    def avail(pred, lo=1, hi=10**9):
        return [c for c in C if lo <= len(c['text']) <= hi and c['text'] not in used_text and c['text'][:40] not in used_head and pred(c['text'])]
    def take(cat, cands, n, per_file=1):
        got, seen = 0, {}
        for c in cands:
            if c['text'] in used_text or c['text'][:40] in used_head or seen.get(c['file'], 0) >= per_file: continue
            seen[c['file']] = seen.get(c['file'], 0) + 1
            add(c, cat); got += 1
            if got >= n: break
        if got < n: print('WARNING: %s: only %d/%d' % (cat, got, n), file=sys.stderr)

    # 1. long dua lines: the longest unused lines, then lines >= 110 chars evenly spaced by length (one per file); then 3 runs of 3..5
    #    consecutive slides of one file joined with a space (the corpus has no line over 271 chars, a wall paragraph can be longer)
    longs = sorted(avail(lambda t: True, 150), key=lambda c: (-len(c['text']), key(c)))
    take('long-dua', longs, 2)
    mid = sorted(avail(lambda t: marks_per_base(t)[0] >= 30, 110, 250), key=lambda c: (len(c['text']), key(c)))
    seen_f, picks = set(), []
    for c in mid:
        if c['file'] not in seen_f:
            seen_f.add(c['file']); picks.append(c)
    step = max(1, len(picks) // 3)
    take('long-dua', picks[step // 2::step], 3)
    by_file = {}
    for c in load(a.data):
        if c['field'] == 'ar': by_file.setdefault(c['file'], []).append(c)
    n_joined = 0
    for f in sorted(by_file):
        if n_joined >= 3: break
        sl = by_file[f]
        for i in range(len(sl) - 4):
            run = sl[i:i + 4]
            if all(r['slide'] == run[0]['slide'] + k for k, r in enumerate(run)) and all(r['text'] not in used_text and r['text'][:40] not in used_head for r in run):
                t = ' '.join(r['text'] for r in run)
                if 300 <= len(t) <= 700 and marks_per_base(t)[0] >= 60:
                    c = dict(file=f, slide=run[0]['slide'], field='ar+%d' % (len(run) - 1), text=t)
                    add(c, 'long-dua-joined')
                    for r in run: used_text.add(r['text']); used_head.add(r['text'][:40])
                    n_joined += 1
                    break
    # 2. densest tashkeel not used in strings.json
    take('tashkeel-dense', sorted(avail(lambda t: marks_per_base(t)[1] >= 8, 16, 160), key=lambda c: (-marks_per_base(c['text'])[0] / max(1, marks_per_base(c['text'])[1]), key(c))), 4)
    # 3. deepest mark stacks
    take('mark-stack', sorted(avail(lambda t: marks_per_base(t)[1] >= 4, 8, 120), key=lambda c: (-marks_per_base(c['text'])[2], len(c['text']), key(c))), 3)
    # 4. digit + marks: one string per distinct mark-sequence class, shortest line >= 20 chars; classes ordered by corpus frequency
    freq = {}
    for c in C:
        for m in DW.finditer(c['text']):
            freq[m.group(2)] = freq.get(m.group(2), 0) + 1
    got_cls = set()
    for cls in sorted(freq, key=lambda s: (-freq[s], s)):
        if len(got_cls) >= 9: break
        cands = sorted(avail(lambda t, cls=cls: any(m.group(2) == cls for m in DW.finditer(t)), 20, 200), key=lambda c: (len(c['text']), key(c)))
        if cands:
            add(cands[0], 'digit-waqf'); got_cls.add(cls)
    # 5. ayah signs: the stray digit before U+06DD cases first, then rings with 1/2/3 digit numbers
    stray = re.compile('[%s][%s]*۝' % (DIG, MARKS))
    take('ayah-sign', sorted(avail(lambda t: bool(stray.search(t)), 10, 400), key=lambda c: (len(c['text']), key(c))), 1)
    for nd in (1, 2, 3):
        rx = re.compile('۝[%s]{%d}(?![%s])' % ('٠-٩۰-۹', nd, '٠-٩۰-۹'))
        take('ayah-sign', sorted(avail(lambda t, rx=rx: bool(rx.search(t)) and not stray.search(t), 20, 200), key=lambda c: (len(c['text']), key(c))), 1)
    # 6. ligatures
    take('ligature', sorted(avail(lambda t: 'ﷲ' in t and marks_per_base(t)[0] > 10, 20, 200), key=lambda c: (-marks_per_base(c['text'])[0], key(c))), 2)
    take('ligature', sorted(avail(lambda t: 'ﷲ' in t and marks_per_base(t)[0] > 5, 20, 200), key=lambda c: (len(c['text']), key(c))), 1)
    # 7. Persian letters and rare marks
    take('persian-rare', sorted(avail(lambda t: bool(PERSIAN & set(t)) and marks_per_base(t)[0] >= 6, 20, 120), key=lambda c: (-len(PERSIAN & set(c['text'])), key(c))), 2)
    take('persian-rare', sorted(avail(lambda t: any(ch in t for ch in 'ۣۢۥۦ۩ۮۯ'), 12, 120), key=lambda c: (len(c['text']), key(c))), 1)

    for i, (cat, text) in enumerate(SYNTHETIC):
        add(dict(file='(synthetic)', slide=i, field='text', text=text), cat)
    res = sorted(chosen.values(), key=lambda e: (e['file'], e['slide'], e['field']))
    out = []
    for n, e in enumerate(res, 1):
        assert all(ord(c) < 0x10000 for c in e['text']), 'non-BMP char'
        out.append(dict(id='h%02d' % n, category=e['category'], file=e['file'], slide=e['slide'], field=e['field'], chars=len(e['text']),
                        synthetic=e['file'] == '(synthetic)', text=e['text']))
    if len(out) != 40:
        print('ERROR: %d strings, expected 40' % len(out), file=sys.stderr)
    with open(a.out, 'w', encoding='utf8', newline='\n') as fh:
        json.dump(dict(source='src/main/shia-content/data/*.json (+ synthetic lines flagged)', count=len(out), strings=out), fh, ensure_ascii=False, indent=1)
        fh.write('\n')
    cats = {}
    for e in out:
        for c in e['category']: cats[c] = cats.get(c, 0) + 1
    print('%d held-out strings -> %s' % (len(out), a.out))
    for c, n in sorted(cats.items()): print('  %s: %d' % (c, n))
    print('  longest: %d chars; lines >= 250 chars: %d' % (max(e['chars'] for e in out), sum(e['chars'] >= 250 for e in out)))
    return 0 if len(out) == 40 else 1

if __name__ == '__main__':
    sys.exit(main())

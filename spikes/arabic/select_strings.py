#!/usr/bin/env python3
"""Deterministically pick ~60 Arabic test strings from the legacy content (src/main/shia-content/data/*.json).

Output: spikes/arabic/strings.json  (list of {id, category[], file, slide, field, text}).
Run:    python3 spikes/arabic/select_strings.py [--data DIR] [--out FILE]
Deterministic: files are sorted, ties are broken by (file, slide index, field); no randomness.
"""
import argparse, glob, json, os, re, unicodedata as ud, sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEF_DATA = os.path.normpath(os.path.join(HERE, '..', '..', 'src', 'main', 'shia-content', 'data'))

def is_mark(ch):
    return ud.category(ch) == 'Mn' and 'ؐ' <= ch <= 'ۭ' or ch == 'ٰ'

def marks_per_base(t):
    """(mark count, base-letter count, max marks stacked on one base)."""
    m = b = best = run = 0
    for ch in t:
        if is_mark(ch):
            m += 1; run += 1; best = max(best, run)
        elif ud.category(ch).startswith('L'):
            b += 1; run = 0
        else:
            run = 0
    return m, b, best

PERSIAN = set('ھیہ')                       # ھ ی ہ
AR_DIG = set('٠١٢٣٤٥٦٧٨٩')
EX_DIG = set(chr(c) for c in range(0x06f0, 0x06fa))
LAT_DIG = set('0123456789')
HONOR = re.compile(r'عليه السلام|عليها السلام|عليهم السلام|صلى الله عليه|صلوات الله|(?:^|\s)ع(?=\s|$|[،.)])|\(ع\)')
# The legacy data has no slide mixing Arabic-Indic and Latin digits (and almost none with Latin digits), but the new app
# shows prayer times / dates, so these UI-style strings are added and flagged synthetic (text written for this spike).
SYNTHETIC = [
    ('ui-time-latin', 'الفجر 04:35 ص — الظهر 12:07 م — المغرب 6:48 م'),
    ('ui-date-arabic-indic', 'الجمعة ١٥ رجب ١٤٤٨ هـ'),
    ('ui-date-mixed-digits', 'الأحد 12 كانون الأول 2027 م — ٢٠ جمادى الأولى ١٤٤٩ هـ'),
    ('ui-persian-digits-verse', '\ufd3fقُلْ هُوَ ٱللَّهُ أَحَدٌ\ufd3e ۱۱۲ — Surah 112 : 1-4'),
]

RARE = ['ۡ', 'ۢ', 'ۭ', '٘', 'ـ', '‏', 'ٲ', '﴾', 'ٓ', 'ٔ', 'ٕ', 'ٖ', 'ٗ', 'ے', 'ۥ', 'ۦ']

def load(data):
    out = []
    for f in sorted(glob.glob(os.path.join(data, '*.json'))):
        d = json.load(open(f, encoding='utf8'))
        base = os.path.basename(f)
        for i, s in enumerate(d.get('slides', [])):
            for field in ('ar', 'subtitle'):
                t = s.get(field)
                t = re.sub(r'\s+', ' ', t).strip() if isinstance(t, str) else t   # whitespace only: newlines/tabs become single spaces
                if isinstance(t, str) and t.strip() and re.search('[؀-ۿ﴾-﷿]', t):
                    out.append(dict(file=base, slide=i, field=field, text=t))
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', default=DEF_DATA)
    ap.add_argument('--out', default=os.path.join(HERE, 'strings.json'))
    a = ap.parse_args()
    C = load(a.data)
    key = lambda c: (c['file'], c['slide'], c['field'])
    chosen = {}                    # key -> entry
    used_text = set()
    def add(c, cat):
        k = key(c)
        if k in chosen:
            if cat not in chosen[k]['category']: chosen[k]['category'].append(cat)
        else:
            chosen[k] = dict(category=[cat], **c)
    def pick(cat, pred, score, n, per_file=1, lo=12, hi=10**9):
        got, seen = 0, {}
        cands = [c for c in C if lo <= len(c['text']) <= hi and pred(c['text'])]
        cands.sort(key=lambda c: (-score(c['text']), key(c)))
        for c in cands:
            if seen.get(c['file'], 0) >= per_file or c['text'] in used_text: continue
            used_text.add(c['text'])
            seen[c['file']] = seen.get(c['file'], 0) + 1
            add(c, cat); got += 1
            if got >= n: break
        if got < n: print(f'WARNING: category {cat}: only {got}/{n}', file=sys.stderr)

    # densest tashkeel: highest marks per base letter, and the deepest mark stacks
    pick('tashkeel-dense', lambda t: marks_per_base(t)[1] >= 8, lambda t: marks_per_base(t)[0] / max(1, marks_per_base(t)[1]), 10, 1, 16, 140)
    pick('mark-stack', lambda t: marks_per_base(t)[1] >= 4, lambda t: marks_per_base(t)[2] * 1000 - len(t), 5, 1, 8, 90)
    pick('honorific', lambda t: bool(HONOR.search(t)), lambda t: -len(t) + (5 if '‏' in t else 0), 6, 1, 20, 90)
    pick('allah-ligature-FDF2', lambda t: 'ﷲ' in t, lambda t: marks_per_base(t)[0], 5, 1, 10, 120)
    # U+FDFA exists in only a handful of slides: take every one (<= 6)
    pick('salla-ligature-FDFA', lambda t: 'ﷺ' in t, lambda t: 1, 6, 6, 4, 400)
    pick('persian-letters', lambda t: bool(PERSIAN & set(t)) and marks_per_base(t)[0] >= 6 and not (AR_DIG & set(t)), lambda t: len(PERSIAN & set(t)) * 100 + marks_per_base(t)[0], 8, 1, 20, 100)
    pick('digits-arabic-indic', lambda t: bool((AR_DIG | EX_DIG) & set(t)), lambda t: len((AR_DIG | EX_DIG) & set(t)), 4, 1, 8, 200)
    pick('digits-mixed', lambda t: bool((AR_DIG | EX_DIG) & set(t)) and bool(LAT_DIG & set(t)), lambda t: len(LAT_DIG & set(t)), 4, 2, 4, 300)
    pick('digits-latin', lambda t: bool(LAT_DIG & set(t)), lambda t: len(LAT_DIG & set(t)), 3, 1, 4, 300)
    pick('long-line', lambda t: True, lambda t: len(t), 6, 1, 150, 10**9)
    # rare characters: shortest slide containing each (>= 10 chars so it is a real line)
    for ch in RARE:
        pick('rare-U+%04X' % ord(ch), lambda t, ch=ch: ch in t, lambda t: -len(t), 1, 1, 10, 200)
    pick('ayah-end-U+06DD', lambda t: '\u06dd' in t, lambda t: -len(t), 3, 1, 10, 200)
    pick('punctuation', lambda t: any(c in t for c in '«»…“”—'), lambda t: len(set(t) & set('«»…“”—')), 3, 1, 6, 200)

    for i, (cat, text) in enumerate(SYNTHETIC):
        add(dict(file='(synthetic)', slide=i, field='text', text=text), cat)
    res = sorted(chosen.values(), key=lambda e: (e['file'], e['slide'], e['field']))
    for n, e in enumerate(res, 1):
        e['id'] = 's%02d' % n
        e['chars'] = len(e['text'])
        e['codepoints'] = sorted('U+%04X' % ord(c) for c in set(e['text']) if ord(c) > 127)
    res = [dict(id=e['id'], category=e['category'], file=e['file'], slide=e['slide'], field=e['field'], chars=e['chars'], synthetic=e['file'] == '(synthetic)', text=e['text']) for e in res]
    for e in res:
        assert all(ord(c) < 0x10000 for c in e['text']), 'non-BMP char: reference cluster indices assume UTF-16 == code points'
    with open(a.out, 'w', encoding='utf8', newline='\n') as fh:
        json.dump(dict(source='src/main/shia-content/data/*.json', count=len(res), strings=res), fh, ensure_ascii=False, indent=1)
        fh.write('\n')
    cats = {}
    for e in res:
        for c in e['category']: cats[c] = cats.get(c, 0) + 1
    print(f'{len(res)} strings -> {a.out}')
    for c, n in sorted(cats.items()): print(f'  {c}: {n}')

if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Pack-time Arabic text transform ("digit + marks" transform) for the Mithnah content pipeline. Standard library only.

CANONICAL SPECIFICATION (the content pipeline, tools/content/deckio.py waqf_transform / pack.py, must implement exactly this; the cases in
SELFTEST_CASES below are normative and are run by `python3 spikes/arabic/transform.py --selftest`; AMENDED_CASES are normative only if the
director adopts the amendment described further down):

  Definitions
    DIGIT  = U+0030..U+0039 (ASCII), U+0660..U+0669 (Arabic-Indic), U+06F0..U+06F9 (Extended Arabic-Indic).
    WAQF   = U+06D6..U+06DC (the Phase 1 orders name this set).  WAQF_RANGES below is the only place the set is written.
    NUMBER = a maximal run of one or more DIGITs.

  Rule
    If a run of one or more WAQF marks directly follows a NUMBER (no character between the last digit and the first mark), the run is
    moved, with its internal order unchanged, to directly before the NUMBER.  Nothing else changes: no character is added, removed or
    re-ordered, the string length and the multiset of code points are unchanged.

    Example (logical order):   ... اَرْضِ ١ۚ  ...   ->   ... اَرْضِ ۚ١ ...
    Why: Qt 5.15.2 shapes with HarfBuzz 1.7.4.  Bidi puts the digits at embedding level 2 (their own LTR run), so a mark that follows a
    digit is shaped with the digit, and HarfBuzz 1.7.4 places the mark glyph before the digit glyph, unlike HarfBuzz >= 2.  After the move the
    mark belongs to the preceding RTL letter's run, which 1.7.4 and 15 shape identically.

  Properties (tested)
    * idempotent: transform(transform(x)) == transform(x)  (this is why the unit is the whole NUMBER, not the last digit: moving a mark
      between two digits of "١٢ۚ" would leave a mark directly after the digit "١" and the second pass would move it again);
    * a pure function of the text; no locale, no Unicode database lookups (explicit code point sets, so Python versions cannot change it);
    * marks that do not directly follow a NUMBER, and characters outside the mark set (for example U+06DD, the ayah sign) are never moved;
    * only the leading run of marks of the set moves: "١" + U+06D9 + U+06EC becomes U+06D9 + "١" + U+06EC;
    * text without a NUMBER followed by a mark of the set is returned unchanged.

  PROPOSED AMENDMENT (measured in Phase 0a-2, NOT adopted; the director decides; select it with --marks arabic / ranges=ARABIC_MARK_RANGES)
    Use ARABIC_MARK_RANGES instead of WAQF_RANGES: every Arabic combining mark (Unicode Mn inside U+0600..U+06FF, written out as ranges).
    Evidence: with WAQF_RANGES only, 7 of the 11 formerly failing Scheherazade New items (s47 s49 s53 s56 s61 s62 s66) and 8 of the 40 held-out
    strings still differ from HarfBuzz 15, because the digit is followed by U+0615 or U+06EA..U+06EC (the first mark that follows the digit is
    not in U+06D6..U+06DC, so nothing moves).  With ARABIC_MARK_RANGES the only differing item left in either set is the one in KNOWN LIMIT.
    Cost: more text is rewritten (see the 0a-2 report for the corpus counts).

  KNOWN LIMIT (not fixable by moving marks; observation only): a NUMBER directly followed by U+06DD.  For such a shaping item HarfBuzz 15 and
  HarfBuzz 1.7.4 return different glyph ids and advances (2 sites in the legacy corpus: sura-dukhan.json, sura-waqia.json; s51 and h32 in the
  spike).  The cause was not analysed; whether the source text or either shaper is right is for the religious review.  `ring_adjacent_numbers`
  lists these sites for the review list.

  Pack/unpack: the transform is applied at PACK time to every string of the shipped deck; the source decks stay untouched, and the list of
  changed strings goes to the religious review list (content/review/digit-waqf-review.tsv).  `moves(text)` returns that list.

Usage:
  transform.py --selftest
  transform.py --strings strings.json --out strings.transformed.json [--marks waqf|arabic]
      keeps ids and all fields, text is transformed, 'text_original' keeps the source text of a changed string
"""
import argparse, hashlib, json, sys

# The sets of marks (inclusive code point ranges).  WAQF_RANGES is canonical (what the Phase 1 orders name); ARABIC_MARK_RANGES is the proposed
# amendment: all Arabic combining marks, U+0610..U+061A, U+064B..U+065F, U+0670, U+06D6..U+06DC, U+06DF..U+06E4, U+06E7..U+06E8, U+06EA..U+06ED.
WAQF_RANGES = ((0x06D6, 0x06DC),)
ARABIC_MARK_RANGES = ((0x0610, 0x061A), (0x064B, 0x065F), (0x0670, 0x0670), (0x06D6, 0x06DC), (0x06DF, 0x06E4), (0x06E7, 0x06E8), (0x06EA, 0x06ED))
MARK_SETS = {'waqf': WAQF_RANGES, 'arabic': ARABIC_MARK_RANGES}
DIGIT_RANGES = ((0x0030, 0x0039), (0x0660, 0x0669), (0x06F0, 0x06F9))


def _in(c, ranges):
    o = ord(c)
    return any(lo <= o <= hi for lo, hi in ranges)

def is_digit(c):
    return _in(c, DIGIT_RANGES)

def is_mark(c, ranges=WAQF_RANGES):
    return _in(c, ranges)

def _scan(text, ranges=WAQF_RANGES):
    """Yields (number_start, number_end, marks_end) for every NUMBER directly followed by a non-empty run of marks of `ranges`."""
    i, n = 0, len(text)
    while i < n:
        if not is_digit(text[i]):
            i += 1
            continue
        j = i + 1
        while j < n and is_digit(text[j]):
            j += 1
        k = j
        while k < n and is_mark(text[k], ranges):
            k += 1
        if k > j:
            yield i, j, k
        i = k

def transform(text, ranges=WAQF_RANGES):
    """The canonical transform (see the module docstring); ranges=ARABIC_MARK_RANGES is the proposed amendment."""
    out, last = [], 0
    for i, j, k in _scan(text, ranges):
        out.append(text[last:i])
        out.append(text[j:k])      # the marks, same order, first
        out.append(text[i:j])      # then the number
        last = k
    if not out:
        return text
    out.append(text[last:])
    return ''.join(out)

def moves(text, ranges=WAQF_RANGES):
    """Review list entries: (index of the number in the source text, number, marks) for each moved run."""
    return [(i, text[i:j], text[j:k]) for i, j, k in _scan(text, ranges)]

def ring_adjacent_numbers(text, ranges=WAQF_RANGES):
    """Numbers that, AFTER the transform, are directly followed by U+06DD (the known limit): [(index in the transformed text, number)]."""
    t, out, i = transform(text, ranges), [], 0
    while i < len(t):
        if is_digit(t[i]):
            j = i + 1
            while j < len(t) and is_digit(t[j]):
                j += 1
            if j < len(t) and t[j] == '۝':
                out.append((i, t[i:j]))
            i = j
        else:
            i += 1
    return out

def is_ring_adjacent_item(item_text):
    """compare.py test on the text of one shaping item: a digit directly followed by U+06DD."""
    return any(is_digit(item_text[i]) and item_text[i + 1] == '۝' for i in range(len(item_text) - 1))

def transform_strings_doc(doc, marks='waqf'):
    """strings.json style document -> new document with transformed texts (ids and all other fields kept)."""
    ranges = MARK_SETS[marks]
    new = json.loads(json.dumps(doc))
    n = 0
    for s in new['strings']:
        t = transform(s['text'], ranges)
        if t != s['text']:
            s['text_original'] = s['text']
            s['text'] = t
            s['chars'] = len(t)
            n += 1
    new['transform'] = dict(name='digit-marks', marks_set=marks, marks=['U+%04X..U+%04X' % r for r in ranges], changed=n)
    return new

def transformed_strings_bytes(path, marks='waqf'):
    """The exact bytes transform.py writes for a strings file (compare.py recomputes this to prove what was rendered)."""
    doc = transform_strings_doc(json.load(open(path, encoding='utf8')), marks)
    return (json.dumps(doc, ensure_ascii=False, indent=1) + '\n').encode('utf-8')

# ---------------------------------------------------------------- normative test cases

D1, D2, D4 = '١', '٢', '٤'
M = 'م'
SELFTEST_CASES = [
    # (name, input, expected)   canonical set: WAQF_RANGES = U+06D6..U+06DC
    ('single mark after a digit',            'ض' + D1 + 'ۚ',                        'ض' + 'ۚ' + D1),
    ('two marks keep their order',           'ن' + D1 + 'ۖۗ',                  'ن' + 'ۖۗ' + D1),
    ('three marks then an ayah sign',        M + D4 + 'ۖۛۚ۝۴۴', M + 'ۖۛۚ' + D4 + '۝۴۴'),   # s51
    ('multi digit number moves as a unit',   M + D1 + D2 + 'ۚ',                          M + 'ۚ' + D1 + D2),
    ('mark after a non-final digit',         M + D1 + 'ۚ' + D2,                          M + 'ۚ' + D1 + D2),
    ('mark before the digit is untouched',   M + 'ۚ' + D1,                               M + 'ۚ' + D1),
    ('ASCII digit',                          'a1ۗ',                                      'aۗ1'),
    ('Extended Arabic-Indic digit',          M + '۵ۘ',                              M + 'ۘ۵'),
    ('U+0615 is not a WAQF mark',            M + D1 + 'ؕ',                               M + D1 + 'ؕ'),
    ('U+06EB is not a WAQF mark',            M + D1 + '۫',                               M + D1 + '۫'),
    ('only the leading WAQF run moves',      M + D1 + 'ۙ۬',                         M + 'ۙ' + D1 + '۬'),
    ('non-WAQF mark first: nothing moves',   M + D1 + '۬ۚ',                         M + D1 + '۬ۚ'),
    ('two numbers in one string',            'أ' + D1 + 'ۚ ب' + D2 + 'ۖ', 'أ' + 'ۚ' + D1 + ' ب' + 'ۖ' + D2),
    ('range end U+06DC moves',               M + D1 + 'ۜ',                               M + 'ۜ' + D1),
    ('U+06DD (ayah sign) is not a mark',     M + D1 + '۝',                               M + D1 + '۝'),
    ('U+06DE is not a mark',                 M + D1 + '۞',                               M + D1 + '۞'),
    ('U+06D5 is not a mark',                 M + D1 + 'ە',                               M + D1 + 'ە'),
    ('no digit: unchanged',                  'بِسْمِۚ',     'بِسْمِۚ'),
    ('empty string',                         '',                                              ''),
    ('only a number',                        D1,                                              D1),
]
AMENDED_CASES = [
    # proposed amendment: ARABIC_MARK_RANGES
    ('U+0615 moves',                         M + D1 + 'ؕ',                               M + 'ؕ' + D1),
    ('U+06EB moves',                         M + D1 + '۫',                               M + '۫' + D1),
    ('the whole mark run moves',             M + D1 + 'ۙ۬',                         M + 'ۙ۬' + D1),
    ('a non-waqf mark first also moves',     M + D1 + '۬ۚ',                         M + '۬ۚ' + D1),
    ('harakat after a digit move as well',   M + D1 + 'َّ',                         M + 'َّ' + D1),
    ('U+06DD still stays',                   M + D1 + 'ۚ۝۱۲',             M + 'ۚ' + D1 + '۝۱۲'),
    ('U+0640 tatweel is not a mark',         M + D1 + 'ـ',                               M + D1 + 'ـ'),
    ('U+066B is not a mark',                 M + D1 + '٫',                               M + D1 + '٫'),
]

def _check(cases, ranges):
    for name, src, want in cases:
        got = transform(src, ranges)
        assert got == want, '%s: %r -> %r, wanted %r' % (name, src, got, want)
        assert transform(got, ranges) == got, '%s: not idempotent' % name
        assert sorted(got) == sorted(src), '%s: code point multiset changed' % name

def selftest():
    _check(SELFTEST_CASES, WAQF_RANGES)
    _check(AMENDED_CASES, ARABIC_MARK_RANGES)
    # the canonical cases that do not involve marks outside the waqf set are the same under the amendment
    for name, src, want in SELFTEST_CASES:
        if not any(is_mark(ch, ARABIC_MARK_RANGES) and not is_mark(ch, WAQF_RANGES) for ch in src):
            assert transform(src, ARABIC_MARK_RANGES) == want, name
    assert moves(M + D1 + 'ۚ') == [(1, D1, 'ۚ')]
    assert is_digit('٤') and is_digit('7') and is_digit('۹') and not is_digit('٫')
    assert WAQF_RANGES == ((0x06D6, 0x06DC),) and not is_mark('ە') and not is_mark('۝') and not is_mark('ؕ')
    assert all(is_mark(chr(c), ARABIC_MARK_RANGES) for c in (0x610, 0x615, 0x61A, 0x64B, 0x65F, 0x670, 0x6D6, 0x6DC, 0x6DF, 0x6E4, 0x6E7, 0x6E8, 0x6EA, 0x6ED))
    assert not any(is_mark(chr(c), ARABIC_MARK_RANGES) for c in (0x60F, 0x61B, 0x640, 0x660, 0x66A, 0x6D5, 0x6DD, 0x6DE, 0x6E5, 0x6E6, 0x6E9, 0x6EE))
    assert ring_adjacent_numbers('ط' + D4 + 'ۖۛۚ۝۴۴') == [(4, D4)] and ring_adjacent_numbers('ط۝' + D4) == []
    assert is_ring_adjacent_item(D4 + '۝۴') and not is_ring_adjacent_item('۝' + D4)
    print('transform selftest ok (%d canonical cases, %d amended cases)' % (len(SELFTEST_CASES), len(AMENDED_CASES)))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('--strings')
    ap.add_argument('--out')
    ap.add_argument('--marks', choices=sorted(MARK_SETS), default='waqf', help='waqf = U+06D6..U+06DC (canonical, default); arabic = proposed amendment')
    a = ap.parse_args()
    if a.selftest:
        selftest()
        return 0
    if not (a.strings and a.out):
        ap.error('--strings and --out (or --selftest)')
    data = transformed_strings_bytes(a.strings, a.marks)
    with open(a.out, 'wb') as fh:
        fh.write(data)
    doc = json.loads(data)
    print('transform (%s): %d of %d strings changed -> %s' % (a.marks, doc['transform']['changed'], len(doc['strings']), a.out))
    return 0

if __name__ == '__main__':
    sys.exit(main())

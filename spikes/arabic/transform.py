#!/usr/bin/env python3
"""Pack-time Arabic text transform ("digit + waqf" transform) for the Mithnah content pipeline. Standard library only.

CANONICAL SPECIFICATION (the content pipeline, tools/content/pack.py, must implement exactly this; the test cases at the bottom of this
file are normative and are run by `python3 spikes/arabic/transform.py --selftest`):

  Definitions
    DIGIT  = U+0030..U+0039 (ASCII), U+0660..U+0669 (Arabic-Indic), U+06F0..U+06F9 (Extended Arabic-Indic).
    MARK   = an Arabic combining mark: U+0610..U+061A, U+064B..U+065F, U+0670, U+06D6..U+06DC, U+06DF..U+06E4, U+06E7..U+06E8,
             U+06EA..U+06ED.  This is the code point set of Unicode category Mn inside U+0600..U+06FF, written out explicitly so the result
             cannot depend on the Python/Unicode version.  It contains the waqf (pause) signs U+06D6..U+06DC that the Phase 1 orders name, and
             also U+0615 (small high tah), U+06EA..U+06EC (empty centre / rounded zero / dotless head of khah marks) and the harakat, because the
             0a-2 measurements showed that moving only U+06D6..U+06DC leaves 8 of the 11 failing Scheherazade New items failing
             (7 of them follow the digit with U+0615 or U+06EA..U+06EC); see WAQF_ONLY_RANGES and the 0a-2 report.
    NUMBER = a maximal run of one or more DIGITs.

  Rule
    If a run of one or more MARKs directly follows a NUMBER (no character between the last digit and the first mark), the run is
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
    * marks that do not directly follow a NUMBER, and characters outside MARK (for example U+06DD, the ayah sign) are never moved;
    * text without a NUMBER followed by a MARK is returned unchanged.

  Known limit (not fixable by moving marks; reported, see ring_adjacent_numbers): a NUMBER that is directly followed by U+06DD
  (a stray verse number glued to the ayah sign: 2 occurrences in the legacy corpus, sura-dukhan and sura-waqia) is shaped differently by
  HarfBuzz 15 (the digit is merged into the ring sequence) and by HarfBuzz 1.7.4 (digit, then ring with its number).  The text is left
  as is; the pack step lists it for review (it looks like a source typo) and compare.py exempts exactly this pattern from the glyph gate.

  Pack/unpack: the transform is applied at PACK time to every string of the shipped deck; the source decks stay untouched, and the list of
  changed strings goes to the religious review list (content/review/digit-waqf-review.tsv).  `moves(text)` returns that list.

Usage:
  transform.py --selftest
  transform.py --strings strings.json --out strings.transformed.json     (keeps ids and all fields, text is transformed,
                                                                           'text_original' keeps the source text of a changed string)
"""
import argparse, hashlib, json, sys

# The single definition of the set of marks that are moved (inclusive code point ranges). WAQF_ONLY_RANGES is what the Phase 1 orders
# literally name; it is kept so the 0a-2 evidence (literal rule leaves 8 of 11 failing) can be reproduced, it is NOT the canonical set.
WAQF_ONLY_RANGES = ((0x06D6, 0x06DC),)
MARK_RANGES = ((0x0610, 0x061A), (0x064B, 0x065F), (0x0670, 0x0670), (0x06D6, 0x06DC), (0x06DF, 0x06E4), (0x06E7, 0x06E8), (0x06EA, 0x06ED))
DIGIT_RANGES = ((0x0030, 0x0039), (0x0660, 0x0669), (0x06F0, 0x06F9))


def _in(c, ranges):
    o = ord(c)
    return any(lo <= o <= hi for lo, hi in ranges)

def is_digit(c):
    return _in(c, DIGIT_RANGES)

def is_mark(c, ranges=None):
    return _in(c, MARK_RANGES if ranges is None else ranges)

def _scan(text, ranges=None):
    """Yields (number_start, number_end, marks_end) for every NUMBER directly followed by a non-empty run of MARKs."""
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

def transform(text, ranges=None):
    """The canonical transform (see the module docstring). `ranges` only for experiments (default MARK_RANGES)."""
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

def moves(text):
    """Review list entries: (index of the number in the source text, number, marks) for each moved run."""
    return [(i, text[i:j], text[j:k]) for i, j, k in _scan(text)]

def ring_adjacent_numbers(text):
    """Numbers that, AFTER the transform, are directly followed by U+06DD (the known limit above): [(index in the transformed text, number)]."""
    t, out, i, n = transform(text), [], 0, len(text)
    i = 0
    while i < len(t):
        if is_digit(t[i]):
            j = i + 1
            while j < len(t) and is_digit(t[j]):
                j += 1
            if j < len(t) and t[j] == '\u06DD':
                out.append((i, t[i:j]))
            i = j
        else:
            i += 1
    return out

def is_ring_adjacent_item(item_text):
    """compare.py exemption test on the text of one shaping item: a digit directly followed by U+06DD."""
    return any(is_digit(item_text[i]) and item_text[i + 1] == '\u06DD' for i in range(len(item_text) - 1))

def sha256_text(text):
    return hashlib.sha256(text.encode('utf-8')).hexdigest()

def transform_strings_doc(doc):
    """strings.json style document -> new document with transformed texts (ids and all other fields kept)."""
    new = json.loads(json.dumps(doc))
    n = 0
    for s in new['strings']:
        t = transform(s['text'])
        if t != s['text']:
            s['text_original'] = s['text']
            s['text'] = t
            s['chars'] = len(t)
            n += 1
    new['transform'] = dict(name='digit-marks', marks=['U+%04X..U+%04X' % r for r in MARK_RANGES], changed=n)
    return new

def transformed_strings_bytes(path):
    """The exact bytes transform.py writes for a strings file (compare.py recomputes this to prove what was rendered)."""
    doc = transform_strings_doc(json.load(open(path, encoding='utf8')))
    return (json.dumps(doc, ensure_ascii=False, indent=1) + '\n').encode('utf-8')

# ---------------------------------------------------------------- normative test cases

D1, D2, D4 = '\u0661', '\u0662', '\u0664'
SELFTEST_CASES = [
    # (name, input, expected)
    ('single mark after a digit',            '\u0636' + D1 + '\u06DA',                        '\u0636' + '\u06DA' + D1),
    ('two marks keep their order',           '\u0646' + D1 + '\u06D6\u06D7',                  '\u0646' + '\u06D6\u06D7' + D1),
    ('three marks then an ayah sign',        '\u0645' + D4 + '\u06D6\u06DB\u06DA\u06DD\u06F4\u06F4', '\u0645' + '\u06D6\u06DB\u06DA' + D4 + '\u06DD\u06F4\u06F4'),   # s51
    ('multi digit number moves as a unit',   '\u0645' + D1 + D2 + '\u06DA',                   '\u0645' + '\u06DA' + D1 + D2),
    ('mark after a non-final digit stays',   '\u0645' + D1 + '\u06DA' + D2,                   '\u0645' + '\u06DA' + D1 + D2),
    ('mark before the digit is untouched',   '\u0645\u06DA' + D1,                             '\u0645\u06DA' + D1),
    ('ASCII digit',                          'a1\u06D7',                                 'a\u06D71'),
    ('Extended Arabic-Indic digit',          '\u0645\u06F5\u06D8',                            '\u0645\u06D8\u06F5'),
    ('U+0615 moves too',                     '\u0645' + D1 + '\u0615',                        '\u0645' + '\u0615' + D1),
    ('U+06EB moves too',                     '\u0645' + D1 + '\u06EB',                        '\u0645' + '\u06EB' + D1),
    ('the whole mark run moves',             '\u0645' + D1 + '\u06D9\u06EC',                  '\u0645' + '\u06D9\u06EC' + D1),
    ('harakat after a digit move as well',   '\u0645' + D1 + '\u064E\u0651',                  '\u0645' + '\u064E\u0651' + D1),
    ('ayah sign U+06DD stays in place',      '\u0645' + D1 + '\u06DA\u06DD\u06F1\u06F2',      '\u0645' + '\u06DA' + D1 + '\u06DD\u06F1\u06F2'),
    ('U+0640 tatweel is not a mark',         '\u0645' + D1 + '\u0640',                        '\u0645' + D1 + '\u0640'),
    ('two numbers in one string',            '\u0623' + D1 + '\u06DA \u0628' + D2 + '\u06D6',      '\u0623' + '\u06DA' + D1 + ' \u0628' + '\u06D6' + D2),
    ('range end U+06DC moves',               '\u0645' + D1 + '\u06DC',                        '\u0645' + '\u06DC' + D1),
    ('U+06DD (ayah sign) is not a mark',     '\u0645' + D1 + '\u06DD',                        '\u0645' + D1 + '\u06DD'),
    ('U+06DE is not a mark',                 '\u0645' + D1 + '\u06DE',                        '\u0645' + D1 + '\u06DE'),
    ('U+06D5 is not a mark',                 '\u0645' + D1 + '\u06D5',                        '\u0645' + D1 + '\u06D5'),
    ('no digit: unchanged',                  '\u0628\u0650\u0633\u0652\u0645\u0650 \u0671\u0644\u0644\u064E\u0651\u0647\u0650\u06DA',                    '\u0628\u0650\u0633\u0652\u0645\u0650 \u0671\u0644\u0644\u064E\u0651\u0647\u0650\u06DA'),
    ('empty string',                         '',                                          ''),
    ('only a number',                        D1,                                          D1),
]

def selftest():
    for name, src, want in SELFTEST_CASES:
        got = transform(src)
        assert got == want, '%s: %r -> %r, wanted %r' % (name, src, got, want)
        assert transform(got) == got, '%s: not idempotent' % name
        assert sorted(got) == sorted(src), '%s: code point multiset changed' % name
    assert moves('\u0645' + D1 + '\u06DA') == [(1, D1, '\u06DA')]
    assert is_digit('\u0664') and is_digit('7') and is_digit('\u06F9') and not is_digit('\u066B')
    # constants of the spec
    assert all(is_mark(chr(c)) for c in (0x610, 0x615, 0x61A, 0x64B, 0x65F, 0x670, 0x6D6, 0x6DC, 0x6DF, 0x6E4, 0x6E7, 0x6E8, 0x6EA, 0x6ED))
    assert not any(is_mark(chr(c)) for c in (0x60F, 0x61B, 0x640, 0x660, 0x66A, 0x6D5, 0x6DD, 0x6DE, 0x6E5, 0x6E6, 0x6E9, 0x6EE))
    assert transform('\u0645' + D1 + '\u06DA', WAQF_ONLY_RANGES) == '\u0645\u06DA' + D1 and transform('\u0645' + D1 + '\u0615', WAQF_ONLY_RANGES) == '\u0645' + D1 + '\u0615'
    assert ring_adjacent_numbers('\u0637' + D4 + '\u06D6\u06DB\u06DA\u06DD\u06F4\u06F4') == [(4, D4)] and ring_adjacent_numbers('\u0637\u06DD' + D4) == []
    assert is_ring_adjacent_item(D4 + '\u06DD\u06F4') and not is_ring_adjacent_item('\u06DD' + D4)
    print('transform selftest ok (%d cases)' % len(SELFTEST_CASES))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('--strings')
    ap.add_argument('--out')
    a = ap.parse_args()
    if a.selftest:
        selftest()
        return 0
    if not (a.strings and a.out):
        ap.error('--strings and --out (or --selftest)')
    data = transformed_strings_bytes(a.strings)
    with open(a.out, 'wb') as fh:
        fh.write(data)
    doc = json.loads(data)
    print('transform: %d of %d strings changed -> %s' % (doc['transform']['changed'], len(doc['strings']), a.out))
    return 0

if __name__ == '__main__':
    sys.exit(main())

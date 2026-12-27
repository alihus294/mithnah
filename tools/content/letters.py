"""The letter shapes of the visible decks: the Persian and Urdu forms the old library was typed in become the Arabic ones.

Only the shape of a letter changes, never a letter: folded(before) == folded(after) for every word (folded() below; a test and word() hold it).
A quotation of the Quran is not changed letter by letter: it is taken whole from the Quran file, and its bare letters must be those that stood there.
Applied by migrate.py after the corrections, to visible decks only. Tables of content/review:

  letters-yeh.tsv    word forms whose last yeh is an alef maqsura: before, after, sites, witnesses. The last yeh of a word becomes ى only through this
                     table or letters-sites.tsv: a book of the audit (or the Quran file) writes that very word with ى and none writes it otherwise.
  letters-sites.tsv  the same decision for one place (deck, slide, word), taken from the same passage in a book, for forms that can be two words.
  letters-quran.tsv  quotations of the Quran: deck, slide, word, before (as typed), after (the words of the Quran file at `ref`, without its pause marks;
                     only a stop or a bracket of the deck at either end stays), ref (sura:verse).
  letters-open.tsv   (record only) words whose last yeh could not be decided; they stay as typed.

Slides and words are counted from 0 in the finished deck. A row whose text is not at its place stops the build.
"""
import collections
import re

MARKS = "\u064b-\u0656\u0657\u0670"
FARSI_YEH, YEH, MAQSURA = "\u06cc", "\u064a", "\u0649"
ONE_TO_ONE = str.maketrans({"\u0672": "\u0623", "\u06c3": "\u0629", "\u06d4": ".", "\u0656": "\u0650", "\u0657": "\u064f", "\u200f": None,
                            **{chr(0x06F0 + i): chr(0x0660 + i) for i in range(10)}, **{str(i): chr(0x0660 + i) for i in range(10)}})
HAMZA_ON_YEH = re.compile("%s([%s]*)\u0654" % (FARSI_YEH, MARKS))
LETTER = "\u0621-\u063a\u0641-\u064a\u0671-\u06d3"
CORE = re.compile("[%s%s\u0654](?:[%s%s\u0654\ufdf2]*[%s%s\u0654])?" % (LETTER, MARKS, LETTER, MARKS, LETTER, MARKS))
LAST_YEH = re.compile("^(.*?)([%s%s])([%s]*)$" % (YEH, FARSI_YEH, MARKS))
QURAN_HEADER = ["deck", "slide", "word", "before", "after", "ref"]
SITES_HEADER = ["deck", "slide", "word", "before", "after", "witnesses"]
YEH_HEADER = ["before", "after", "sites", "witnesses"]
Letters = collections.namedtuple("Letters", "yeh sites quran", defaults=({}, {}, {}))


def folded(s):
    """The text with every variant this module may exchange folded to one form; marks, order and all other letters stay."""
    s = HAMZA_ON_YEH.sub("\u0626\\1", s).replace("\ufdf2", "\u0627\u0644\u0644\u0647").translate(ONE_TO_ONE)
    return s.replace(FARSI_YEH, YEH).replace(MAQSURA, YEH)


BARE = str.maketrans({**dict.fromkeys("\u0623\u0625\u0622\u0671\u0672", "\u0627"), "\u0649": "\u064a", "\u06cc": "\u064a", "\u0626": "\u064a", "\u0624": "\u0648", "\u06c3": "\u0629",
                      "\ufdf2": "\u0627\u0644\u0644\u0647", "\u0621": None})


def bare(s):
    """The letters alone: no marks, no stops, one form for every alef, yeh and seat of a hamza."""
    return re.sub("[^\u0627-\u063a\u0641-\u064a ]", "", s.translate(BARE))


def last_yeh(c):
    """(vowel before, mark on it) of a last yeh, or None. Vowel: 'i' kasra, 'A' dagger alef or tanwin of fatha, 'a' fatha, '' anything else."""
    m = LAST_YEH.match(c)
    if not m or not m.group(1):
        return None
    before, own = re.search("[%s]*$" % MARKS, m.group(1)).group(0), m.group(3)
    vowel = "i" if re.search("[\u0650\u0656\u064d]", before) else "A" if re.search("[\u0670\u064b]", before + own) else "a" if "\u064e" in before else ""
    return vowel, own.replace("\u0670", "")


def set_last_yeh(c, to):
    m = LAST_YEH.match(c)
    return m.group(1) + to + m.group(3)


def shape(c):
    """The rules that need no table, for one word."""
    s = HAMZA_ON_YEH.sub("\u0626\\1", c)
    y = last_yeh(s)
    if y and s[len(LAST_YEH.match(s).group(1))] == FARSI_YEH:
        head = LAST_YEH.match(s).group(1).replace(FARSI_YEH, YEH)
        s = head + (YEH if y[0] == "i" or y[1] else FARSI_YEH) + LAST_YEH.match(s).group(3)
    else:
        s = s.replace(FARSI_YEH, YEH)
    return s


def word(w, table, site=None):
    out = w
    if site:
        if w != site["before"]:
            raise SystemExit("letters-sites.tsv: %s slide %s word %s is %r, the table says %r" % (site["deck"], site["slide"], site["word"], w, site["before"]))
        out = site["after"]
        table = {}
    out = CORE.sub(lambda m: shape(table.get(m.group(0), m.group(0))), out)
    out = out.replace("\ufdf2", "\u0627\u0644\u0644\u0647").translate(ONE_TO_ONE)
    if folded(out) != folded(w):
        raise SystemExit("letters: %r -> %r changes more than the shape of a letter" % (w, out))
    return out


def apply(deck, tables):
    """A copy of `deck` with Arabic letter shapes in the text of every slide, and its quotations of the Quran as the Quran file writes them."""
    did = deck["id"]
    res = collections.OrderedDict(deck)
    res["slides"] = []
    quran, sites = collections.defaultdict(list), {}
    for r in tables.quran.get(did, []):
        quran[int(r["slide"])].append(r)
    for r in tables.sites.get(did, []):
        at = int(r["slide"]), int(r["word"])
        if at in sites:
            raise SystemExit("letters-sites.tsv: two rows for %s slide %d word %d" % ((did,) + at))
        sites[at] = r
    if any(i >= len(deck["slides"]) for i in list(quran) + [i for i, _ in sites]):
        raise SystemExit("letters: a row names a slide %s does not have" % did)
    for i, s in enumerate(deck["slides"]):
        words = s["ar"].split()
        quoted = {}
        for r in quran.get(i, []):
            a, old, new = int(r["word"]), r["before"].split(), r["after"].split()
            if words[a:a + len(old)] != old:
                raise SystemExit("letters-quran.tsv: %s slide %d word %d is not %r" % (did, i, a, r["before"]))
            if len(old) != len(new) or any(bare(x) != bare(y) for x, y in zip(old, new)):
                raise SystemExit("letters-quran.tsv: %s slide %d word %d: the verse has other letters than %r" % (did, i, a, r["before"]))
            if set(range(a, a + len(old))) & set(quoted):
                raise SystemExit("letters-quran.tsv: two rows of %s slide %d meet at word %d" % (did, i, a))
            quoted.update(zip(range(a, a + len(new)), new))
        if any(k >= len(words) or k in quoted for j, k in sites if j == i):
            raise SystemExit("letters-sites.tsv: a row of %s slide %d has no word of its own" % (did, i))
        n = iter(range(len(words)))

        def one(m):
            k = next(n)
            return quoted[k] if k in quoted else word(m.group(0), tables.yeh, sites.get((i, k)))
        res["slides"].append(collections.OrderedDict(s, ar=re.sub(r"\S+", one, s["ar"])))
    return res

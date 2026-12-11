"""City display name and search keys (phase 2 ruling 9). Reference implementation for the C++ port.

Rows of content/data/cities.json: [id, name (GeoNames ascii), ar|null, cc, lat, lng, zone, pop].

  display_name(row)        = ar when present, else name (English). Never empty (name is never empty).
  search_keys(row, labels) = [norm(ar) if ar, norm(name)] + [norm(l) for l in labels]
                             labels = Arabic labels of the shortcuts that point at this city (cities.json "shortcuts":
                             e.g. "الأحساء" -> Al Hufuf), so a user who types the old preset name finds the city.
  matches(query, keys)     = every whitespace-separated token of norm(query) is a substring of at least one key.
  norm(text)               = fold.fold(text), then ' ’ ` deleted and '-' '.' replaced by a space, spaces collapsed.

The C++ side computes the keys when it loads the table (nothing extra is stored in cities.json; the size budget of
ruling 9 is measured on the file as shipped). Vectors: tests/data/city_search_vectors.json.
"""
import re

import fold

_DROP = re.compile("['’`‘]")
_SEP = re.compile(r"[-.,،()]+")
_WS = re.compile(r"\s+")


def norm(text):
    t = _DROP.sub("", fold.fold(text))
    return _WS.sub(" ", _SEP.sub(" ", t)).strip()


def display_name(row):
    return row[2] if row[2] else row[1]


def search_keys(row, labels=()):
    keys = []
    if row[2]:
        keys.append(norm(row[2]))
    keys.append(norm(row[1]))
    keys.extend(norm(l) for l in labels)
    return keys


def query_tokens(query):
    return norm(query).split()


def matches_tokens(tokens, keys):
    return bool(tokens) and all(any(t in k for k in keys) for t in tokens)


def matches(query, keys):
    return matches_tokens(query_tokens(query), keys)


def shortcut_labels(cities_json):
    """city id -> [Arabic labels of the shortcuts pointing at it]"""
    out = {}
    for s in cities_json.get("shortcuts", []):
        out.setdefault(s["city"], []).append(s["ar"])
    return out

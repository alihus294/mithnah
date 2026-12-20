"""Ruling 782: two golden pictures of different names in one directory never have the same bytes.

Two names say two states. Where both files are the same picture, one of the states was not drawn (help-none and
help-none-x-large: a save had put the text size back), and the comparison still passes. A pair that is rightly the
same is listed in ALLOWED with its reason.
"""
import hashlib
import os
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..'))

# (directory below tests/visual, first name, second name): why the two states look the same
ALLOWED = {}


def same_pictures(visual_dir):
    """[(directory, name, name)] of the golden files with equal bytes, each group as pairs with its first name."""
    found = []
    for folder, _, files in sorted(os.walk(visual_dir)):
        if os.path.basename(folder) != 'golden':
            continue
        first = {}
        for name in sorted(f for f in files if f.endswith('.png')):
            with open(os.path.join(folder, name), 'rb') as f:
                digest = hashlib.sha256(f.read()).hexdigest()
            if digest in first:
                found.append((os.path.relpath(folder, visual_dir).replace(os.sep, '/'), first[digest], name))
            else:
                first[digest] = name
    return found


class GoldensDistinct(unittest.TestCase):
    def test_every_golden_is_its_own_picture(self):
        visual = os.path.join(ROOT, 'tests', 'visual')
        self.assertTrue(os.path.isdir(visual))
        found = same_pictures(visual)
        new = ['%s: %s and %s are the same picture' % p for p in found if p not in ALLOWED]
        self.assertEqual(new, [], 'one of the two states was not drawn (or list the pair in ALLOWED with its reason)')
        self.assertEqual(sorted(p for p in ALLOWED if p not in found), [], 'listed in ALLOWED but no longer the same')

    def test_equal_bytes_are_found_only_inside_one_directory(self):
        with tempfile.TemporaryDirectory() as d:
            for path, data in (('a/golden/x.png', b'1'), ('a/golden/y.png', b'1'), ('a/golden/z.png', b'2'),
                               ('b/golden/x.png', b'1'), ('a/other/w.png', b'2')):
                full = os.path.join(d, path)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                with open(full, 'wb') as f:
                    f.write(data)
            self.assertEqual(same_pictures(d), [('a/golden', 'x.png', 'y.png')])


if __name__ == '__main__':
    unittest.main()

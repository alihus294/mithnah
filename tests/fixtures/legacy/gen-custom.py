#!/usr/bin/env python3
"""Writes the old custom-content export fixtures (custom/*.json) in the shape DuaPicker.jsx exportCustomDuas() produced
(JSON.stringify(payload, null, 2)). Deterministic; run with python3 -I. Expected results live in tests/unit/content (hand-written)."""
import json
import os

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "custom")
SRC = "مضاف من القائم"


def item(i, title, body, source=SRC):
    d = {"id": i, "title_ar": title, "source": source, "body": body}
    if source is None:
        del d["source"]
    return d


def write(name, obj):
    with open(os.path.join(HERE, name + ".json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(obj, ensure_ascii=False, indent=2) + "\n")


def main():
    os.makedirs(HERE, exist_ok=True)
    # Text with tashkeel, a ZWJ, a right-to-left mark and line breaks: stored verbatim.
    body1 = "بِسْمِ اللَّهِ الرَّحْمَنِ الرَّحِيمِ\nاللَّهُمَّ صَلِّ عَلَى مُحَمَّدٍ وَآلِ مُحَمَّدٍ‍‏"
    write("export-v2", {
        "format": "mithnah.custom-content", "version": 2, "exportedAt": "2026-04-30T10:00:00.000Z",
        "duas": [item("custom:1714470000000-abc12", "دعاء الفرج", body1),
                 item("custom:1714470000001-def34", "  دعاء مختصر  ", "  نص قصير  ", source=None)],
        "ziyarat": [item("custom:1714470000002-ghi56", "زيارة وارث", "السَّلامُ عَلَيْكَ يا وارِثَ آدَمَ صِفْوَةِ اللهِ")],
        "taqibat": [item("custom:1714470000003-jkl78", "تعقيب صلاة الفجر", "سُبْحانَ اللهِ", source="مصدر آخر")],
    })
    write("export-v1", {
        "format": "mithnah.custom-duas", "version": 1, "exportedAt": "2026-01-02T03:04:05.000Z",
        "duas": [item("custom:1700000000000-aaa11", "دعاء قديم", "نص الدعاء القديم"),
                 item("custom:1700000000001-bbb22", "دعاء ثان", "نص ثان")],
        # v1 never carried other tabs; a key like this is ignored, as the old importer did.
        "ziyarat": [item("custom:1700000000002-ccc33", "لا تستورد", "لا")],
    })
    write("export-over-limit", {
        "format": "mithnah.custom-content", "version": 2,
        "duas": [
            item("custom:" + "a" * 73, "ع" * 200, "ن" * 20000, source="م" * 120),   # every field exactly at its limit: accepted
            item("custom:title201", "ع" * 201, "نص"),                                 # rejected: title_too_long
            item("custom:body20001", "عنوان", "ن" * 20001),                            # rejected: body_too_long
            item("custom:" + "b" * 74, "عنوان", "نص"),                                # id of 81 units: id_invalid
            item("custom:source121", "عنوان", "نص", source="م" * 121),                 # rejected: source_too_long
            item("dua:not-custom", "عنوان", "نص"),                                    # id_invalid (no custom: prefix)
            {"id": "custom:no-title", "body": "نص"},                                  # item_invalid
            item("custom:blank-body", "عنوان", "   "),                                # body_empty
            item("custom:emoji-title", "\U0001F54C" * 100, "نص"),                     # 200 UTF-16 units: accepted
            item("custom:emoji-title2", "\U0001F54C" * 100 + "x", "نص"),             # 201 units: title_too_long
        ],
        "ziyarat": [], "taqibat": [],
    })
    write("export-future", {"format": "mithnah.custom-content", "version": 3, "duas": []})
    write("export-bad-tab", {"format": "mithnah.custom-content", "version": 2, "duas": [], "ziyarat": {"x": 1}})


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GPLv3 section 7: see LICENSE.
"""The tables of calls and states in THEMES.md and AGENTS_fathom_themes.md, written
from app/ui/layout_names.def (between the "<!-- names:calls -->" and
"<!-- /names -->" marks of each file, and the same for "names:states").

    tools/themes/names_doc.py            write the tables
    tools/themes/names_doc.py --check    say whether they are up to date (the tests)

Run it after changing layout_names.def.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DOCS = ["export/THEMES.md", "export/AGENTS_fathom_themes.md"]
WHERE = {"ANY": "every screen", "NP": "Now Playing", "HDR": "the header", "LIST": "a list's rows"}


def names(kind):
    text = open(os.path.join(ROOT, "app/ui/layout_names.def"), encoding="utf-8").read()
    out = []
    for name, where, what in re.findall(r'^LAYOUT_%s\((\w+),\s*(\w+),\s*"((?:[^"\\]|\\.)*)"\)' % kind, text, re.M):
        out.append((name, where, what.replace('\\"', '"')))
    return out


def table(kind):
    call = kind == "CALL"
    rows = ["| %s | Where | What it is |" % ("Call" if call else "State"), "|---|---|---|"]
    for name, where, what in names(kind):
        rows.append("| `%s` | %s | %s |" % ("{%s}" % name if call else name, WHERE[where], what))
    return "\n".join(rows)


def fill(text):
    for mark, kind in (("calls", "CALL"), ("states", "FLAG")):
        pat = re.compile(r"(<!-- names:%s -->\n).*?(<!-- /names -->)" % mark, re.S)
        if not pat.search(text):
            raise SystemExit("no <!-- names:%s --> mark" % mark)
        text = pat.sub(lambda m: m.group(1) + table(kind) + "\n" + m.group(2), text)
    return text


def examples(doc, text):
    """Every whole layout a document shows (Now Playing's, a header's, a list's) is one the checker reads without a word."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import fathom_theme_check as ck
    mint, _ = ck.parse_theme(open(os.path.join(ROOT, "assets/themes/studio-mint.theme"), encoding="utf-8").read())
    bad = 0
    for block in re.findall(r"```ini\n(.*?)```", text, re.S):
        if "[layout]" not in block:
            continue
        file = ("list.layout" if "[list]" in block else "header.layout" if "[icons" in block and "header = hide" not in block
                else "nowplaying.layout")         # (the icons on a Now Playing that hides the header)
        if re.search(r"(?m)^tiles\s*=", block):
            file = "home.layout"               # (tiles are Home's alone)
        if re.search(r"(?m)^height\s*=", block):
            file = "footer.layout"             # (a footer's height)
        if file == "nowplaying.layout" and "[cover" not in block:
            continue                           # (a piece shown to explain a key, not a whole layout)
        layout, errors = ck.parse_layout(block.encode("utf-8").decode("latin-1"), file)   # (its bytes, as the player reads them)
        said = errors or ck.validate_layout(layout, mint)
        if said:
            print("FAIL %s: an example layout: %s" % (doc, "; ".join(said)))
            bad = 1
    return bad


def main():
    bad = 0
    for doc in DOCS:
        path = os.path.join(ROOT, doc)
        if not os.path.exists(path):           # (the public tree has no export/: nothing to check)
            print("skip %s: not here" % doc)
            continue
        have = open(path, encoding="utf-8").read()
        want = fill(have)
        if "--check" in sys.argv[1:]:
            bad |= examples(doc, have)
            if have != want:
                print("FAIL %s: its tables of names are not layout_names.def's: run tools/themes/names_doc.py" % doc)
                bad = 1
        elif have != want:
            open(path, "w", encoding="utf-8").write(want)
            print("wrote %s" % doc)
    return bad


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GPLv3 section 7: see LICENSE.
"""The stand-alone checker (fathom_theme_check.py) against the player's own reader.

    python3 tools/themes/test_checker.py [path/to/theme-check]

Run in the repository's folder. Its names are those of app/ui/layout_names.def;
it makes of every case in tests/data/layouts-cases.txt what the case says (the
player's reader is run on the same file by tests/test_layout.c); and, given the
C tool, the two say the same of a set of themes, good and bad.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fathom_theme_check as ck  # noqa: E402
import png  # noqa: E402

fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print("FAIL test_checker.py: %s" % what)


def names():
    """Its lists are the player's, name for name and in order."""
    text = open("app/ui/layout_names.def", encoding="utf-8").read()
    calls = re.findall(r'^LAYOUT_CALL\((\w+),\s*(\w+),', text, re.M)
    flags = re.findall(r'^LAYOUT_FLAG\((\w+),\s*(\w+),', text, re.M)
    check(calls == ck.CALLS, "the calls are not layout_names.def's: %s" % (set(calls) ^ set(ck.CALLS)))
    check(flags == ck.FLAGS, "the states are not layout_names.def's: %s" % (set(flags) ^ set(ck.FLAGS)))
    src = open("app/ui/layout.c", encoding="utf-8").read()
    for name, mine in (("LAYOUT_KINDS", ck.KINDS), ("LAYOUT_COLORS", ck.COLORS), ("LAYOUT_FONTS", ck.FONTS),
                       ("LAYOUT_SOURCES", ck.SOURCES)):
        m = re.search(name + r"\[\w+\] = \{([^}]*)\}", src)
        check(m and re.findall(r'"(\w+)"', m.group(1)) == mine, "%s differs from layout.c's" % name)
    keys = re.findall(r'\[K_\w+\] = \{"(\w+)",', src)
    check(keys == [k for k, _ in ck.KEYS], "the keys differ from layout.c's: %s" % keys)
    hdr = open("app/ui/layout.h", encoding="utf-8").read()
    for name, mine in (("LAYOUT_FORMAT", ck.LAYOUT_FORMAT), ("LAYOUT_MAX_ELEMS", ck.MAX_ELEMS), ("LAYOUT_MAX_WHEN", ck.MAX_WHEN),
                       ("LAYOUT_MAX_STATES", ck.MAX_STATES), ("LAYOUT_POOL", ck.POOL)):
        m = re.search(r"#define %s\s+(\d+)" % name, hdr)
        check(m and int(m.group(1)) == mine, "%s differs from layout.h's" % name)
    check("#define LAYOUT_PICTURE_BUDGET   (600 * 1024)" in hdr and ck.PICTURE_BUDGET == 600 * 1024, "the pictures' budget")
    check("#define LAYOUT_PICTURE_FILE_MAX (512 * 1024)" in hdr and ck.PICTURE_FILE_MAX == 512 * 1024, "a picture file's most")
    check("#define LAYOUT_FILE_MAX   (16 * 1024)" in hdr and ck.FILE_MAX == 16 * 1024, "a layout file's most")
    for name, mine in (("LAYOUT_ROWS_MIN", ck.ROWS_MIN), ("LAYOUT_ROWS_MAX", ck.ROWS_MAX), ("LAYOUT_ROW_H_MIN", ck.ROW_H_MIN),
                       ("LAYOUT_MAX_DECOR", ck.MAX_DECOR), ("LAYOUT_ICONS_W", ck.ICONS_W),
                       ("LAYOUT_TILE_ROWS_MIN", ck.TILE_ROWS_MIN), ("LAYOUT_TILE_ROWS_MAX", ck.TILE_ROWS_MAX),
                       ("LAYOUT_TILE_ROWS", ck.TILE_ROWS), ("LAYOUT_TILE_MIN_W", ck.TILE_MIN_W), ("LAYOUT_TILE_MIN_H", ck.TILE_MIN_H),
                       ("LAYOUT_TILE_PAD", ck.TILE_PAD), ("LAYOUT_TILE_SPACE", ck.TILE_SPACE),
                       ("LAYOUT_TILE_ICON_MIN", ck.TILE_ICON_MIN), ("LAYOUT_TILE_ICON_MAX", ck.TILE_ICON_MAX),
                       ("LAYOUT_TILE_DETAIL_ICON", ck.TILE_DETAIL_ICON)):
        m = re.search(r"#define %s\s+(\d+)" % name, hdr)
        check(m and int(m.group(1)) == mine, "%s differs from layout.h's" % name)
    files = re.search(r'LAYOUT_FILES\[LAYOUT_N\] = \{([^}]*)\}', src)
    check(files and re.findall(r'"([\w.]+)"', files.group(1)) == list(ck.SCREENS), "the layouts' files differ from layout.c's")


def cases():
    mint, errs = ck.parse_theme(open("assets/themes/studio-mint.theme", "rb").read().decode("latin-1"))
    check(not errs, "Studio Mint: %s" % errs)
    text = open("tests/data/layouts-cases.txt", "rb").read().decode("latin-1")
    parts = re.split(r"(?m)^=== (.*)\n", text)[1:]
    check(len(parts) // 2 >= 60, "%d cases read" % (len(parts) // 2))
    for head, body in zip(parts[0::2], parts[1::2]):
        bits = [b.strip() for b in head.split("|", 2)]
        name, expect, words = bits[0], bits[1], bits[2] if len(bits) > 2 else ""
        # ("name @header": a header's layout; "@list", "@home", "@albums" ...: that list's)
        file = "nowplaying.layout"
        for f in ck.SCREENS:
            if name.endswith("@" + f[:-len(".layout")]):
                file = f
        layout, errors = ck.parse_layout(body, file)
        said = "\n".join(errors)
        warned = "\n".join(ck.validate_layout(layout, mint)) if not errors else ""
        if expect == "refused":
            check(errors and words in said, 'case %s: refused with "%s"? %s' % (name, words, said or "it was read"))
            check(not name.startswith("one-reason") or len(errors) == 1, "case %s: one reason? %s" % (name, said))
        elif expect == "warn":
            check(not errors and words in warned, 'case %s: warned with "%s"? %s%s' % (name, words, said, warned))
        else:
            check(expect == "ok" and not errors and not warned, "case %s: read without a word? %s%s" % (name, said, warned))
    # Fathom's own layouts and the test theme's: nothing to say
    for path in ("assets/layouts/nowplaying.layout", "assets/layouts/header.layout", "assets/layouts/list.layout",
                 "tests/data/themes/Layout Test/nowplaying.layout", "tests/data/themes/Layout Test/header.layout",
                 "tests/data/themes/Layout Test/list.layout", "tests/data/themes/Layout Test/home.layout"):
        layout, errors = ck.parse_layout(open(path, "rb").read().decode("latin-1"), os.path.basename(path))
        check(not errors and not ck.validate_layout(layout, mint), "%s: %s" % (path, errors))


INI = """[theme]
name = %s
[color]
bg = #000000
surface = #101010
text = #FFFFFF
text_muted = #CCCCCC
select_bg = #FFFFFF
select_fg = #000000
signal = #FFFFFF
%s"""
LAY = "[layout]\nformat = 1\n"


def made_themes(root):
    """Themes with something wrong (or not) in their layouts and pictures: their folders."""
    def theme(name, layout, extra="", pics=()):
        d = os.path.join(root, name)
        os.mkdir(d)
        open(os.path.join(d, "theme.ini"), "w").write(INI % (name, extra))
        if layout is not None:
            open(os.path.join(d, "nowplaying.layout"), "w").write(layout)
        for file, w, h, alpha in pics:
            png.write(os.path.join(d, file), w, h, [(1, 2, 3, 4) if alpha else (1, 2, 3)] * (w * h))
        return d
    image = LAY + "[image a]\nx = 0\ny = 0\nfile = a.png\n"
    three = image + "[image b]\nx = 0\ny = 0\nfile = b.png\n[image c]\nx = 0\ny = 0\nfile = c.png\n"
    out = [
        theme("Plain", None),
        theme("Laid", image, pics=[("a.png", 32, 32, True)]),
        theme("Typo", LAY + "[text t]\nx = 1\ny = 1\ntext = {titel}\n"),
        theme("NoPic", image),
        theme("BigPic", image, pics=[("a.png", 400, 300, False)]),
        theme("NotPng", image),
        theme("Heavy", three, pics=[("a.png", 320, 240, True), ("b.png", 320, 240, True), ("c.png", 320, 240, True)]),
        theme("Light", three, pics=[("a.png", 320, 212, False), ("b.png", 320, 212, False), ("c.png", 320, 212, False)]),
        theme("Faint", LAY + "[text t]\nx = 1\ny = 1\ntext = {title}\ncolor = surface\n"),
        theme("Murky", None, extra="info = #101010\n"),
        theme("Newer", "[layout]\nformat = 7\n[hologram x]\nz = 1\n"),
        theme("Twice", image + "[image b]\nx = 9\ny = 9\nfile = a.png\nfile.paused = a.png\n", pics=[("a.png", 200, 200, True)]),
        # Now Playing on the whole screen, with a top line of its own
        theme("Whole", LAY + "[screen]\nheader = hide\n[text b]\nright = 8\ny = 4\ntext = {battery}\n[icons i]\ny = 2\nleft_of = b\n"
                             "[box foot]\nx = 0\ny = 236\nw = 320\nh = 4\nbg = signal\n"),
        # text under 15 px: warned of, unless the theme chose it ([font] small = yes)
        theme("Tiny", LAY + "[text t]\nx = 1\ny = 1\ntext = {title}\nfont = 10\n", extra="[font]\nmeta = 12\n"),
        theme("TinyChosen", LAY + "[text t]\nx = 1\ny = 1\ntext = {title}\nfont = 10\n", extra="[font]\nmeta = 12\nsmall = yes\n"),
        theme("TinyMaybe", None, extra="[font]\nsmall = maybe\n"),
        # pop-ups of the theme's own: colours by name or #RRGGBB, shape, place; faint, wrong, an extra face without its font
        theme("Popup", None, extra="[popup]\nbg = signal\ncolor = #04251A\nborder = 0\nradius = pill\npad = 10\nplace = top\n"),
        theme("PopupFaint", None, extra="[popup]\nbg = surface\ncolor = surface\n"),
        theme("PopupWrong", None, extra="[popup]\nborder = 9\nplace = left\nbg = red\n"),
        theme("PopupFace", None, extra="[popup]\nface = extra\n"),
        # 50 pictures, two to an element: more than the player keeps (48), however small
        theme("Many", LAY + "".join("[image i%d]\nx = 0\ny = 0\nfile = p%d.png\nfile.paused = q%d.png\n" % (i, i, i)
                                    for i in range(25)),
              pics=[("%s%d.png" % (c, i), 1, 1, False) for i in range(25) for c in "pq"]),
    ]
    open(os.path.join(root, "NotPng", "a.png"), "w").write("not a picture\n")
    bad = os.path.join(root, "Broken.theme")
    open(bad, "w").write("[theme]\nname = Broken\n\n[color]\nbg = red\n")
    return out + [bad]


def same_as_c(tool, path):
    """The C tool and this one on a theme: the same word, numbers and reasons (in the characters of UTF-8 both)."""
    c = subprocess.run([tool, path], capture_output=True).stdout.decode("utf-8", "replace")
    errors, warnings, summary = ck.check_theme(path)
    word = "ERROR" if errors else "WARN" if warnings else "ok"
    check(c.split(None, 1)[0] == word, "%s: the C tool says %s, the checker %s\n%s" % (path, c.split(None, 1)[0], word, c))
    for msg in errors + warnings:
        core = msg.split(": ", 1)[1] if msg.startswith("nowplaying.layout: ") else msg
        if "not found" in msg or "can't be used" in msg or msg.startswith("fit: "):
            continue                    # (fit: the checker's alone, measured in its mock-up's scenes)
        check(core in c, "%s: \"%s\" is not in what the C tool says:\n%s" % (path, msg, c))
    # every line the C tool gives after its first is one of this checker's too
    for line in c.splitlines()[1:]:
        check(any(line in m or m in line or line.split(": ", 1)[-1] in m for m in errors + warnings),
              "%s: the C tool also says \"%s\"" % (path, line))
    # ...and what each says of a layout, in the same order
    for file in ck.SCREENS:
        mine = [m for m in errors + warnings if m.startswith(file + ": ")]
        its = [line for line in c.splitlines()[1:] if line.startswith(file + ": ")]
        check(sorted(mine) != sorted(its) or mine == its, "%s: %s in another order: %s, the C tool %s" % (path, file, mine, its))
    nums = re.search(r"text [\d.]+, muted [\d.]+, selection [\d.]+, signal [\d.]+", c)
    check(not nums or nums.group(0) in summary, "%s: contrasts %s, not in \"%s\"" % (path, nums and nums.group(0), summary))
    kb = re.search(r"pictures \d+ KB of 600 KB", c)
    check(not kb or kb.group(0) in summary, "%s: %s, not in \"%s\"" % (path, kb and kb.group(0), summary))
    newer = "(some settings ignored: newer format?)"    # (where the C tool says the contrasts: not when a file is missing)
    check(not nums or (newer in c.split("\n", 1)[0]) == (newer in summary), "%s: \"%s\" said by one alone:\n%s\n%s" % (path, newer, c, summary))


def against_c(tool):
    """The C tool and this one, on the same themes."""
    root = tempfile.mkdtemp(prefix="fathom-checker-")
    try:
        for path in made_themes(root) + ["assets/themes/studio-mint.theme", "assets/themes/pixel-pastel.theme",
                                         "tests/data/example-themes/night-owl.theme", "tests/data/themes/Layout Test"]:
            same_as_c(tool, path)
    finally:
        shutil.rmtree(root, ignore_errors=True)


# Layouts the checker once read otherwise than the player: (the theme's name, its nowplaying.layout's lines after
# [layout], what the checker says of it: a reason it is refused for, or None for none)
FIXED = [
    # an element's face: "main or extra", as layout.c says (not "main, extra")
    ("FaceWord", "[text t]\nx = 1\ny = 1\ntext = a\nface = 0\n", "[text t] face = 0: main or extra"),
    # the icons a row hides: nothing between two commas, or after the last, is no name (as strtok), not a wrong one
    ("HideCommas", "[screen]\nheader = hide\n[text b]\nright = 8\ny = 4\ntext = {battery}\n[icons i]\ny = 2\nleft_of = b\n"
                   "hide = play,,wifi,\n", None),
    ("HideSpace", "[screen]\nheader = hide\n[text b]\nright = 8\ny = 4\ntext = {battery}\n[icons i]\ny = 2\nleft_of = b\n"
                  "hide = play, ,wifi\n", "[icons i] hide = : play, shuffle"),
    # a text without its words and with face = extra and no px: the words said first (the order of layout.c's finish)
    ("TextFirst", "[text t]\nx = 1\ny = 1\nface = extra\n", "[text t]: what it says (text = ...)"),
]


# ...and themes: (the name, its theme.ini's bytes, a nowplaying.layout's lines after [layout] or None, what the
# checker says of it as FIXED, whether it has a mock-up or what its mock-up must show, and the files beside them: a
# name and the file it is a copy of, or None for a picture of 16 x 16)
FIXED_THEMES = [
    # a byte-order mark before theme.ini's first line (as Notepad saves "UTF-8"): read, and drawn
    ("Bom", b"\xef\xbb\xbf" + (INI % ("Bom", "")).encode(), None, None, True, ()),
    # the cover's colours are a layout's: in theme.ini's [color] they are keys of a newer format, whatever they say
    ("ArtColour", (INI % ("ArtColour", "art = #123456\nart_dim = red\n")).encode(), None, None, True, ()),
    # numbers in theme.ini are digits 0 to 9 after C's spaces, as theme.c reads them: not a "²" (which Python's
    # isdigit took, and int() then refused: the checker stopped), nor after a no-break space (Python's \s took it)
    ("Superscript", (INI % ("Superscript", "[popup]\nborder = \u00b2\n")).encode("latin-1"), None, "[popup] border = ", False, ()),
    ("NoBreak", (INI % ("NoBreak", "[font]\nmeta = \u00a020\n")).encode("latin-1"), None, "[font] meta = ", False, ()),
    # theme.ini is read to its first NUL byte, as the player reads it: what follows isn't the theme's
    ("Nul", (INI % ("Nul", "")).encode() + b"\0[color]\nbg = red\n", None, None, True, ()),
    # what the files say, said in their letters: the theme's name, a layout's words
    ("Accents", (INI % ("Caf\u00e9 \u2665", "")).encode(), "[text t]\nx = 1\ny = 1\ntext = {titel} \u00e9\n",
     "{titel} is not a call", True, ()),
    # pictures named in quotes, or with a ";" that is no comment: used, as the layout reader reads them
    ("Quoted", (INI % ("Quoted", "")).encode(), '[image a]\nx = 0\ny = 0\nfile = "a b.png"\n[image b]\nx = 0\ny = 0\nfile = c;d.png\n',
     None, True, (("a b.png", None), ("c;d.png", None))),
    # files named in UTF-8's letters: a layout's picture, an icon, a font, each found (and none "not used")
    ("Names", (INI % ("Names", "[icons]\nplay = \u25b6-caf\u00e9.png\n[font]\nfile = f\u00f6nt.ttf\n")).encode(),
     "[image a]\nx = 0\ny = 0\nfile = caf\u00e9.png\n", None, "@font-face",
     (("caf\u00e9.png", None), ("\u25b6-caf\u00e9.png", None), ("f\u00f6nt.ttf", "assets/fonts/VT323-Regular.ttf"))),
    # a bar in characters of UTF-8's: two characters of three bytes each, as the player counts them, and drawn so
    ("CharsUtf8", (INI % ("CharsUtf8", "")).encode(), "[progress p]\nx = 0\ny = 0\nw = 100\nstyle = text\nchars = █░\n",
     None, ">█</text>", ()),
    ("CharsThree", (INI % ("CharsThree", "")).encode(), "[progress p]\nx = 0\ny = 0\nw = 100\nstyle = text\nchars = █-░\n",
     "chars = \u2588-\u2591: two characters", True, ()),
    # the two characters are kept with the layout's texts, and count towards their most (3072 bytes)
    ("CharsPool", (INI % ("CharsPool", "")).encode(), "[text t]\nx = 1\ny = 1\nw = 300\ntext = %s\n[progress p]\nx = 0\ny = 0\nw = 100\n"
     "style = text\nchars = #.\n" % ("a" * 3068), "the layout's texts are too long together", True, ()),
]


def fixed(tool):
    """The layouts of FIXED and the themes of FIXED_THEMES, each a theme of its own: as the checker says, and (given
    the C tool) as it."""
    with tempfile.TemporaryDirectory() as root:
        cases = [(name, (INI % (name, "")).encode(), layout, says, True, ()) for name, layout, says in FIXED] + FIXED_THEMES
        for name, ini, layout, says, drawn, files in cases:
            d = os.path.join(root, name)
            os.mkdir(d)
            with open(os.path.join(d, "theme.ini"), "wb") as f:
                f.write(ini)
            if layout is not None:
                with open(os.path.join(d, "nowplaying.layout"), "w", encoding="utf-8") as f:
                    f.write(LAY + layout)
            for file, source in files:
                if source:
                    shutil.copy(source, os.path.join(d, file))
                else:
                    png.write(os.path.join(d, file), 16, 16, [(200, 100, 50, 255)] * 256)
            errors, warnings, summary = ck.check_theme(d)
            check(any(says in e for e in errors) if says else not errors, "%s: %s? %s" % (name, says or "no error", errors))
            called = re.search(rb"(?m)^name = (.*)$", ini).group(1).decode("utf-8", "replace")
            check(not summary or summary.startswith(called + ":"), "%s: the summary names it %s" % (name, summary))
            check("not used" not in summary, "%s: %s" % (name, summary))
            svg, notes = ck.mockup(d)
            check((svg is not None) == bool(drawn), "%s: a mock-up? %s" % (name, notes[:1]))
            check(not isinstance(drawn, str) or drawn in (svg or ""), "%s: its mock-up doesn't show %s" % (name, drawn))
            if tool:
                same_as_c(tool, d)


def theme_sizes():
    """A theme's own text sizes, all its layouts' together: 24 at most. As test_layout.c: Now Playing 6, the header 6,
    the seven lists' 2 each make 26 (all refused); one list fewer, 24 (all used)."""
    with open("tests/data/themes/Layout Test/theme.ini", encoding="utf-8") as f:
        theme = ck.parse_theme(f.read())[0]
    with tempfile.TemporaryDirectory() as d:
        px = 15
        for file in ck.SCREENS:
            text = "[layout]\nformat = 1\n"
            if file == "footer.layout":
                pass                           # (a footer: no sizes of its own here)
            elif file in ck.LISTS:
                text += "[list]\nrows = 3\nfont = %d\nvalue_font = %d\n" % (px, px + 1)
                px += 2
            else:
                for i in range(6):
                    text += "[text t%d]\nx = 1\ny = 1\ntext = a\nfont = %d\n" % (i, px)
                    px += 1
            with open(os.path.join(d, file), "w") as f:
                f.write(text)
        report = ck.check_layouts(d, theme)[0]
        check(px == 15 + 26 and all(st == "refused" and "more than 24 text sizes" in notes[0] for st, notes in report.values())
              and len(report) == len(ck.SCREENS), "26 sizes: every layout refused")
        os.remove(os.path.join(d, "stations.layout"))
        report = ck.check_layouts(d, theme)[0]
        check(all(st != "refused" for st, _ in report.values()) and len(report) == len(ck.SCREENS) - 1, "24 sizes: all used")


def mockups():
    """The mock-up: Fathom's own layouts and fonts as it has them written in, and a sheet for every kind of theme."""
    # "case = upper" as the player writes it (the same strings are in tests/test_layout.c), and a strip that follows a value
    check(ck.upper("aàéü ßÿ ąčř ας жё z9!") == "AÀÉÜ ßÿ ĄČŘ ΑΣ ЖЁ Z9!", "capitals as the player's: %s" % ck.upper("aàéü ßÿ ąčř ας жё z9!"))
    check([ck.follow_frame(8, a, 100) for a in (0, 50, 99, 100, 140)] == [0, 4, 7, 7, 7] and ck.follow_frame(8, 40, 0) == 0,
          "a strip's frame for a value")
    import xml.dom.minidom
    for file, text in ck.DEFAULT_LAYOUTS.items():
        own = open(os.path.join("assets", "layouts", file), encoding="utf-8").read()
        want = "\n".join(ln for ln in own.split("\n") if ln.strip() and not ln.lstrip().startswith(";")) + "\n"
        check(text == want, "the checker's copy of %s is not assets/layouts' (without its comments)" % file)
    for family, f in ck.FAMILIES.items():
        for i in range(2):
            m = ck.ttf_metrics(open(os.path.join("assets", "fonts", f["files"][i]), "rb").read())
            check(m[:5] == f["m"], "%s: its measures are %s in the file" % (family, m[:5]))
            check([m[5].get(cp, 0) for cp in range(32, 127)] == f["adv"][i], "%s (%d): its letters' widths differ from the file's" % (family, i))
    # the player's own sizes: a line of Atkinson at 20 px is 26 px high, its baseline 6 px up (LVGL's tiny_ttf)
    face = ck.Face("x", 400, ck.FAMILIES["atkinson"]["m"], ck.FAMILIES["atkinson"]["adv"][0], 543)
    check((face.lh(20), face.base(20), face.lh(22), face.lh(15)) == (26, 6, 28, 19), "Atkinson's line heights")
    check(face.width("0:00", 15) == 33 and face.width("", 15) == 0, "a text's width: %d" % face.width("0:00", 15))
    root = tempfile.mkdtemp(prefix="fathom-mockup-")
    try:
        themes = made_themes(root) + ["assets/themes/studio-mint.theme", "assets/themes/pixel-pastel.theme",
                                      "tests/data/themes/Layout Test", "tests/data/example-themes/Pocket Light", "tests/data/example-themes/Night Grid",
                                      "tests/data/example-themes/Dial"]
        for path in themes:
            for fonts in (None, "assets/fonts"):
                svg, notes = ck.mockup(path, fonts)
                if path.endswith(("Broken.theme", "TinyMaybe", "PopupWrong")):
                    check(svg is None and notes, "%s: a theme that can't be read has no mock-up" % path)
                    continue
                check(svg is not None, "%s: no mock-up: %s" % (path, notes))
                if svg is None:
                    continue
                try:
                    doc = xml.dom.minidom.parseString(svg.encode("utf-8"))
                except Exception as e:      # (whatever the parser says: the sheet must be well-formed)
                    check(False, "%s: its mock-up is not well-formed: %s" % (path, e))
                    continue
                screens = [n for n in doc.documentElement.childNodes if n.nodeName == "svg"]
                check(len(screens) == 10, "%s: %d pictures in its sheet, not 10" % (path, len(screens)))
                check("Lantern Weather" in svg and "Shuffle all songs" in svg and "Interface" in svg and "Now Playing, nothing playing" in svg,
                      "%s: its sheet's texts" % path)
                check(("@font-face" in svg) == (fonts is not None), "%s: the fonts embedded only when their folder is given" % path)
                refused = [n for n in notes if "is not used" in n]
                name = os.path.basename(path)
                check(bool(refused) == (name in ("Typo", "NoPic", "BigPic", "NotPng", "Heavy", "Newer", "Many")),
                      "%s: says a layout is not used? %s" % (path, refused))
        # pictures of the theme's are in the sheet once each; a layout's own measures show
        svg, _ = ck.mockup("tests/data/themes/Layout Test", None)
        check(svg.count("<image ") == 4 and svg.count('id="pic') == 4, "the test theme's four pictures, once each")
        check('font-size="34"' in svg and 'font-size="26"' in svg and 'font-size="17"' in svg, "the test theme's own text sizes")
        svg, _ = ck.mockup("tests/data/example-themes/Dial", None)
        check('y="4" width="308" height="31"' in svg, "Dial's selection: 31 px high, 4 px below the header")
        # Now Playing on the whole screen: no header over it (its title is the header's alone), its foot at 236
        svg, _ = ck.mockup(os.path.join(root, "Whole"), None)
        check("Playing · 3/12" not in svg and "‹ Albums" in svg and 'y="236" width="320" height="4"' in svg,
              "Whole: Now Playing drawn on the whole screen, the lists under the header")
        # the command writes NAME.svg beside the report
        out = os.path.join(root, "out")
        r = subprocess.run([sys.executable, os.path.join(HERE, "fathom_theme_check.py"), "--mockup", out, "tests/data/example-themes/Dial",
                            "assets/themes/studio-mint.theme"], capture_output=True)
        check(r.returncode == 0 and os.path.isfile(os.path.join(out, "Dial.svg")) and
              os.path.isfile(os.path.join(out, "studio-mint.svg")), "--mockup writes a sheet for each theme: %s" % r.stdout.decode()[-300:])
        # ...in Fathom's fonts, found by itself (assets/fonts here; fonts/ beside it in fathom-assets), or none if asked
        check("@font-face" in open(os.path.join(out, "Dial.svg"), encoding="utf-8").read(), "the command finds Fathom's fonts by itself")
        check(ck.fathoms_fonts() == os.path.normpath(os.path.join(HERE, "..", "..", "assets", "fonts")), "Fathom's fonts: the source's")
        r = subprocess.run([sys.executable, os.path.join(HERE, "fathom_theme_check.py"), "--mockup", out, "--no-fonts",
                            "tests/data/example-themes/Dial"], capture_output=True)
        check(r.returncode == 0 and "@font-face" not in open(os.path.join(out, "Dial.svg"), encoding="utf-8").read(),
              "--no-fonts: none embedded")
    finally:
        shutil.rmtree(root, ignore_errors=True)


def fit():
    """Texts that don't fit their design: each fault said once; Fathom's own themes have none."""
    with tempfile.TemporaryDirectory() as d:
        t = os.path.join(d, "Bad Fit")
        os.makedirs(t)
        shutil.copy("assets/themes/Shell/theme.ini", t)
        with open(os.path.join(t, "nowplaying.layout"), "w") as f:
            f.write("[layout]\nformat = 1\n"
                    "[text lab]\nx = 10\ny = 150\nw = 40\ntext = RANDOM REPEAT\nfont = 30\n"
                    "[text squeezed]\nx = 10\ny = 100\nw = 200\nh = 12\ntext = {state}\nfont = 30\n"
                    "[text wide]\nx = 200\ny = 170\ntext = {title}\nfont = 40\n"
                    "[text title]\nx = 10\ny = 10\nw = 300\ntext = {title}\nfont = 30\n"
                    "[text artist]\nx = 10\ny = 20\nw = 300\ntext = {artist}\nfont = 24\n")
        notes = [w for w in ck.check_theme(t)[1] if w.startswith("fit: ")]
        want = ['[text lab] says "RANDOM REPEAT"', "[text squeezed]: its letters reach out of its box",
                "[text wide]: \"Lantern Weather\" runs off the screen", "[text title] (\"Lantern Weather\") and [text artist]"]
        for w in want:
            check(sum(w in n for n in notes) == 1, "fit: %s, once? %s" % (w, notes))
        check(len(notes) == len(want), "fit: %d notes: %s" % (len(notes), notes))
    for t in sorted(os.listdir("assets/themes")):
        if os.path.isdir(os.path.join("assets/themes", t)):
            notes = [w for w in ck.check_theme(os.path.join("assets/themes", t))[1] if w.startswith("fit: ")]
            check(not notes, "fit: Fathom's %s: %s" % (t, notes))


def main():
    names()
    cases()
    theme_sizes()
    mockups()
    fit()
    fixed(sys.argv[1] if len(sys.argv) > 1 else None)
    if len(sys.argv) > 1:
        against_c(sys.argv[1])
    print("checker: %s" % ("%d failed" % fails if fails else "ok"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

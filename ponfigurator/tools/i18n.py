#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""i18n.py — the texts of ponfigurator's pages, for translation. The English text is the key.

  i18n.py extract                    write i18n/ponfigurator.pot: every text, where it is shown, a note where one helps
  i18n.py put CODE FILE              check FILE (the .pot with its msgstr lines filled in) and store it as i18n/CODE.po
  i18n.py update                     after `extract`: carry each i18n/CODE.po over to the new texts (a text that is gone is dropped,
                                     a new one is empty: the pages show it in English, marked as English)
  i18n.py check                      the .pot is what the sources and the installers' scripts say now, and each i18n/CODE.po fits it
  i18n.py build OUT.h                check, then the catalogues as the C header the program is built with
  i18n.py pseudo CODE FILE           a filled file for the tests: every text in capitals between brackets, its values in reverse order

Options before the command (the Makefile gives them: `make texts` runs extract and update): --about-js FILE (the firmware's About
page) · --script NAME=FILE (each installer: install.sh, g010sa.sh, pmg3000.sh) · --dir DIR (default: i18n).

WHERE THE TEXTS COME FROM (nothing is listed by hand):
  src/app.js     _("…") and N_("…")
  src/page.html  each text and aria-label, except under translate="no"
  src/*.c, *.h   the text of each message that reaches the pages: what is written into err, t->err, why, text and the plan's
                 words, a step of the progress bar (SINKS below), and every N_("…"). C_("…") is a console text. A text inside such a
                 message's arguments that is neither stops the extraction: it would be shown in English inside another language
  about.js, SOURCES.txt, README.md   the About page's words, as tools/about_gen.py reads them
  the installers' scripts   the texts of their planned steps, and their refusals (die 2, die 3) that hold no value, and what one says of itself

ONE KEY IS ONE SENTENCE or one label. A message of several sentences is several keys. A cause after a colon ("…: %s" at a
sentence's end) is a sentence of its own on the pages, so the key ends before it. Every value is %s, every number %d; a translation
may order them anew: %2$s.
Exit 0 done · 1 a text does not fit (each one is named) · 2 usage."""
import argparse
import gzip
import json
import os
import re
import sys
from html.parser import HTMLParser

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(HERE)
LANGS = {"ar": "Arabic", "it": "Italian", "ms": "Malay", "pt": "Portuguese (Portugal)", "ru": "Russian", "tr": "Turkish",
         "uk": "Ukrainian", "vi": "Vietnamese", "zh-cn": "Chinese (simplified)"}
SCRIPTS = ("install.sh", "g010sa.sh", "pmg3000.sh")
# the console's own files, and the simulated module of the tests
C_SKIP = ("main.c", "tr_sim.c")
# a call -> which of its arguments is the text. snprintf: only into the destinations of MSG
SINKS = {"bar_add": 2, "bar_after": 2, "bar_prepare": 0, "bar_start": 1, "W": 0, "ssh_errmsg": 2, "say_more": 2, "later_add": 3}
MSG = re.compile(r"^(err|t->err|g\.err|j->err|why|text|standing_w|&why|more|s|nb|w->(settings|way_back|way_back_first))$")
# a colon after these is a label's: what follows is its value, not a cause
LABELS = ("Now", "Next", "The way back (on the module, over SSH)", "The way back")
PLACE = {
    "about.c": "About, and the notice of a board not tested yet", "backup.c": "the backup: a message", "bar.c": "the progress box",
    "dialog.c": "the system's file dialog: a message", "engine.c": "connecting: a message", "gui.c": "a message at the button pressed",
    "install.c": "the installation: a step or a message", "jobs.c": "the progress box", "lang.c": "the pages' language: a message",
    "langfw.c": "a language built into the firmware file: a step or a message", "langfw.h": "Firmware file: what to do next",
    "net.c": "connecting: a message", "probe.c": "the module: a message", "ponf.h": "after another message",
    "rel_7z.c": "the release cannot be read: the cause", "rel_zip.c": "the release cannot be read: the cause",
    "release.c": "the release: a message", "seq.c": "the plan: a line, or a message", "setup.c": "Set up: a step or a message",
    "tr.c": "the connection: a message", "tr_menu.c": "the connection: a message", "tr_ssh.c": "the connection: a message", "util.c": "a message",
    "verdict.c": "The module: why it can or cannot be installed", "priv.c": "a message",
}
NOTES = {
    "image %d": "An image is one of the two firmware slots. This stands for %s in other sentences: one form that fits everywhere.",
    "%s — %s, %s, %s": "A line of the plan: what is written to · what · its size · how. Only the punctuation is yours.",
    "Step %d of %d · %s": "The last part is one of the steps' texts.",
    "Now:": "Before what the installer says of the module's state.", "Next:": "Before what the installer says to do.",
    "by %s": "How a region is written: the name of a program.",
    "%s (now %s)": "An image, and what it holds now.", "%s (now %s, with its settings)": "An image, and what it holds now.",
    "Holds": "A column's heading: what an image holds.", "set": "A setting that has a value.",
}


def fail(msgs):
    for m in msgs if isinstance(msgs, list) else [msgs]:
        print("i18n: " + m, file=sys.stderr)
    sys.exit(1)


def read(path):
    try:
        with open(path, encoding="utf-8") as f:
            return f.read()
    except OSError as e:
        fail("%s: %s" % (path, e.strerror))


# ---------------------------------------------------------------------------------------------------- a text's form
SPEC = re.compile(r"%(?:(\d+)\$)?[-+ #0]*(?:\*|\d+)?(?:\.(?:\*|\d+))?(?:hh|h|ll|l|z|j|t)?([diouxXcsp%])")


def canon(fmt):
    """a C format with every value as %s and every number as %d (image %c is a digit)"""
    def one(m):
        if m.group(2) == "%":
            return "%%"
        if m.group(2) in "diu" or (m.group(2) == "c" and fmt[:m.start()].endswith("image ")):
            return "%d"
        return "%s"
    return SPEC.sub(one, fmt)


def words(s):
    return bool(re.search(r"[^\W\d_]", re.sub(r"%(\d+\$)?[sd]", "", s)))


def pieces(fmt, sentences):
    """a message's format -> its keys: one per sentence, a cause after a colon left out"""
    out = []
    for line in canon(fmt).split("\n"):
        for p in re.split(r"(?<=[.!?]) (?=[A-Z%])", line):
            p = re.sub(r";\s*$", "", p.strip()).strip()
            stop = p.endswith(".") and not p.endswith("..")
            body = p[:-1] if stop else p
            label = next((x for x in LABELS if body.startswith(x + ":")), None)
            if label:
                out.append(label + ":")
                continue
            m = re.search(r"(: |(?<=[\w)]))((?:%s)+)$", body)
            if m and (m.group(1) or len(m.group(2)) >= 4):       # ": %s" · "word%s%s" (a cause that may be there)
                body, stop = body[:m.start()], True
                if words(body):
                    out.append(sentence(body, True))
                continue
            else:
                body = re.sub(r" (%s)(?:%s)+$", r" \1", body)     # (what follows on the next line)
            if not words(body) and " — " not in body:
                continue
            out.append(sentence(body, stop or sentences) if sentences else body + ("." if stop else ""))
    return out


def sentence(s, stop):
    """as app.js's sentence() shows it: its first letter up unless its first word is a name, a full stop"""
    if not re.search(r"[./\d_:%]|^(mtd|omng|sysupgrade)$", re.sub(r"[.:]$", "", s.split(" ")[0])):
        s = s[0].upper() + s[1:]
    return s if re.search(r"[.!?:]$", s) or not stop else s + "."


def norm(k):
    """two texts that differ only in the first letter's case or the final full stop are one"""
    k = re.sub(r"(?<!\.)\.$", "", k)
    return k[:1].lower() + k[1:]


# ---------------------------------------------------------------------------------------------------- C
def c_unescape(s):
    simple = {"n": "\n", "t": "\t", "r": "\r", '"': '"', "\\": "\\", "'": "'", "?": "?", "0": "\0"}
    return re.sub(r"\\(u[0-9a-fA-F]{4}|x[0-9a-fA-F]{1,2}|.)", lambda m: chr(int(m.group(1)[1:], 16)) if m.group(1)[0] in "ux"
                  else simple.get(m.group(1), m.group(1)), s, flags=re.S)


TOK = re.compile(r'\s+|//[^\n]*|/\*.*?\*/|"((?:[^"\\\n]|\\.)*)"|\'(?:[^\'\\\n]|\\.)*\'|[A-Za-z_]\w*|\d[\w.]*|->|\\\n|.', re.S)


def c_tokens(text):
    """(kind, text, line): str, id, op"""
    out, line = [], 1
    for m in TOK.finditer(text):
        t = m.group(0)
        if m.group(1) is not None:
            out.append(("str", c_unescape(m.group(1)), line))
        elif not (t.isspace() or t.startswith(("//", "/*")) or t == "\\\n"):
            out.append(("id" if re.match(r"[A-Za-z_]", t) else "op", t, line))
        line += t.count("\n")
    return out


def c_macros(files):
    """#define NAME "text" (or N_("text"), or another such name) -> its tokens"""
    out = {}
    for text in files.values():
        for m in re.finditer(r"^#define (\w+)[ \t]+((?:[^\n\\]|\\\n|\\.)*)", text, re.M):
            toks = c_tokens(m.group(2))
            if toks and any(t[0] == "str" for t in toks) and all(
                    t[0] == "str" or t[1] in ("N_", "(", ")") or re.fullmatch(r"[A-Z][A-Z0-9_]+", t[1]) for t in toks):
                out[m.group(1)] = toks
    return out


def expand(toks, macros, depth=0):
    out = []
    for t in toks:
        if t[0] == "id" and t[1] in macros and depth < 4:
            out += [(k, v, t[2]) for k, v, _ in expand(macros[t[1]], macros, depth + 1)]
        else:
            out.append(t)
    return out


def groups(toks):
    """a token run -> its texts: [(text, mark)], mark "N_", "C_" or None; neighbouring literals are one"""
    out, i, cur = [], 0, None
    while i < len(toks):
        k, v, _ = toks[i]
        if k == "id" and v in ("N_", "C_") and i + 1 < len(toks) and toks[i + 1][1] == "(":
            j, s = i + 2, ""
            while toks[j][1] != ")" or toks[j][0] == "str":
                if toks[j][0] == "str":
                    s += toks[j][1]
                j += 1
            out.append((s, v))
            cur, i = None, j + 1
            continue
        if k == "str":
            if cur is None:
                out.append((v, None))
                cur = len(out) - 1
            else:
                out[cur] = (out[cur][0] + v, None)
        else:
            cur = None
        i += 1
    return out


def uncompared(toks):
    """a token run without the calls that only compare (strcmp, strncmp)"""
    out, i = [], 0
    while i < len(toks):
        if toks[i][1] in ("strcmp", "strncmp"):
            depth, i = 1, i + 2
            while depth:
                depth += {"(": 1, ")": -1}.get(toks[i][1], 0) if toks[i][0] == "op" else 0
                i += 1
        else:
            out.append(toks[i])
            i += 1
    return out


def from_c(add, errors):
    src = os.path.join(TOP, "src")
    files = {n: read(os.path.join(src, n)) for n in sorted(os.listdir(src)) if n.endswith((".c", ".h"))}
    macros = c_macros(files)
    for name, text in files.items():
        if name in C_SKIP:
            continue
        code = re.sub(r"^#(?:include|define (?:N_|C_|say_more)\b)[^\n]*", "", text, flags=re.M)
        toks = expand(c_tokens(code), macros)
        where, seen = PLACE.get(name), set()
        i = 0
        while i < len(toks):
            k, v, line = toks[i]
            if k == "id" and i + 1 < len(toks) and toks[i + 1][1] == "(" and (v in SINKS or v in ("snprintf", "buf_printf", "buf_adds")):
                args, depth, j = [[]], 1, i + 2
                while j < len(toks) and depth:
                    t = toks[j]
                    if t[0] == "op" and t[1] in "([{":
                        depth += 1
                    elif t[0] == "op" and t[1] in ")]}":
                        depth -= 1
                    if depth == 1 and t[:2] == ("op", ","):
                        args.append([])
                    elif depth:
                        args[-1].append(t)
                    j += 1
                at = SINKS.get(v, 2 if v == "snprintf" else 1)
                dst = "".join(t[1] for t in args[0])
                if (v in SINKS or MSG.match(dst)) and len(args) > at:
                    only_marked = dst in ("s", "nb", "more", "text")     # (names other code uses, too)
                    label = v.startswith("bar_") or dst == "text"
                    texts = groups(args[at])
                    if dst == "text" and v == "snprintf":
                        errors += ["src/%s:%d: the text %r is neither N_() nor C_()" % (name, line, s) for s, mark in texts
                                   if mark is None and words(canon(s))]
                    for s, mark in texts:
                        if mark == "C_" or (only_marked and mark != "N_"):
                            continue
                        for p in pieces(s, not label):
                            add(p, where or name, name)
                    if not any(m == "C_" for _s, m in texts) and not only_marked:
                        for a in args[at + 1:]:
                            for s, mark in groups(uncompared(a)):
                                if mark is None and re.search(r"[A-Za-z]{3}", s) and s != "Peter-Pon":
                                    errors.append("src/%s:%d: the text %r inside a message's arguments is neither N_() nor C_()" % (name, line, s))
                    for a in args[at:]:
                        for s, mark in groups(a):
                            seen.add((s, line))
            if k == "id" and v == "N_" and i + 1 < len(toks) and toks[i + 1][1] == "(":
                s, _m = groups(toks[i:])[0]
                if not any(s == x and abs(line - ln) < 12 for x, ln in seen):
                    for p in pieces(s, bool(re.search(r"[.!?]$|: ?$", s)) or "\n" in s):
                        add(p, where or name, name)
            i += 1


# ---------------------------------------------------------------------------------------------------- the page
def from_js(add, errors):
    text = read(os.path.join(TOP, "src", "app.js"))
    lit = r'"((?:[^"\\\n]|\\.)*)"'
    where = "the pages"
    text = re.sub(r"(?m)^([ \t]*//)(?! where: )[^\n]*", r"\1", text)       # (a comment's example is no text)
    marks = [(m.start(), m.group(1)) for m in re.finditer(r"^[ \t]*// where: (.+)$", text, re.M)]
    for m in re.finditer(r"(?<![\w.$])(?:_|N_)\(\s*(" + lit + r"(?:\s*\+\s*" + lit + r")*)", text):
        for at, w in marks:
            if at < m.start():
                where = w
        add("".join(c_unescape(x) for x in re.findall(lit, m.group(1))), where, "app.js")
    for m in re.finditer(r"(?<![\w.$])_\(\s*" + lit + r"(?:\s*\+\s*" + lit + r")*\s*\+\s*[^\s\"]", text):
        errors.append("src/app.js:%d: a value is joined into the text of _(): use %%s" % (text.count("\n", 0, m.start()) + 1))


class Page(HTMLParser):
    VOID = {"meta", "link", "input", "br", "img", "path"}

    def __init__(self, add):
        super().__init__(convert_charrefs=True)
        self.add, self.stack, self.panel, self.head = add, [], "the pages", None

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if "data-panel" in a:
            self.panel = {"connect": "Connect", "module": "The module", "install": "Install", "setup": "Set up", "done": "Done",
                          "firmware": "Firmware file", "about": "About"}[a["data-panel"]]
        off = a.get("translate") == "no" or tag in ("script", "style", "title", "svg") or bool(self.stack and self.stack[-1][1])
        if not off and a.get("aria-label"):
            self.add(a["aria-label"], self.panel + " (for a screen reader)", "page.html")
        if tag not in self.VOID:
            self.stack.append((tag, off))

    def handle_startendtag(self, tag, attrs):
        pass

    def handle_endtag(self, tag):
        while self.stack and self.stack.pop()[0] != tag:
            pass
        if tag == "section":
            self.panel = "the pages"

    def handle_data(self, data):
        s = " ".join(data.split())
        if s and words(s) and self.stack and not self.stack[-1][1]:
            what = {"button": "a button", "label": "a field's name", "h2": "the title", "h3": "a heading", "dt": "a row's name",
                    "li": "a step's name"}.get(self.stack[-1][0])
            self.add(s, self.panel + (": " + what if what else ""), "page.html")


def from_about(add, about_js):
    sys.path.insert(0, HERE)
    import about_gen as g
    a = g.about_js(about_js)
    w = "About"
    what = g.readme_sentence(os.path.join(TOP, "README.md"))
    add("It " + what[len("ponfigurator "):] if what.startswith("ponfigurator ") else what, w, "README.md")
    for p in g.sources(os.path.join(TOP, "SOURCES.txt")):
        if p["role"]:
            add(p["role"], w + ": what a library is for", "SOURCES.txt")
    add(a["discord_words"], w + ": beside the link", "about.js")
    for c in a["credits"]:
        if re.search(r"(^|\s)[a-z]{3,}", c["name"]):               # (a phrase, not a name)
            add(c["name"], w + ": credits", "about.js")
        add(c["text"], w + ": credits", "about.js")
    for t in a["thanks"]:
        add(t["title"], w + ": thanks", "about.js")
        add(t["lead"], w + ": thanks, before the names", "about.js")


# ---------------------------------------------------------------------------------------------------- the installers' scripts
def sh_string(text, i):
    """the double-quoted string that starts at text[i] -> ([literal or (kind, name)], the index after it)"""
    out, lit, i = [], "", i + 1
    while text[i] != '"':
        c = text[i]
        if c == "\\" and text[i + 1] in '"\\$`':
            lit += text[i + 1]
            i += 2
        elif c == "`":
            fail("a script's text holds a `command`: %r" % text[i:i + 60])
        elif c == "$" and re.match(r"[A-Za-z_{(@*#?0-9]", text[i + 1]):
            out.append(lit)
            lit = ""
            m = re.compile(r"\w+").match(text, i + 1)
            if text[i + 1] in "({":
                close, depth, j = {"(": ")", "{": "}"}[text[i + 1]], 1, i + 2
                while depth:
                    if text[j] == "\\":
                        j += 1
                    elif text[j] == '"':
                        j = sh_string(text, j)[1] - 1
                    elif text[j] == text[i + 1]:
                        depth += 1
                    elif text[j] == close:
                        depth -= 1
                    j += 1
                name = re.match(r"\w+", text[i + 2:j])
                out.append(("$" + text[i + 1], name.group(0) if name else ""))
                i = j
            else:
                out.append(("$", m.group(0) if m else text[i + 1]))
                i = m.end() if m else i + 2
        else:
            lit += c
            i += 1
    return [x for x in out + [lit] if x != ""], i + 1


def sh_assigned(text, var):
    """every VAR="…" (or VAR=word) of the script, as sh_string's lists"""
    out = []
    for m in re.finditer(r'(?:^|[\s;{(])' + var + r'=("|[\w.-]*)', text, re.M):
        out.append(sh_string(text, m.end() - 1)[0] if m.group(1) == '"' else [m.group(1)] if m.group(1) else [])
    return out


def sh_key(parts):
    return "".join(p if isinstance(p, str) else "%s" for p in parts)


def from_scripts(add, paths):
    count = {}
    for name in SCRIPTS:
        path = paths[name]
        text = re.sub(r"^\s*#.*$", "", read(path), flags=re.M)
        steps, refusals = 0, 0
        keys = set()

        def step(key, w):
            if words(key):
                keys.add(key)
                add(key, w, name)
        for m in re.finditer(r'(?<![\w])(?:pp_st \w+|acc_plan (?:"[^"]*"|\w+)) (?=")', text):
            parts, _e = sh_string(text, m.end())
            forms = [parts]
            for n, p in enumerate(parts):
                if isinstance(p, tuple) and p[0] == "$":
                    vals = sh_assigned(text, p[1])
                    plain = [v for v in vals if all(isinstance(x, str) for x in v)]
                    if vals and len(plain) == len(vals) and any(v and v[0].startswith(" ") for v in vals):
                        forms = [f[:n] + ["".join(v)] + f[n + 1:] for f in forms for v in plain]    # (" with the settings", or nothing)
                    elif p[1].isupper():
                        for v in vals:
                            if " " in sh_key(v).strip() and words(sh_key(v)):
                                step(sh_key(v), "the plan: part of a step of %s" % name)
            for f in forms:
                step(sh_key(f), "the plan: a step of %s" % name)
        steps = len(keys)
        for m in re.finditer(r'(?<![\w])pp_region (?:"[^"]*"|\$?\w+) (?:"(?:[^"$]|\$\((?:[^()]|\([^()]*\))*\)|\$\w+)*") .*', text):
            for s in re.findall(r' "([a-zA-Z][^"$]* [^"$]*)"\)', m.group(0)):
                add(s, "the plan: what %s writes" % name, name)
        for m in re.finditer(r'(?<![\w])die [23] (?=")', text):
            parts, _e = sh_string(text, m.end())
            if all(isinstance(p, str) for p in parts):
                refusals += 1
                for p in pieces(sh_key(parts).replace("%", "%%"), True):
                    add(p, "%s refuses" % name, name)
        for m in re.finditer(r'^EXPERIMENTAL_TEXT=(?=")', text, re.M):
            for p in pieces(sh_key(sh_string(text, m.end())[0]).replace("%", "%%"), True):
                add(p, "%s: what it says of itself, above the plan" % name, name)
        if not steps or not refusals:
            fail("%s: %d planned steps and %d refusals were found: this reader no longer fits the script" % (path, steps, refusals))
        count[name] = (steps, refusals)
    return count


# ---------------------------------------------------------------------------------------------------- the .pot and .po files
def collect(a):
    keys, by, errors = [], {}, []

    def add(key, where, file):
        n = norm(key)
        e = by.get(n)
        if not e:
            e = by[n] = {"key": key, "where": [], "files": []}
            keys.append(e)
        elif key.endswith(".") and not e["key"].endswith("."):
            e["key"] = key
        if where not in e["where"]:
            e["where"].append(where)
        if file not in e["files"]:
            e["files"].append(file)
    page = Page(add)
    page.feed(read(os.path.join(TOP, "src", "page.html")))
    from_js(add, errors)
    from_c(add, errors)
    from_about(add, a.about_js)
    count = from_scripts(add, a.scripts)
    for k in NOTES:
        if norm(k) not in by:
            errors.append("tools/i18n.py NOTES: %r is no text any more" % k)
    if errors:
        fail(errors)
    return keys, count


def q(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


HEAD = """# ponfigurator — the texts of its pages, one entry each. Fill in the msgstr lines, change nothing else, and give the file to
#   make translation CODE=<one of: %s> FILE=<the file>
#
# %%s is a value (a name, a path, an address, or another of these texts), %%d a number. Keep each one; a sentence may take them
# in another order: %%1$s is the first, %%2$s the second. Where a number counts things, word the sentence so that any number fits.
# %%%% is a percent sign. An empty msgstr is shown in English.
# The menu names of the module's pages (System > Software …) are written as those pages show them in your language.
# Peter-Pon, ponfigurator, PLOAM, LOID, SSH, U-Boot, and what follows "ponfigurator" as a command stay as they are.
""" % " ".join(LANGS)


def write_po(path, keys, tr, code):
    out = [HEAD, 'msgid ""', 'msgstr ""', '"Content-Type: text/plain; charset=UTF-8\\n"']
    if code:
        out.append('"Language: %s\\n"' % code)
    for e in keys:
        out.append("")
        out.append("#. " + " · ".join(e["where"]))
        note = next((v for k, v in NOTES.items() if norm(k) == norm(e["key"])), None)
        if note:
            out.append("#. " + note)
        out.append("#: " + " ".join(e["files"]))
        out.append("msgid " + q(e["key"]))
        out.append("msgstr " + q(tr.get(norm(e["key"]), "")))
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")


def read_po(path):
    """[(msgid, msgstr, line)] without the header"""
    out, cur, field = [], None, None
    for n, line in enumerate(read(path).splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        m = re.fullmatch(r'(?:(msgid|msgstr) )?"((?:[^"\\]|\\.)*)"', line)
        if not m or (not m.group(1) and not field):
            fail("%s:%d: not a line of a .po file this tool reads: %s" % (path, n, line[:80]))
        if m.group(1) == "msgid":
            cur = ["", "", n]
            out.append(cur)
        if m.group(1):
            field = 0 if m.group(1) == "msgid" else 1
        if cur is None:
            fail("%s:%d: a msgstr without its msgid" % (path, n))
        cur[field] += c_unescape(m.group(2))
    return [tuple(e) for e in out if e[0]]


def places(s):
    """the placeholders of a text in their order: [(number, kind)], None when they are not well formed"""
    out, rest = [], re.sub(r"%%", "", s)
    found = re.findall(r"%(?:(\d+)\$)?([sd])", rest)
    if len(found) != rest.count("%"):
        return None
    if any(f[0] for f in found) and not all(f[0] for f in found):
        return None
    for n, (num, kind) in enumerate(found, 1):
        out.append((int(num) if num else n, kind))
    return out


COMMAND = re.compile(r"(?<=: |.\()(?:(?:ponfigurator|fw_setenv|sh|cat|sysupgrade|scp) |--)[^(—]*?(?=\.?$| \(| —| …|\))")


def same_commands(key, t):
    """the commands of a text stand in its translation as they are (app.js sets them apart by the same rule)"""
    plain = re.sub(r"%\d+\$", "%", t)
    return [c for c in COMMAND.findall(key) if c not in plain]


def fit(path, keys, final):
    """a filled file against the texts -> ({norm key: translation}, the untranslated), what does not fit named and refused"""
    by = {norm(e["key"]): e["key"] for e in keys}
    tr, bad = {}, []
    for key, t, line in read_po(path):
        at = "%s:%d: " % (path, line)
        if norm(key) not in by:
            bad.append(at + "%r is no text of the program any more%s" % (key, " (run: make texts)" if final else ""))
            continue
        if not t.strip():
            continue
        want, got = places(key), places(t)
        if got is None or sorted(got) != sorted(want):
            bad.append(at + "the values of %r and of its translation %r differ (each %%s and %%d must be there once)" % (key, t))
        elif same_commands(key, t):
            bad.append(at + "the command %r of %r is not in its translation as it is" % (same_commands(key, t)[0], key))
        elif "\n" in t or re.search("[\ue000-\ue003]", t):
            bad.append(at + "the translation of %r holds a line break or a character the pages use themselves" % key)
        elif re.search(r"[<>]", t) and not re.search(r"[<>]", key):
            bad.append(at + "the translation of %r holds < or >" % key)
        elif norm(key) in tr:
            bad.append(at + "%r is there twice" % key)
        else:
            tr[norm(key)] = t.strip()
    if bad:
        fail(bad)
    return tr, [e["key"] for e in keys if norm(e["key"]) not in tr]


def stored(a):
    return [c for c in LANGS if os.path.exists(os.path.join(a.dir, c + ".po"))]


def check(a, keys):
    pot = os.path.join(a.dir, "ponfigurator.pot")
    have = {norm(k): k for k, _t, _l in read_po(pot)}
    now = {norm(e["key"]): e for e in keys}
    bad = ["%s: %r matches nothing in %s any more" % (pot, k, "the sources and the installers' scripts") for n, k in have.items() if n not in now]
    bad += ["%s: %r is not in it yet (%s)" % (pot, e["key"], ", ".join(e["files"])) for n, e in now.items() if n not in have]
    if bad:
        fail(bad + ["run: make texts, and have the new texts translated"])
    out = {}
    for c in stored(a):
        tr, missing = fit(os.path.join(a.dir, c + ".po"), keys, True)
        out[c] = tr
        print("i18n: %s: %d of %d texts%s" % (c, len(tr), len(keys), "" if not missing else ", the others are shown in English"), file=sys.stderr)
    return out


def c_bytes(name, data):
    out = ["static const unsigned char %s[] = {" % name]
    for i in range(0, len(data), 24):
        out.append("\t" + ",".join(str(b) for b in data[i:i + 24]) + ",")
    return out + ["};"]


def pack(doc):
    return gzip.compress(json.dumps(doc, ensure_ascii=False, separators=(",", ":")).encode("utf-8"), 9, mtime=0)


def build(path, keys, cats):
    """the keys once, and each language's texts in the keys' order; the pages ask for both"""
    out = ["/* generated by tools/i18n.py: do not edit */"]
    rows = []
    for c, doc in [("keys", [e["key"] for e in keys])] + [(c, [t.get(norm(e["key"]), "") for e in keys]) for c, t in cats.items()]:
        n = "i18n_" + c.replace("-", "_")
        out += c_bytes(n, pack(doc))
        rows.append('\t{ "%s", %s, sizeof %s },' % (c, n, n))
    out += ["static const struct { const char *code; const unsigned char *gz; size_t n; } I18N[] = {"] + rows + ["\t{ NULL, NULL, 0 },", "};"]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


def pseudo(key):
    """the values in reverse order, the words in capitals between brackets, the commands as they are: an English word left in small ones was not translated"""
    want = places(key)
    n = [len(want)]

    def one(_m):
        n[0] -= 1
        num, kind = want[n[0]]
        return "%%%d$%s" % (num, kind)
    text = re.sub(r"%[sd]", one, key)
    kept = [re.sub("%s", r"%\\d+\\$s", re.escape(c)) for c in COMMAND.findall(key)] + [r"%\d+\$[sd]"]
    return "⟦" + "".join(p if i % 2 else p.upper() for i, p in enumerate(re.split("(" + "|".join(kept) + ")", text))) + "⟧"


def main():
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("--about-js", default="")
    ap.add_argument("--script", action="append", default=[])
    ap.add_argument("--dir", default=os.path.join(TOP, "i18n"))
    ap.add_argument("cmd", choices=("extract", "put", "update", "check", "build", "pseudo"))
    ap.add_argument("args", nargs="*")
    try:
        a = ap.parse_args()
    except SystemExit:
        a = None
    if not a or len(a.args) != {"put": 2, "pseudo": 2, "build": 1}.get(a.cmd, 0) or (a.cmd in ("put", "pseudo") and a.args[0] not in LANGS) \
            or not a.about_js:
        print(__doc__, file=sys.stderr)
        sys.exit(2)
    a.scripts = dict(s.partition("=")[::2] for s in a.script)
    if sorted(a.scripts) != sorted(SCRIPTS):
        print(__doc__, file=sys.stderr)
        sys.exit(2)
    keys, count = collect(a)
    pot = os.path.join(a.dir, "ponfigurator.pot")
    if a.cmd == "extract":
        os.makedirs(a.dir, exist_ok=True)
        write_po(pot, keys, {}, None)
        print("%s: %d texts, %d words" % (os.path.relpath(pot), len(keys), sum(len(e["key"].split()) for e in keys)))
        for n, (s, r) in count.items():
            print("  %s: %d step texts, %d refusals without values" % (n, s, r))
    elif a.cmd == "put":
        tr, missing = fit(a.args[1], keys, False)
        write_po(os.path.join(a.dir, a.args[0] + ".po"), keys, tr, a.args[0])
        print("%s: %d of %d texts%s" % (a.args[0], len(tr), len(keys), "" if not missing else "; still English:"))
        for k in missing:
            print("  " + k)
    elif a.cmd == "update":
        now = {norm(e["key"]) for e in keys}
        for c in stored(a):
            p = os.path.join(a.dir, c + ".po")
            tr = {norm(k): t for k, t, _l in read_po(p) if t}
            write_po(p, keys, tr, c)
            print("%s: %d texts dropped, %d to translate" % (c, len(set(tr) - now), len(now - set(tr))))
    elif a.cmd == "pseudo":
        write_po(a.args[1], keys, {norm(e["key"]): pseudo(e["key"]) for e in keys}, a.args[0])
    else:
        cats = check(a, keys)
        if a.cmd == "build":
            build(a.args[0], keys, cats)


if __name__ == "__main__":
    main()

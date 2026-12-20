#!/usr/bin/env python3
"""Keeps usr/share/pulsaros-welcome/ui/html-strings.js in step with the texts of ui/index.html.

xgettext cannot read HTML, so the static texts of index.html (translated at run time by translateDom() in app.js)
are listed as N_("...") in html-strings.js, which is only a source for extraction (the page never loads it).

    python3 po/check_html_strings.py          fail if html-strings.js is out of date
    python3 po/check_html_strings.py --write  regenerate it
"""
import json
import re
import sys
from html.parser import HTMLParser
from pathlib import Path

UI = Path(__file__).resolve().parent.parent / "usr/share/pulsaros-welcome/ui"
SKIP = {"MacOS", "Pulsar Windows", "Pulsar Store", "Pulsar Phone", "Sayri", "Open MacOS"}  # product names and links
KEY = lambda s: re.sub(r"\s+", " ", s).strip()


class Texts(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.texts, self.skip = [], 0

    def handle_starttag(self, tag, attrs):
        if tag in ("script", "style"):
            self.skip += 1
        for k, v in attrs:
            if k in ("title", "alt", "aria-label") and v:
                self.texts.append(KEY(v))

    def handle_endtag(self, tag):
        if tag in ("script", "style"):
            self.skip -= 1

    def handle_data(self, data):
        if not self.skip:
            self.texts.append(KEY(data))


def collect():
    html = (UI / "index.html").read_text(encoding="utf-8")
    html = re.sub(r"<!--.*?-->", "", html, flags=re.S)
    keys = []
    # sentences with inline tags: the whole inner HTML is the msgid
    def grab(m):
        keys.append(KEY(m.group(2)))
        return ""
    rest = re.sub(r"<(\w+)[^>]*\bdata-i18n-html\b[^>]*>(.*?)</\1>", grab, html, flags=re.S)
    p = Texts()
    p.feed(rest)
    keys += p.texts
    out = []
    for k in keys:
        if k and re.search(r"[A-Za-z]{2}", k) and not k.startswith("http") and k not in SKIP and k not in out:
            out.append(k)
    title = re.search(r"<title>(.*?)</title>", html, re.S)
    return out


def render(keys):
    lines = ["// Extraction source only (never loaded): the static texts of index.html, translated by translateDom().",
             "// Regenerate with: python3 po/check_html_strings.py --write", "const HTML_TEXTS = ["]
    lines += [f"  N_({json.dumps(k, ensure_ascii=False)})," for k in keys]
    lines += ["];", ""]
    return "\n".join(lines)


def main():
    want = render(collect())
    target = UI / "html-strings.js"
    if "--write" in sys.argv:
        target.write_text(want, encoding="utf-8")
        print(f"wrote {target.name} ({want.count('N_(')} texts)")
        return 0
    if not target.exists() or target.read_text(encoding="utf-8") != want:
        print("ui/html-strings.js is out of date: run python3 po/check_html_strings.py --write")
        return 1
    print("html-strings.js ok")
    return 0


sys.exit(main())

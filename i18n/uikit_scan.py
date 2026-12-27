"""String extraction for C++ applications built on uikit.

uikit widgets translate their text when they are created (Label("Open"), Button("Cancel"), ...), so there is no
marker in the source for xgettext to find. This scanner reads the widget calls, plus explicit tr()/trc()/ntr()/
message() calls, and also keeps any string literal that is already in the template (a string that was once
extracted stays while its literal is still somewhere in the sources).
"""
import re
from pathlib import Path

LIT = r'"((?:[^"\\]|\\.)*)"'
CALLS = ("Label Button FormRow FormSection FormCard Toggle Checkbox MenuItem SectionHeader TextField SearchField Popover "
         "SegmentedControl Toolbar Sidebar Banner Tile pickerRow toggleRow sliderRow infoRow actionRow linkRow row title "
         "tooltip placeholder setTitle setText setTooltip setPlaceholder setSubtitle subtitle caption alert confirm "
         "chooseFromList SidebarItem TabItem Card Heading Text header item section").split()
CALL_RE = re.compile(r'\b(?:' + "|".join(CALLS) + r')\s*\(\s*(?:[A-Za-z_:]+::\w+\s*,\s*)?(?:u8)?' + LIT)
TR_RE = re.compile(r'\b(?:uikit::)?(?:i18n::|l10n::)?(tr|message|uiText)\s*\(\s*(?:u8)?' + LIT)
TRC_RE = re.compile(r'\b(?:uikit::)?(?:i18n::)?trc\s*\(\s*' + LIT + r'\s*,\s*' + LIT)
NTR_RE = re.compile(r'\b(?:uikit::)?(?:i18n::)?ntr\s*\(\s*' + LIT + r'\s*,\s*' + LIT)
# system-settings search rows: SX(panel, section, title, description, keywords[, anchor]) and PX(panel, description, keywords).
# Section, title, description and keywords are translatable (the anchor is the English source text of a label).
SX_RE = re.compile(r'\bSXA?\s*\(\s*' + LIT + r'\s*,\s*' + LIT + r'\s*,\s*' + LIT + r'\s*,\s*' + LIT + r'\s*,\s*' + LIT)
PX_RE = re.compile(r'\bPX\s*\(\s*' + LIT + r'\s*,\s*' + LIT + r'\s*,\s*' + LIT)
ANY_LIT = re.compile(LIT)


def unesc(s):
    return re.sub(r'\\(x[0-9a-fA-F]{2}|u[0-9a-fA-F]{4}|.)',
                  lambda m: {'n': '\n', 't': '\t', '"': '"', '\\': '\\', "'": "'"}.get(m.group(1))
                  if len(m.group(1)) == 1 else chr(int(m.group(1)[1:], 16)), s)


def esc(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def translatable(s):
    if len(s) < 2 or not re.search(r'[A-Za-z]{2}', s):
        return False
    return not s.startswith(('/', '.', 'http', 'org.', 'io.', 'es.', 'file:')) and '::' not in s


def known_ids(pot):
    if not pot.exists():
        return set()
    t = pot.read_text(encoding="utf-8")
    ids = set()
    for m in re.finditer(r'^msgid ((?:".*"\n?)+)', t, re.M):
        ids.add(unesc("".join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1)))))
    ids.discard("")
    return ids


def write_pot(files, out, domain):
    pot = Path(files[0]).parents[0]
    known = set()
    for cand in Path(files[0]).parents:
        c = cand / "po" / f"{domain}.pot"
        if c.exists():
            known = known_ids(c)
            break
    refs = {}      # msgid -> [file:line]
    plurals = {}   # (singular, plural) -> refs
    ctxs = {}      # (ctx, msgid) -> refs
    for f in files:
        text = Path(f).read_text(encoding="utf-8", errors="ignore")
        rel = Path(f).name
        def line(pos): return text.count("\n", 0, pos) + 1
        for rx in (CALL_RE,):
            for m in rx.finditer(text):
                s = unesc(m.group(1))
                if translatable(s):
                    refs.setdefault(s, []).append(f"{rel}:{line(m.start())}")
        for m in TR_RE.finditer(text):
            s = unesc(m.group(2))
            if s:
                refs.setdefault(s, []).append(f"{rel}:{line(m.start())}")
        for rx, groups in ((SX_RE, (2, 3, 4, 5)), (PX_RE, (2, 3))):
            for m in rx.finditer(text):
                for g in groups:
                    t = unesc(m.group(g))
                    if t:
                        refs.setdefault(t, []).append(f"{rel}:{line(m.start())}")
        for m in TRC_RE.finditer(text):
            ctxs.setdefault((unesc(m.group(1)), unesc(m.group(2))), []).append(f"{rel}:{line(m.start())}")
        for m in NTR_RE.finditer(text):
            plurals.setdefault((unesc(m.group(1)), unesc(m.group(2))), []).append(f"{rel}:{line(m.start())}")
        for m in ANY_LIT.finditer(text):
            s = unesc(m.group(1))
            if s in known and s not in refs:
                refs.setdefault(s, []).append(f"{rel}:{line(m.start())}")
    for singular, plural in plurals:  # a plural pair is one entry: do not list its forms again as plain strings
        refs.pop(singular, None)
        refs.pop(plural, None)
    lines = ['msgid ""', 'msgstr ""', '"Content-Type: text/plain; charset=UTF-8\\n"', '']
    for s in sorted(refs):
        lines.append("#: " + " ".join(sorted(set(refs[s]))[:4]))
        lines += [f"msgid {esc(s)}", 'msgstr ""', ""]
    for (c, s), r in sorted(ctxs.items()):
        lines += ["#: " + " ".join(sorted(set(r))[:4]), f"msgctxt {esc(c)}", f"msgid {esc(s)}", 'msgstr ""', ""]
    for (s, p), r in sorted(plurals.items()):
        lines += ["#: " + " ".join(sorted(set(r))[:4]), f"msgid {esc(s)}", f"msgid_plural {esc(p)}",
                  'msgstr[0] ""', 'msgstr[1] ""', ""]
    Path(out).write_text("\n".join(lines), encoding="utf-8")

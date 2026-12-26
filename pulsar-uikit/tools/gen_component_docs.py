#!/usr/bin/env python3
"""Generates docs/components/<name>.md from include/uikit/widgets/*.hpp (doc comments + public builder API).

Usage: tools/gen_component_docs.py        (run from the repository root; commit the output)
"""
import re, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
out = root / 'docs' / 'components'; out.mkdir(parents=True, exist_ok=True)

def blocks(text):
    """Yield (kind, name, body) for top-level enums and classes."""
    for m in re.finditer(r'^(enum class|class|struct)\s+(\w+)[^;{]*\{', text, re.M):
        depth, i = 1, m.end()
        while depth and i < len(text):
            depth += (text[i] == '{') - (text[i] == '}'); i += 1
        yield m.group(1), m.group(2), text[m.end():i-1], text[:m.start()]

def doc_before(prefix):
    lines = prefix.rstrip().split('\n'); doc = []
    while lines and lines[-1].strip().startswith('///'):
        doc.insert(0, lines.pop().strip()[3:].strip())
    return ' '.join(doc)

def public_api(body):
    api, pending = [], []
    for line in body.split('\n'):
        s = line.strip()
        if s.startswith('///'): pending.append(s[3:].strip()); continue
        if s.startswith(('private:', 'protected:')): break
        if not s or s.startswith(('//', '#', 'public:')) or s in ('{', '}'): pending = []; continue
        if re.search(r'\boverride\b|^(static_assert|friend|return|:|if |for |\}|\[&\]|\[this\])', s) or '(' not in s or s.endswith(','): pending = []; continue
        s = re.sub(r'(\))(\s*const)?\s*(\{|:\s).*$', r'\1\2', s).rstrip(';').strip()
        api.append((s, ' '.join(pending))); pending = []
    return api

# Header stem -> example programs (docs/examples/<name>.cpp) shown at the end of the page.
EXAMPLES = {
    'label': ['label'], 'button': ['button'], 'toggle': ['toggle'], 'checkbox': ['checkbox'], 'slider': ['slider'],
    'progress_bar': ['progress_bar'], 'text_field': ['text_field'], 'segmented_control': ['segmented_control'],
    'menu': ['menu'], 'popover': ['popover'], 'scroll_view': ['scroll_view'], 'sidebar': ['sidebar'],
    'split_view': ['split_view'], 'toolbar': ['toolbar'], 'form': ['form'], 'image': ['image'],
    'appearance_settings': ['appearance_settings'],
}
examples = root / 'docs' / 'examples'

index = []
for hdr in sorted((root / 'include/uikit/widgets').glob('*.hpp')):
    text = hdr.read_text()
    parts = [f'# `{hdr.stem}`', '']
    # Gallery capture (tools/gallery-screenshots.sh): light, and dark for readers whose browser asks for it.
    if (root / 'docs' / 'images' / 'components' / f'{hdr.stem}.png').exists():
        parts += [f'<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/{hdr.stem}-dark.png">'
                  f'<img alt="{hdr.stem} in the UIKit Gallery" src="../images/components/{hdr.stem}.png"></picture>', '']
    parts += [f'Header: `#include <uikit/widgets/{hdr.name}>`', '']
    for kind, name, body, prefix in blocks(text):
        d = doc_before(prefix)
        if kind == 'enum class':
            parts += [f'## `{name}`', ''] + ([d, ''] if d else []) + ['| Value | Meaning |', '|---|---|']
            for v in re.finditer(r'^\s*(\w+)\s*(?:=[^,]*)?,?\s*(?:///<\s*(.*))?$', body, re.M):
                if v.group(1): parts.append(f'| `{v.group(1)}` | {v.group(2) or ""} |')
            parts.append('')
        elif name.endswith('View'):
            parts += [f'## `{name}` (the node)', ''] + ([d, ''] if d else [])
        else:
            parts += [f'## `{name}` (the builder you use in application code)', ''] + ([d, ''] if d else []) + ['```cpp']
            parts += [a for a, _ in public_api(body)] + ['```', '']
            notes = [(a, c) for a, c in public_api(body) if c]
            for a, c in notes: parts.append(f'- `{a.split("(")[0].split()[-1]}` — {c}')
            parts.append('')
    for ex in EXAMPLES.get(hdr.stem, []):
        src = examples / f'{ex}.cpp'
        if src.exists():
            shot = examples / 'screenshots' / f'{ex}.png'
            parts += ['## Example', ''] + ([f'![{ex} example](../examples/screenshots/{ex}.png)', ''] if shot.exists() else []) + [f'Complete program, built and screenshotted by `docs/examples/check.sh`: '
                      f'[`examples/{ex}.cpp`](../examples/{ex}.cpp)', '', '```cpp', src.read_text().rstrip(), '```', '']
    (out / f'{hdr.stem}.md').write_text('\n'.join(parts).rstrip() + '\n')
    index.append(hdr.stem)
extra = [('layout', 'Stacks, Spacer, Divider and every modifier', '../layout.md'),
         ('canvas', 'Canvas and Painter', '../drawing.md')]
(out / 'README.md').write_text('# Components\n\nOne page per widget header, generated from the headers by `tools/gen_component_docs.py` '
    '(API signatures, doc comments and a compiled example). Guides: [layout and modifiers](../layout.md), '
    '[custom drawing](../drawing.md), [events](../events.md).\n\n' +
    '\n'.join(f'- [{n}]({n}.md)' for n in index) + '\n')
print(len(index), 'component pages')

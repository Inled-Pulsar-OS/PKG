#!/usr/bin/env python3
"""Generates the raw FFI layer of the bindings from include/uikit/uikit_c.h, so they cannot drift from the header:

  * bindings/python/pulsar_uikit/_generated.py        (ctypes: enums, structs, callback types, function signatures)
  * bindings/rust/pulsar-uikit-sys/src/bindings.rs    (extern "C" declarations; replaces bindgen)

The header is deliberately simple C (no macros that declare things, no nested parentheses in prototypes), so a small
parser is enough and no libclang / bindgen is needed on the build machine.

    tools/gen_c_bindings.py          rewrite the files
    tools/gen_c_bindings.py --check  exit 1 if a file is out of date (used by ctest)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "include/uikit/uikit_c.h"

PRIMS = {  # C -> (ctypes, rust)
    "void": (None, "()"),
    "bool": ("C.c_bool", "bool"),
    "char": ("C.c_char", "c_char"),
    "int": ("C.c_int", "c_int"),
    "unsigned": ("C.c_uint", "c_uint"),
    "unsigned long": ("C.c_ulong", "c_ulong"),
    "int32_t": ("C.c_int32", "i32"),
    "uint16_t": ("C.c_uint16", "u16"),
    "uint32_t": ("C.c_uint32", "u32"),
    "uint64_t": ("C.c_uint64", "u64"),
    "size_t": ("C.c_size_t", "usize"),
    "float": ("C.c_float", "f32"),
    "double": ("C.c_double", "f64"),
}


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


class Header:
    def __init__(self):
        raw = HEADER.read_text()
        text = strip_comments(raw)
        self.defines = {m.group(1): int(m.group(2)) for m in re.finditer(r"^#define (UIKIT_C_ABI_VERSION_(?:MAJOR|MINOR)) (\d+)", text, re.M)}
        self.enums = []      # (name or None, [(member, value)])
        self.structs = []    # (name, [(ctype, name)])
        self.opaque = []     # names
        self.aliases = {}    # name -> primitive (UikitColor, UikitIcon)
        self.callbacks = []  # (name, ret, [(type, name)])
        self.functions = []  # (name, ret, [(type, name)])
        self._parse(text)

    @staticmethod
    def norm(t):
        t = re.sub(r"\s*\*\s*", "* ", t.strip()).strip()
        return re.sub(r"\s+", " ", t)

    def _members(self, body):
        out, nxt, seen = [], 0, {}
        for item in [i.strip() for i in body.split(",") if i.strip()]:
            if "=" in item:
                name, expr = [x.strip() for x in item.split("=", 1)]
                nxt = int(eval(expr, {"__builtins__": {}}, dict(seen)))
            else:
                name = item
            seen[name] = nxt
            out.append((name, nxt))
            nxt += 1
        return out

    def _split_args(self, args):
        args = " ".join(args.split())
        if args in ("", "void"):
            return []
        out = []
        for a in args.split(","):
            a = a.strip()
            m = re.match(r"^(.*?)([A-Za-z_]\w*)$", a)
            ty, name = self.norm(m.group(1)), m.group(2)
            out.append((ty, name))
        return out

    def _parse(self, t):
        for m in re.finditer(r"typedef enum (\w+)?\s*\{(.*?)\}\s*(\w+);", t, re.S):
            self.enums.append((m.group(3), self._members(m.group(2))))
        for m in re.finditer(r"(?<!typedef )(?<!\w)enum\s*\{(.*?)\};", t, re.S):
            self.enums.append((None, self._members(m.group(1))))
        for m in re.finditer(r"typedef struct (\w+)\s*\{(.*?)\}\s*(\w+);", t, re.S):
            fields = []
            for decl in [d.strip() for d in m.group(2).split(";") if d.strip()]:
                parts = [x.strip() for x in decl.split(",")]
                mm = re.match(r"^(.*?)([A-Za-z_]\w*)$", parts[0])
                base = self.norm(mm.group(1))
                fields.append((base, mm.group(2)))
                fields += [(base, nm) for nm in parts[1:]]
            self.structs.append((m.group(3), fields))
        for m in re.finditer(r"typedef struct (\w+) (\w+);", t):
            self.opaque.append(m.group(2))
        for m in re.finditer(r"typedef (uint\d+_t) (\w+);", t):
            self.aliases[m.group(2)] = m.group(1)
        for m in re.finditer(r"typedef ([\w\s\*]+?)\s*\(\*(\w+)\)\s*\((.*?)\);", t, re.S):
            self.callbacks.append((m.group(2), self.norm(m.group(1)), self._split_args(m.group(3))))
        for m in re.finditer(r"UIKIT_C_API\s+([\w\s\*]+?)\s*\b(uikit_\w+)\s*\((.*?)\)\s*;", t, re.S):
            self.functions.append((m.group(2), self.norm(m.group(1)), self._split_args(m.group(3))))

    # -- type analysis ---------------------------------------------------------------------------------------------
    def classify(self, ctype):
        """-> (kind, base, stars) with kind in prim|opaque|struct|enum|alias|callback|void|string."""
        t = re.sub(r"\bconst\b", "", ctype)
        stars = t.count("*")
        base = re.sub(r"\*", "", t).strip()
        base = re.sub(r"\s+", " ", base)
        enum_names = {n for n, _ in self.enums if n}
        if base in {n for n, _ in self.structs}:
            kind = "struct"
        elif base in self.opaque:
            kind = "opaque"
        elif base in enum_names:
            kind = "enum"
        elif base in self.aliases:
            kind = "alias"
        elif base in {n for n, _, _ in self.callbacks}:
            kind = "callback"
        elif base in PRIMS:
            kind = "prim"
        else:
            raise SystemExit(f"gen_c_bindings: unknown C type '{ctype}'")
        return kind, base, stars

    def py(self, ctype):
        kind, base, stars = self.classify(ctype)
        if base == "void" and stars == 0:
            return "None"
        if base == "void":
            return "C.c_void_p"
        if base == "char":
            return {1: "C.c_char_p", 2: "C.POINTER(C.c_char_p)"}[stars]
        if kind == "opaque":
            assert stars == 1
            return "C.c_void_p"
        inner = {"prim": lambda: PRIMS[base][0], "enum": lambda: "C.c_int", "alias": lambda: PRIMS[self.aliases[base]][0],
                 "callback": lambda: base, "struct": lambda: base}[kind]()
        for _ in range(stars):
            inner = f"C.POINTER({inner})"
        return inner

    def rs(self, ctype, ret=False):
        kind, base, stars = self.classify(ctype)
        if base == "void" and stars == 0:
            return "()"
        if base == "void":
            return "*mut c_void"
        if base == "char":
            return {1: "*const c_char", 2: "*const *const c_char"}[stars]
        const = "const" in ctype
        inner = {"prim": lambda: PRIMS[base][1], "enum": lambda: base, "alias": lambda: base, "callback": lambda: base,
                 "struct": lambda: base, "opaque": lambda: base}[kind]()
        for _ in range(stars):
            inner = f"*{'const' if const and kind != 'opaque' else 'mut'} {inner}"
        return inner


def common_prefix(names):
    parts = [n.split("_") for n in names]
    out = []
    for column in zip(*parts):
        if len(set(column)) != 1:
            break
        out.append(column[0])
    return "_".join(out) + "_" if out else ""


def py_output(h):
    o = ['"""Raw ctypes layer generated by tools/gen_c_bindings.py from include/uikit/uikit_c.h. Do not edit."""',
         "import ctypes as C", "from enum import IntEnum, IntFlag", "",
         f"ABI_MAJOR = {h.defines['UIKIT_C_ABI_VERSION_MAJOR']}", f"ABI_MINOR = {h.defines['UIKIT_C_ABI_VERSION_MINOR']}", ""]
    flags = {"UikitAxisFlags", "UikitModifiers"}
    for name, members in h.enums:
        if name == "UikitIconValue":
            continue
        if name is None:
            o += [f"{n} = {v}" for n, v in members]
            o.append("")
            continue
        cls = name[len("Uikit"):]
        pre = common_prefix([n for n, _ in members])
        o.append(f"class {cls}({'IntFlag' if name in flags else 'IntEnum'}):")
        for n, v in members:
            short = n[len(pre):] if len(members) > 1 else n
            o.append(f"    {short} = {v}")
        o.append("")
    for name, fields in h.structs:
        o.append(f"class {name}(C.Structure):")
        o.append("    _fields_ = [")
        for ty, fn in fields:
            o.append(f'        ("{fn}", {h.py(ty)}),')
        o.append("    ]")
        o.append("")
    for name, ret, args in h.callbacks:
        o.append(f"{name} = C.CFUNCTYPE({h.py(ret)}{''.join(', ' + h.py(t) for t, _ in args)})")
    o.append("")
    o.append("# name -> (restype, argtypes)")
    o.append("SIGNATURES = {")
    for name, ret, args in h.functions:
        o.append(f'    "{name}": ({h.py(ret)}, ({"".join(h.py(t) + ", " for t, _ in args)})),')
    o.append("}")
    o += ["", "", "def declare(lib: C.CDLL) -> None:",
          '    """Sets restype/argtypes of every function of the C API on a loaded library."""',
          "    for name, (restype, argtypes) in SIGNATURES.items():",
          "        fn = getattr(lib, name)", "        fn.restype = restype", "        fn.argtypes = list(argtypes)", ""]
    return "\n".join(o)


def rs_output(h):
    o = ["// Raw FFI layer generated by tools/gen_c_bindings.py from include/uikit/uikit_c.h. Do not edit.",
         "#![allow(non_camel_case_types, non_upper_case_globals, non_snake_case, missing_docs, clippy::all)]", "",
         "#[allow(unused_imports)]", "use core::ffi::{c_char, c_int, c_uint, c_ulong, c_void};", "",
         f"pub const UIKIT_C_ABI_VERSION_MAJOR: u32 = {h.defines['UIKIT_C_ABI_VERSION_MAJOR']};",
         f"pub const UIKIT_C_ABI_VERSION_MINOR: u32 = {h.defines['UIKIT_C_ABI_VERSION_MINOR']};",
         "pub const UIKIT_C_ABI_VERSION: u32 = (UIKIT_C_ABI_VERSION_MAJOR << 16) | UIKIT_C_ABI_VERSION_MINOR;", ""]
    for n in h.opaque:
        o += ["#[repr(C)]", f"pub struct {n} {{", "    _private: [u8; 0],", "}"]
    o.append("")
    for n, p in h.aliases.items():
        o.append(f"pub type {n} = {PRIMS[p][1]};")
    o.append("")
    for name, members in h.enums:
        if name == "UikitIconValue":
            continue
        if name is None:
            o += [f"pub const {n}: u32 = {v};" for n, v in members]
        else:
            o.append(f"pub type {name} = c_int;")
            o += [f"pub const {n}: {name} = {v};" for n, v in members]
        o.append("")
    for name, fields in h.structs:
        o += ["#[repr(C)]", "#[derive(Clone, Copy)]", f"pub struct {name} {{"]
        o += [f"    pub {fn}: {h.rs(ty)}," for ty, fn in fields]
        o += ["}", ""]
    for name, ret, args in h.callbacks:
        sig = ", ".join(f"{an}: {h.rs(t)}" for t, an in args)
        r = "" if ret == "void" else f" -> {h.rs(ret)}"
        o.append(f'pub type {name} = Option<unsafe extern "C" fn({sig}){r}>;')
    o += ["", 'unsafe extern "C" {']
    for name, ret, args in h.functions:
        sig = ", ".join(f"{('r#' + an) if an in ('type', 'fn', 'ref') else an}: {h.rs(t)}" for t, an in args)
        r = "" if ret == "void" else f" -> {h.rs(ret)}"
        o.append(f"    pub fn {name}({sig}){r};")
    o += ["}", ""]
    return "\n".join(o)


def main():
    h = Header()
    outs = {"bindings/python/pulsar_uikit/_generated.py": py_output(h), "bindings/rust/pulsar-uikit-sys/src/bindings.rs": rs_output(h)}
    bad = False
    for rel, content in outs.items():
        p = ROOT / rel
        if "--check" in sys.argv:
            if not p.exists() or p.read_text() != content:
                print(f"out of date: {rel}")
                bad = True
        else:
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(content)
    print(f"{len(h.functions)} functions, {len(h.enums)} enums, {len(h.structs)} structs, {len(h.callbacks)} callback types")
    sys.exit(1 if bad else 0)


main()

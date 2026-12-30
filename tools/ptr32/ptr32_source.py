#!/usr/bin/env python3
"""Step 1 of the 64-bit build: gives every pointer of the game 32 bits.

The game's structs mirror the PlayStation's memory (docs/MEMORY_MODEL.md), so a pointer stored in
them must stay 4 bytes on a 64-bit CPU. This script writes a copy of the sources in which each
pointer declarator `T *p` of game/ and include/ reads `T *__ptr32 p` (clang -fms-extensions). The
repository sources stay as they are and the 32-bit builds never see the copy. Lines keep their
numbers, so compiler messages match the originals.

    ptr32_source.py SRC_ROOT OUT_ROOT

It relies on the clang-format style of the tree: a pointer declarator is `type *name`, `(type *)`,
`type (*name)(...)` or `, *name` inside a declaration, while a product is always `a * b`. Whatever it
could miss is caught at compile time: mixing 4- and 8-byte pointer slots is an error, and the
sizeof/offsetof assertions pin the layouts.
"""
import os
import re
import sys

TOKEN = re.compile(
    r"""(?P<directive>(?:(?<=\n)|\A)[ \t]*\#(?:\\\r?\n|/\*.*?\*/|[^\n])*)
      |(?P<ws>(?:[ \t\r\n]|\\\n)+)
      |(?P<comment>//[^\n]*|/\*.*?\*/)
      |(?P<string>"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')
      |(?P<id>[A-Za-z_]\w*)
      |(?P<num>\.?\d(?:[eEpP][+-]|[\w.])*)
      |(?P<op>->|\+\+|--|<<=|>>=|&&|\|\||\#\#|[-+*/%&|^=<>!]=|<<|>>|\.\.\.|.)""",
    re.S | re.X,
)

ADDRESS_AS_INT = re.compile(r"(\((?:int|s32|u32)\))&(?=\w)")

NOT_TYPES = {
    "return", "case", "else", "do", "sizeof", "goto", "if", "while", "for", "switch", "defined", "in",
}
PTR = "__ptr32"


def tokenize(text):
    for m in TOKEN.finditer(text):
        yield m.lastgroup, m.group()


DEFINE = re.compile(r"([ \t]*\#[ \t]*define[ \t]+\w+(?:\([^)]*\))?)(.*)", re.S)


def transform(text):
    """Returns (text with ` __ptr32` after each `*` that declares a pointer, their number)."""
    toks = [list(t) for t in tokenize(text)]
    in_macros = 0
    for t in toks:
        define = DEFINE.fullmatch(t[1]) if t[0] == "directive" else None
        if define:
            body, n = transform(define[2])
            t[1] = define[1] + body
            in_macros += n
    code = [i for i, t in enumerate(toks) if t[0] not in ("ws", "comment", "directive")]
    stars = set()  # positions in `code` of the declarator stars
    depth = 0
    # Declaration being parsed: bracket depth at its start, or None.
    decl = [None]

    def tok(k):
        return toks[code[k]][1] if 0 <= k < len(code) else ""

    def kind(k):
        return toks[code[k]][0] if 0 <= k < len(code) else ""

    def spaced(k):
        """whitespace right before token k"""
        return code[k] > 0 and toks[code[k] - 1][0] in ("ws", "comment", "directive")

    for k in range(len(code)):
        t = tok(k)
        if t in "([{" and kind(k) == "op":
            depth += 1
            if t == "{":
                decl.append(None)
        elif t in ")]}" and kind(k) == "op":
            depth -= 1
            if t == "}" and len(decl) > 1:
                decl.pop()
        elif t == ";" and kind(k) == "op":
            decl[-1] = None
        elif t == "*":
            prev, nxt = tok(k - 1), tok(k + 1)
            tight = k + 1 < len(code) and not spaced(k + 1)
            is_type_word = kind(k - 1) == "id" and prev not in NOT_TYPES
            declares = False
            if k - 1 in stars and tight:
                declares = True  # T **p, T *(*p)
            elif is_type_word and spaced(k) and tight:
                declares = True  # T *p, (T *), T *(*p)
            elif prev == "}" and spaced(k) and tight and kind(k + 1) == "id" and tok(k + 2) in (";", ",", "["):
                declares = True  # struct { } *p;
            elif prev == ")" and nxt == ")":
                declares = True  # (__typeof__(x) *)
            elif prev == "(" and spaced(k - 1) and tight:
                # T (*p)(...), T (*p)[n], (T (*)(...)): a type word before the parenthesis
                before = tok(k - 2)
                if (kind(k - 2) == "id" and before not in NOT_TYPES) or (k - 2) in stars:
                    j = k + 1
                    while tok(j) == "*" or kind(j) == "id" or tok(j) in "[]" or kind(j) == "num":
                        j += 1
                    declares = tok(j) in (")", "(")
            elif prev == "(" and (k - 2) in stars and tight:
                declares = True  # void *(*fn)(...)
            elif prev == "," and decl[-1] == depth and tight:
                declares = True  # T *a, *b;
            if declares:
                stars.add(k)
                if decl[-1] is None:
                    decl[-1] = depth

    for k in stars:
        # The line continuation in macros and the line numbers stay as they are.
        toks[code[k]][1] = "*" + PTR + ("" if tok(k + 1) in ("*", ")", ",", "(") else " ")
    text = "".join(t[1] for t in toks)
    # An address stored as a number in a static initializer: only the 32-bit form is a constant.
    text = ADDRESS_AS_INT.sub(r"\1(void *__ptr32)&", text)
    return text, len(stars) + in_macros


# Pointer declarators of these trees become 32-bit; everything else is copied or read in place.
TREES = ("game", "include")
# Host-side headers and SDK headers that only the platform layer uses.
KEEP = ("include/platform/",)


def main():
    src, out = sys.argv[1:3]
    total = 0
    for tree in TREES:
        for folder, _, names in os.walk(os.path.join(src, tree)):
            for name in names:
                if not name.endswith((".c", ".h")):
                    continue
                path = os.path.join(folder, name)
                rel = os.path.relpath(path, src).replace(os.sep, "/")
                with open(path, encoding="utf-8", errors="surrogateescape", newline="") as f:
                    text = f.read()
                if not rel.startswith(KEEP):
                    text, n = transform(text)
                    total += n
                dst = os.path.join(out, rel)
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                try:
                    with open(dst, encoding="utf-8", errors="surrogateescape", newline="") as f:
                        if f.read() == text:
                            continue
                except OSError:
                    pass
                with open(dst, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
                    f.write(text)
    print(f"ptr32_source: {total} pointer declarators")


if __name__ == "__main__":
    main()

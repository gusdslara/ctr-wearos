#!/usr/bin/env python3
"""Step 2 of the 64-bit build: turns clang's `__ptr32` pointers into plain 32-bit integers.

    ptr32_ir.py [--checked] IN.ll OUT.ll

Clang parses `__ptr32` for every CPU, but the AArch64 backend cannot lower all of it (indirect
calls, memcpy and static initializers through such pointers stop the compiler). LLVM IR names those
pointers `ptr addrspace(270)`; here each one becomes an `i32` that is widened with `inttoptr` right
where memory is accessed, and only ordinary IR reaches the optimizer and the backend. The game lives
below 4 GiB (platform/native_lowmem.c), so no address loses bits.

Runs on clang's unoptimized output (-Xclang -disable-llvm-passes), which only uses a small part of
the IR; an instruction it does not know is an error, never a guess.

--checked calls `void ctr_ptr32_check(void *)` wherever a full pointer is narrowed, for the tests.
"""
import re
import sys

P = "ptr addrspace(270)"
NAME = re.compile(r'[%@](?:"[^"]*"|[-\w.$]+)')
NUMBER = re.compile(r"-?\d+")
WORD = re.compile(r"[a-z]\w*")
FLAGS = re.compile(r"(?:(?:inbounds|nuw|nusw|nneg|exact|disjoint|volatile|inrange\([^)]*\)) )*")
INT_ATTRS = {"noundef", "signext", "zeroext", "inreg", "returned"}
CHECK = "ctr_ptr32_check"


class Unsupported(Exception):
    pass


def close(s, i):
    """index after the bracket that closes the one at s[i]"""
    depth = 0
    while i < len(s):
        c = s[i]
        if c == '"':
            i = s.index('"', i + 1)
        elif c in "([{<":
            depth += 1
        elif c in ")]}>":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise Unsupported("unbalanced brackets")


def split(s):
    """splits at the top-level commas"""
    out, depth, start, i = [], 0, 0, 0
    while i < len(s):
        c = s[i]
        if c == '"':
            i = s.index('"', i + 1)
        elif c in "([{<":
            depth += 1
        elif c in ")]}>":
            depth -= 1
        elif c == "," and depth == 0:
            out.append(s[start:i].strip())
            start = i + 1
        i += 1
    tail = s[start:].strip()
    if tail or out:
        out.append(tail)
    return out


def type_end(s, i):
    """index after the type that starts at s[i]"""
    if s.startswith(P, i):
        return i + len(P)
    if s[i] in "[{<":
        return close(s, i)
    m = NAME.match(s, i) or WORD.match(s, i)
    if not m:
        raise Unsupported("type expected: " + s[i:i + 60])
    return m.end()


def value_end(s, i):
    """index after the value that starts at s[i]"""
    m = NAME.match(s, i) or NUMBER.match(s, i)
    if m:
        return m.end()
    if s[i] in "[{<":
        return close(s, i)
    m = WORD.match(s, i)
    if not m:
        raise Unsupported("value expected: " + s[i:i + 60])
    j = m.end()
    if m.group() in ("null", "undef", "poison", "zeroinitializer", "true", "false", "none"):
        return j
    k = s.find("(", j)  # constant expression: op flags (...)
    if k < 0:
        raise Unsupported("value expected: " + s[i:i + 60])
    return close(s, k)


def types(s):
    return s.replace(P, "i32")


def typed(s):
    """'TYPE VALUE' -> (type, value)"""
    e = type_end(s, 0)
    return s[:e], s[e:].strip()


def const_expr(v):
    """'op flags (body)' -> (op, flags, body) or None"""
    m = re.match(r"([a-z]+) ?((?:[a-z]+(?:\([^)]*\))? )*)\(", v)
    if not m or not v.endswith(")"):
        return None
    return m.group(1), m.group(2), v[m.end():-1]


def v32(v):
    """a value of type P as an i32 value"""
    if v == "null" or v == "zeroinitializer":
        return "0"
    if v in ("undef", "poison") or v[0] == "%":
        return v
    e = const_expr(v)
    if e:
        op, flags, body = e
        if op == "addrspacecast":
            return f"ptrtoint (ptr {plain(cast_source(body, 'ptr'))} to i32)"
        if op == "inttoptr":
            src, _ = body.rsplit(" to ", 1)
            t, x = typed(src)
            if t == "i32":
                return plain(x)
            if t == "i64":
                return str(int(x) & 0xFFFFFFFF) if NUMBER.fullmatch(x) else f"trunc (i64 {plain(x)} to i32)"
        if op == "getelementptr":
            return f"ptrtoint (ptr {gep64(flags, body)} to i32)"
    raise Unsupported("pointer value: " + v)


def cast_source(body, expected):
    src, _ = body.rsplit(" to ", 1)
    t, x = typed(src)
    if t != expected:
        raise Unsupported("cast from " + t)
    return x


def gep64(flags, body):
    parts = split(body)
    t, base = typed(parts[1])
    base = v64(base) if t == P else plain(base)
    return f"getelementptr {flags}({types(parts[0])}, ptr {base}, {', '.join(parts[2:])})"


def v64(v):
    """a constant of type P as a ptr constant"""
    e = const_expr(v)
    if e and e[0] == "addrspacecast":
        return plain(cast_source(e[2], "ptr"))
    if e and e[0] == "getelementptr":
        return gep64(e[1], e[2])
    x = v32(v)
    return "null" if x == "0" else f"inttoptr (i32 {x} to ptr)"


def plain(v):
    """a value of any other type, with the P constants inside it rewritten"""
    if P not in v:
        return v
    if v[0] in "[{<":
        opening = 2 if v[:2] in ("<{",) else 1
        body = v[opening:-opening]
        return v[:opening] + " " + ", ".join(element(x) for x in split(body)) + " " + v[-opening:]
    e = const_expr(v)
    if e:
        op, flags, body = e
        if op == "addrspacecast":
            return v64(cast_source(body, P))
        if op == "getelementptr":
            return gep64(flags, body)
        if op in ("ptrtoint", "inttoptr", "trunc", "bitcast"):
            src, to = body.rsplit(" to ", 1)
            t, x = typed(src)
            if op == "ptrtoint" and t == P:
                if to == "i32":
                    return v32(x)
                x64 = v64(x)
                return "0" if x64 == "null" else f"ptrtoint (ptr {x64} to {to})"
            return f"{op} ({t} {plain(x)} to {to})"
        if op in ("add", "sub", "xor", "icmp"):
            return f"{op} {flags}({', '.join(element(x) for x in split(body))})"
    raise Unsupported("constant: " + v[:200])


def element(s):
    t, x = typed(s)
    return f"i32 {v32(x)}" if t == P else f"{types(t)} {plain(x)}"


class Rewriter:
    def __init__(self, checked):
        self.checked = checked
        self.temp = 0
        self.out = []
        self.declared = set()

    def emit(self, s):
        self.out.append("  " + s)

    def new(self):
        self.temp += 1
        return f"%p32.{self.temp}"

    def pointer(self, t, v):
        """operand of a memory access or call as a `ptr` value"""
        if t != P:
            return plain(v)
        if v[0] != "%":
            return v64(v)
        n = self.new()
        self.emit(f"{n} = inttoptr i32 {v} to ptr")
        return n

    def argument(self, a, as_pointer):
        t_end = type_end(a, 0)
        t, rest = a[:t_end], a[t_end:].strip()
        attrs = []
        while True:  # attributes come before the value
            m = re.match(r"(noundef|signext|zeroext|inreg|returned|nonnull|noalias|nocapture|readonly|writeonly|captures\([^)]*\)"
                         r"|align \d+|dereferenceable(?:_or_null)?\(\d+\)|(?:byval|sret|elementtype)\(.*?\)) ", rest)
            if not m:
                break
            attrs.append(m.group(1))
            rest = rest[m.end():]
        if t != P:
            return " ".join([types(t)] + [types(x) for x in attrs] + [plain(rest)])
        if as_pointer:
            return " ".join(["ptr"] + attrs + [self.pointer(P, rest)])
        return " ".join(["i32"] + [x for x in attrs if x in INT_ATTRS] + [v32(rest)])

    def call(self, dest, body, tail):
        m = re.match(r"((?:tail |musttail |notail )?call )((?:fast |nnan |ninf |nsz |arcp |contract |afn |reassoc )*)(addrspace\(270\) )?"
                     r"((?:(?:noundef|signext|zeroext|nonnull|noalias|inreg|align \d+|dereferenceable(?:_or_null)?\(\d+\)) )*)", body)
        if not m:
            raise Unsupported(body)
        kind, fast, indirect, ret_attrs = m.group(1), m.group(2), m.group(3), m.group(4)
        i = m.end()
        e = type_end(body, i)
        ret = body[i:e]
        i = e + 1
        variadic = False
        fnty = ""
        if body[i] == "(":  # full function type, written for variadic callees
            j = close(body, i)
            fnty = types(body[i:j]) + " "
            variadic = "..." in fnty
            i = j + 1
        if body.startswith("asm ", i):
            raise Unsupported("inline asm with a 32-bit pointer")
        e = value_end_callee(body, i)
        callee = body[i:e]
        j = close(body, e)
        args, attrs = body[e + 1:j - 1], body[j:]
        intrinsic = callee.startswith("@llvm.mem")
        if intrinsic:
            callee = callee.replace(".p270", ".p0")
        elif callee.startswith("@llvm.") and P in args and not callee.startswith("@llvm.lifetime"):
            raise Unsupported("intrinsic " + callee)
        fixed = len(split(fnty.strip()[1:-1])) - 1 if variadic else 0
        new_args = [self.argument(a, intrinsic or (variadic and k >= fixed)) for k, a in enumerate(split(args)) if a]
        if indirect:
            callee = self.pointer(P, callee)
        if ret == P:
            ret_attrs = "".join(a + " " for a in ret_attrs.split() if a in INT_ATTRS)
        self.emit(f"{dest}{kind}{fast}{ret_attrs}{types(ret)} {fnty}{callee}({', '.join(new_args)}){attrs}{tail}")

    def narrow(self, dest, v, tail):
        """full pointer -> 32 bits"""
        if self.checked and v[0] == "%":
            self.emit(f"call void @{CHECK}(ptr {v}){tail}")
        self.emit(f"{dest}ptrtoint ptr {plain(v)} to i32{tail}")

    def instruction(self, line):
        s = line.strip()
        dest = ""
        m = re.match(r'(%(?:"[^"]*"|[-\w.$]+) = )', s)
        if m:
            dest, s = m.group(1), s[m.end():]
        # metadata after the last operand: ", !dbg !1, !tbaa !2"
        m = re.search(r"(?:, ![a-z][\w.]* !\w+)+$", s)
        tail = m.group() if m else ""
        body = s[:len(s) - len(tail)]
        op = WORD.match(body).group()

        if op in ("call", "tail", "musttail", "notail"):
            return self.call(dest, body, tail)
        if op == "load":
            m = re.match(r"load (atomic )?(volatile )?", body)
            parts = split(body[m.end():])
            t, v = typed(parts[1])
            rest = "".join(", " + x for x in parts[2:])
            p = self.pointer(t, v)
            return self.emit(f"{dest}{m.group()}{types(parts[0])}, ptr {p}{rest}{tail}")
        if op == "store":
            m = re.match(r"store (atomic )?(volatile )?", body)
            parts = split(body[m.end():])
            t, v = typed(parts[1])
            rest = "".join(", " + x for x in parts[2:])
            p = self.pointer(t, v)
            return self.emit(f"{m.group()}{element(parts[0])}, ptr {p}{rest}{tail}")
        if op == "getelementptr":
            flags = FLAGS.match(body, len("getelementptr ")).group()
            parts = split(body[len("getelementptr ") + len(flags):])
            t, v = typed(parts[1])
            rest = "".join(", " + element(x) for x in parts[2:])
            if t != P:
                return self.emit(f"{dest}getelementptr {flags}{types(parts[0])}, ptr {plain(v)}{rest}{tail}")
            p, n = self.pointer(t, v), self.new()
            self.emit(f"{n} = getelementptr {flags}{types(parts[0])}, ptr {p}{rest}{tail}")
            return self.emit(f"{dest}ptrtoint ptr {n} to i32{tail}")
        if op in ("addrspacecast", "ptrtoint", "inttoptr"):
            src, to = body[len(op) + 1:].rsplit(" to ", 1)
            t, v = typed(src)
            if op == "addrspacecast" and to == P and t == "ptr":
                return self.narrow(dest, v, tail)
            if op == "ptrtoint" and t == "ptr" and to == "i32":
                return self.narrow(dest, v, tail)
            if op == "addrspacecast" and t == P and to == "ptr":
                return self.emit(f"{dest}inttoptr i32 {v32(v)} to ptr{tail}")
            if op == "ptrtoint" and t == P:
                how = {"i64": "zext", "i16": "trunc", "i8": "trunc"}.get(to)
                if to == "i32":
                    return self.emit(f"{dest}add i32 {v32(v)}, 0{tail}")
                if how:
                    return self.emit(f"{dest}{how} i32 {v32(v)} to {to}{tail}")
            if op == "inttoptr" and to == P:
                if t == "i32":
                    return self.emit(f"{dest}add i32 {plain(v)}, 0{tail}")
                if t == "i64":
                    return self.emit(f"{dest}trunc i64 {plain(v)} to i32{tail}")
            if P not in body:
                return self.out.append(line)
            raise Unsupported(body)
        if op == "icmp":
            m = re.match(r"icmp (?:samesign )?\w+ ", body)
            a, b = split(body[m.end():])
            t, a = typed(a)
            if t != P:
                raise Unsupported(body)
            return self.emit(f"{dest}{m.group()}i32 {v32(a)}, {v32(b)}{tail}")
        if op == "phi":
            e = type_end(body, 4)
            pairs = []
            for x in split(body[e:].strip()):
                v, label = split(x[1:-1])
                pairs.append(f"[ {v32(v) if body[4:e] == P else plain(v)}, {label} ]")
            return self.emit(f"{dest}phi {types(body[4:e])} {', '.join(pairs)}{tail}")
        if op == "ret":
            return self.emit(f"ret {element(body[4:])}{tail}")
        if op in ("select", "insertvalue", "extractvalue", "freeze"):
            parts = split(body[len(op) + 1:])
            new = [x if NUMBER.fullmatch(x) else element(x) for x in parts]
            return self.emit(f"{dest}{op} {', '.join(new)}{tail}")
        if op == "alloca":
            return self.emit(f"{dest}{types(body)}{tail}")
        raise Unsupported(body)

    def signature(self, line):
        """define/declare: P parameters and results become i32"""
        if line.startswith("declare") and "@llvm.mem" in line:
            line = line.replace(".p270", ".p0").replace(P, "ptr")
            name = NAME.search(line, line.index("@")).group()
            if name in self.declared:
                return
            self.declared.add(name)
            self.out.append(line)
            return
        # Attributes that only exist for pointers, in front of or after the type.
        line = re.sub(r"((?:nonnull |noalias |align \d+ |dereferenceable(?:_or_null)?\(\d+\) )+)(noundef )?" + re.escape(P), lambda m: (m.group(2) or "") + P, line)
        line = re.sub(re.escape(P) + r"((?: noundef| nonnull| noalias| align \d+| dereferenceable(?:_or_null)?\(\d+\)| nocapture)+)",
                      lambda m: P + (" noundef" if "noundef" in m.group(1) else ""), line)
        self.out.append(types(line))

    def global_(self, line):
        m = re.match(r'(@(?:"[^"]*"|[-\w.$]+) = .*?\b(?:global|constant) )', line)
        if not m:
            raise Unsupported(line[:200])
        parts = split(line[m.end():])
        first = parts[0]
        e = type_end(first, 0)
        if e == len(first):  # external: no initializer
            self.out.append(types(line))
            return
        self.out.append(m.group(1) + ", ".join([element(first)] + parts[1:]))

    def run(self, lines):
        for number, line in enumerate(lines, 1):
            line = line.rstrip("\n")
            narrows = self.checked and " = ptrtoint ptr %" in line and " to i32" in line
            if line.startswith("declare") and "@llvm.mem" in line:
                self.signature(line)
                continue
            if "addrspace(270)" not in line and not narrows:
                self.out.append(line)
                continue
            try:
                if line.startswith(("define", "declare")):
                    self.signature(line)
                elif line.startswith("@"):
                    self.global_(line)
                elif line.startswith("%"):  # %struct.X = type { ... }
                    self.out.append(types(line))
                elif line.startswith("  "):
                    self.instruction(line)
                else:
                    raise Unsupported(line[:200])
            except (Unsupported, ValueError, IndexError) as error:
                raise SystemExit(f"ptr32_ir: line {number}: {error}\n  {line[:400]}")
        if self.checked and not any(CHECK + "(ptr" in x and x.startswith(("declare", "define")) for x in self.out):
            self.out.append(f"declare void @{CHECK}(ptr)")
        return "\n".join(self.out) + "\n"


def value_end_callee(s, i):
    m = NAME.match(s, i)
    return m.end() if m else value_end(s, i)


def main():
    args = sys.argv[1:]
    checked = "--checked" in args
    src, dst = [a for a in args if a != "--checked"]
    with open(src, encoding="utf-8") as f:
        text = Rewriter(checked).run(f)
    if "addrspace(270)" in text:
        raise SystemExit("ptr32_ir: a 32-bit pointer was left behind")
    with open(dst, "w", encoding="utf-8") as f:
        f.write(text)


if __name__ == "__main__":
    main()

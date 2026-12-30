#!/usr/bin/env python3
"""Step 3 of the 64-bit build: 32-bit addresses in static data.

    ptr32_asm.py IN.s OUT.s

`.word symbol` needs a 32-bit absolute relocation, which a 64-bit shared library cannot have. It
becomes `symbol - .` plus an entry in the section ctr_ptr32; platform/native_ptr32.c turns both into
the address when the library is loaded. Data holding such pointers moves to a writable section.
"""
import re
import sys

WORD = re.compile(r"\s*\.(?:word|long)\s+([A-Za-z_.$][\w.$]*(?:[+-]\d+)?)\s*(?:[#/@].*)?$")
SECTION = re.compile(r"\s*\.(?:section\s+(\"?[\w.$]+\"?)|(text|data|bss)\b)")


def main():
    src, dst = sys.argv[1:]
    out, table = [], []
    section = ".text"
    count = 0
    with open(src, encoding="utf-8") as f:
        for line in f:
            m = SECTION.match(line)
            if m:
                section = (m.group(1) or "." + m.group(2)).strip('"')
                if section.startswith(".data.rel.ro"):
                    line = '\t.section\t.data.ctr_ptr32,"aw",@progbits\n'
                    section = ".data"
            elif not section.startswith(".debug") and ("word" in line or "long" in line):
                m = WORD.match(line)
                if m:
                    if not section.startswith(".data"):
                        raise SystemExit(f"ptr32_asm: address in read-only section {section}: {line}")
                    out.append(f".Lptr32.{count}:\n\t.long\t{m.group(1)}-.Lptr32.{count}\n")
                    table.append(f"\t.long\t.Lptr32.{count}-.\n")
                    count += 1
                    continue
            out.append(line)
    # R: only the constructor refers to it, by its limits, which --gc-sections does not count as a use
    out.append('\t.section\tctr_ptr32,"aR",@progbits\n\t.p2align\t2\n')
    out += table
    with open(dst, "w", encoding="utf-8") as f:
        f.writelines(out)
    print(f"ptr32_asm: {count} pointers in static data")


if __name__ == "__main__":
    main()

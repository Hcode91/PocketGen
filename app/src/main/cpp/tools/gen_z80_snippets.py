#!/usr/bin/env python3
"""
Generates cpp/recomp/z80_snippets.inc from cpp/z80/z80.c.

The recompiler emits, for every Z80 instruction it translates, the exact
statements the interpreter would run for that opcode, with the instruction's
operands baked in as constants. Taking the statements straight from the
interpreter source keeps the two in lockstep: anything the recompiled code does
is, by construction, what the interpreter does.

Operand reads are rewritten into placeholders the recompiler fills in:
  {B<n>}  byte at operand offset n           (was nextb(z))
  {W<n>}  little-endian word at offset n     (was nextw(z))
  {D<n>}  signed displacement at offset n    (was the IZD macro)
and the three helpers that read operands themselves (cond_jump, cond_call,
cond_jr) become pg_* versions that take the operand as an argument.

Run from the repository root:  python3 app/src/main/cpp/tools/gen_z80_snippets.py
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "z80", "z80.c")
OUT = os.path.join(HERE, "..", "recomp", "z80_snippets.inc")


def function_body(src, signature):
    i = src.index(signature + " {")
    i = src.index("{", i)
    depth = 0
    for j in range(i, len(src)):
        if src[j] == "{":
            depth += 1
        elif src[j] == "}":
            depth -= 1
            if depth == 0:
                return src[i + 1:j]
    raise ValueError(signature)


def switch_cases(body):
    """Return {opcode: statements} for the first top-level `switch (opcode)`."""
    s = body.index("switch (opcode)")
    s = body.index("{", s)
    depth = 0
    for e in range(s, len(body)):
        if body[e] == "{":
            depth += 1
        elif body[e] == "}":
            depth -= 1
            if depth == 0:
                break
    block = body[s + 1:e]

    # Split on case labels that sit at the switch's own nesting level.
    cases = {}
    pending = []
    current = None
    buf = []
    depth = 0
    pos = 0
    label_re = re.compile(r"\s*(case\s+0x([0-9A-Fa-f]{2})\s*:|default\s*:)")
    while pos < len(block):
        if depth == 0:
            m = label_re.match(block, pos)
            if m:
                if current is not None and "".join(buf).strip():
                    for op in current:
                        cases[op] = "".join(buf)
                    current = None
                    buf = []
                if current is None:
                    current = []
                if m.group(2):
                    current.append(int(m.group(2), 16))
                else:
                    current.append("default")
                pos = m.end()
                continue
        ch = block[pos]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
        buf.append(ch)
        pos += 1
    if current is not None:
        for op in current:
            cases[op] = "".join(buf)
    return cases


def strip_break(stmts):
    """Turn a case body into a plain statement block: the case's final `break;`
    (possibly after a closing brace) is removed; comments are dropped."""
    s = re.sub(r"//[^\n]*", "", stmts)
    s = s.strip()
    s = re.sub(r"break\s*;\s*$", "", s).strip()
    if "break" in s:
        raise ValueError("unexpected break inside case body: " + s)
    return s


TOKEN = re.compile(r"nextb\(z\)|nextw\(z\)|IZD|cond_jump\(z,|cond_call\(z,|cond_jr\(z,")


def templatize(stmt):
    """Replace operand reads with placeholders. Returns (template, nbytes)."""
    out = []
    off = 0
    pos = 0
    for m in TOKEN.finditer(stmt):
        out.append(stmt[pos:m.start()])
        t = m.group(0)
        if t == "nextb(z)":
            out.append("{B%d}" % off)
            off += 1
        elif t == "nextw(z)":
            out.append("{W%d}" % off)
            off += 2
        elif t == "IZD":
            out.append("displace(z, *iz, {D%d})" % off)
            off += 1
        elif t == "cond_jump(z,":
            out.append("pg_cond_jump(z, {W%d}," % off)
            off += 2
        elif t == "cond_call(z,":
            out.append("pg_cond_call(z, {W%d}," % off)
            off += 2
        elif t == "cond_jr(z,":
            out.append("pg_cond_jr(z, {D%d}," % off)
            off += 1
        pos = m.end()
    out.append(stmt[pos:])
    return "".join(out), off


def c_string(s):
    s = " ".join(s.split())
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def emit_table(name, cases, skip=()):
    rows = []
    lens = []
    for op in range(256):
        if op in skip or op not in cases:
            rows.append("NULL")
            lens.append("0")
            continue
        tpl, n = templatize(strip_break(cases[op]))
        rows.append(c_string(tpl))
        lens.append(str(n))
    lines = ["static const char *const %s[256] = {" % name]
    for op, r in enumerate(rows):
        lines.append("  /* %02X */ %s," % (op, r))
    lines.append("};")
    lines.append("static const uint8_t %s_operands[256] = {%s};" % (name, ", ".join(lens)))
    return "\n".join(lines)


def main():
    src = open(SRC).read()
    main_cases = switch_cases(function_body(src, "void exec_opcode(z80* const z, uint8_t opcode)"))
    ed_cases = switch_cases(function_body(src, "void exec_opcode_ed(z80* const z, uint8_t opcode)"))
    ddfd_cases = switch_cases(function_body(src, "void exec_opcode_ddfd(z80* const z, uint8_t opcode, uint16_t* const iz)"))

    parts = [
        "// Generated by tools/gen_z80_snippets.py from z80/z80.c. Do not edit.",
        "// NULL entries: prefix bytes (main table), undefined opcodes (ED table),",
        "// or 'behaves as the unprefixed opcode' (DD/FD table).",
        emit_table("pg_snip_main", main_cases, skip=(0xCB, 0xED, 0xDD, 0xFD)),
        emit_table("pg_snip_ed", ed_cases),
        emit_table("pg_snip_ddfd", ddfd_cases, skip=(0xCB,)),
        "",
    ]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, "w").write("\n".join(parts))
    print("wrote", OUT)


if __name__ == "__main__":
    sys.exit(main())

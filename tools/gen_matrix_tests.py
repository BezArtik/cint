#!/usr/bin/env python3
from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import shutil
from typing import Any


@dataclass(frozen=True)
class Sample:
    tag: str
    kind: str 
    expr: str
    model: Any


BIN_OP_NAMES = {
    "+": "add",
    "-": "sub",
    "*": "mul",
    "/": "div",
    "%": "mod",
    "&": "band",
    "|": "bor",
    "^": "bxor",
    "<<": "shl",
    ">>": "shr",
    "==": "eq",
    "!=": "ne",
    "<": "lt",
    "<=": "le",
    ">": "gt",
    ">=": "ge",
}

COMPOUND_OP_NAMES = {
    "+=": "add_eq",
    "-=": "sub_eq",
    "*=": "mul_eq",
    "/=": "div_eq",
    "%=": "mod_eq",
    "&=": "band_eq",
    "|=": "bor_eq",
    "^=": "bxor_eq",
    "<<=": "shl_eq",
    ">>=": "shr_eq",
}


SAMPLES = [
    Sample("int_pos", "int", "6", 6),
    Sample("int_zero", "int", "0", 0),
    Sample("int_neg", "int", "-3", -3),
    Sample("double_pos", "double", "2.5", 2.5),
    Sample("double_zero", "double", "0.0", 0.0),
    Sample("double_neg", "double", "-1.5", -1.5),
    Sample("bool_true", "bool", "true", True),
    Sample("bool_false", "bool", "false", False),
    Sample("str_nonempty", "string", '"ab"', "ab"),
    Sample("str_empty", "string", '""', ""),
    Sample("str_int_num", "string", '"42"', "42"),
    Sample("str_float_num", "string", '"3.5"', "3.5"),
    Sample("str_bad_num", "string", '"abc"', "abc"),
    Sample("struct_box", "struct", "Box(4)", {"kind": "struct", "v": 4}),
]


def is_num(s):
    return s.kind in ("int", "double")


def as_bool(val):
    if isinstance(val, bool):
        return val
    if isinstance(val, (int, float)):
        return val != 0
    if isinstance(val, str):
        return len(val) > 0
    if isinstance(val, dict):
        return True
    return False


def format_expected_cint(val):
    if isinstance(val, bool):
        return "true" if val else "false"
    if isinstance(val, int):
        return str(val)
    if isinstance(val, float):
        s = repr(val)
        return s if ("." in s or "e" in s or "E" in s) else f"{s}.0"
    if isinstance(val, str):
        escaped = val.replace("\\", "\\\\").replace('"', '\\"')
        return f'"{escaped}"'
    raise ValueError(f"Unsupported literal expectation for model value: {val!r}")


def eval_binary(op, a, b):
    va, vb = a.model, b.model

    if op == "+":
        if a.kind == "string" and b.kind == "string":
            return ("ok", format_expected_cint(va + vb))
        if is_num(a) and is_num(b):
            return ("ok", format_expected_cint(va + vb))
        return ("err", "invalid_conversion")

    if op == "-":
        if is_num(a) and is_num(b):
            return ("ok", format_expected_cint(va - vb))
        return ("err", "invalid_conversion")

    if op == "*":
        if a.kind == "string" and b.kind == "int":
            if vb < 0:
                return ("err", "invalid_conversion")
            return ("ok", format_expected_cint(va * vb))
        if a.kind == "int" and b.kind == "string":
            if va < 0:
                return ("err", "invalid_conversion")
            return ("ok", format_expected_cint(vb * va))
        if is_num(a) and is_num(b):
            return ("ok", format_expected_cint(va * vb))
        return ("err", "invalid_conversion")

    if op == "/":
        if is_num(a) and is_num(b):
            if vb == 0:
                return ("err", "division_by_zero")
            if a.kind == "int" and b.kind == "int":
                return ("ok", format_expected_cint(int(va / vb)))
            return ("ok", format_expected_cint(va / vb))
        return ("err", "invalid_conversion")

    if op == "%":
        if a.kind == "int" and b.kind == "int":
            if vb == 0:
                return ("err", "division_by_zero")
            rem = va - int(va / vb) * vb
            return ("ok", format_expected_cint(rem))
        return ("err", "invalid_conversion")

    if op in ("&", "|", "^"):
        if a.kind == "int" and b.kind == "int":
            res = {"&": va & vb, "|": va | vb, "^": va ^ vb}[op]
            return ("ok", format_expected_cint(res))
        return ("err", "invalid_conversion")

    if op in ("<<", ">>"):
        if a.kind == "int" and b.kind == "int":
            if vb < 0 or vb >= 64:
                return ("err", "invalid_conversion")
            res = (va << vb) if op == "<<" else (va >> vb)
            return ("ok", format_expected_cint(res))
        return ("err", "invalid_conversion")

    if op in ("==", "!="):
        return ("ok", None)

    if op in ("<", "<=", ">", ">="):
        if (is_num(a) and is_num(b)) or (a.kind == "string" and b.kind == "string"):
            return ("ok", None)
        return ("err", "invalid_conversion")

    raise ValueError(f"Unknown binary operator: {op}")

BOX_DECL = """struct Box {
  v
}

"""


def write_case(out_dir, rel_path, directives, code):
    target = out_dir / f"{rel_path}.cint"
    target.parent.mkdir(parents=True, exist_ok=True)
    header_comments = "\n".join(f"// @{d.lstrip('@').strip()}" for d in directives)
    prefix = BOX_DECL if "Box(" in code else ""
    target.write_text(f"{header_comments}\n\n{prefix}{code.rstrip()}\n", encoding="utf-8")

def gen_binary_matrix(out_dir):
    for op, op_slug in BIN_OP_NAMES.items():
        for a in SAMPLES:
            for b in SAMPLES:
                status, payload = eval_binary(op, a, b)
                case_name = f"bin/{op_slug}/{a.tag}__{b.tag}"
                if status == "err":
                    write_case(
                        out_dir,
                        case_name,
                        ["stage: run", "fail-stage: runtime", f"expect-error: {payload}"],
                        f"let _ = ({a.expr}) {op} ({b.expr});\n",
                    )
                elif payload is not None:
                    write_case(
                        out_dir,
                        case_name,
                        ["stage: run"],
                        f"let r = ({a.expr}) {op} ({b.expr});\nif r != {payload} {{ let _ = 1 / 0; }}\n",
                    )
                else:
                    write_case(
                        out_dir,
                        case_name,
                        ["stage: run"],
                        f"let r = ({a.expr}) {op} ({b.expr});\nlet _ = !r;\n",
                    )


def gen_unary_matrix(out_dir):
    for s in SAMPLES:
        if is_num(s):
            exp = format_expected_cint(-s.model)
            write_case(
                out_dir,
                f"unary/neg/{s.tag}",
                ["stage: run"],
                f"let r = -({s.expr});\nif r != {exp} {{ let _ = 1 / 0; }}\n",
            )
        else:
            write_case(
                out_dir,
                f"unary/neg/{s.tag}_err",
                ["stage: run", "fail-stage: runtime", "expect-error: invalid_conversion"],
                f"let _ = -({s.expr});\n",
            )

        if s.kind == "int":
            exp = format_expected_cint(~s.model)
            write_case(
                out_dir,
                f"unary/bitnot/{s.tag}",
                ["stage: run"],
                f"let r = ~({s.expr});\nif r != {exp} {{ let _ = 1 / 0; }}\n",
            )
        else:
            write_case(
                out_dir,
                f"unary/bitnot/{s.tag}_err",
                ["stage: run", "fail-stage: runtime", "expect-error: invalid_conversion"],
                f"let _ = ~({s.expr});\n",
            )

        exp_bang = format_expected_cint(not as_bool(s.model))
        write_case(
            out_dir,
            f"unary/not/{s.tag}",
            ["stage: run"],
            f"let r = !({s.expr});\nif r != {exp_bang} {{ let _ = 1 / 0; }}\n",
        )


def gen_compound_assign_matrix(out_dir):
    for cop, cop_slug in COMPOUND_OP_NAMES.items():
        base_op = cop[:-1]
        for target in SAMPLES:
            for rhs in SAMPLES:
                status, payload = eval_binary(base_op, target, rhs)
                name = f"assign/{cop_slug}/{target.tag}__{rhs.tag}"
                body = f"let x = {target.expr};\nx {cop} ({rhs.expr});\n"
                if status == "err":
                    write_case(
                        out_dir,
                        name,
                        ["stage: run", "fail-stage: runtime", f"expect-error: {payload}"],
                        body,
                    )
                elif payload is not None:
                    write_case(
                        out_dir,
                        name,
                        ["stage: run"],
                        f"{body}if x != {payload} {{ let _ = 1 / 0; }}\n",
                    )
                else:
                    write_case(out_dir, name, ["stage: run"], body)


def gen_truthiness_matrix(out_dir):
    for s in SAMPLES:
        exp_b = format_expected_cint(as_bool(s.model))
        write_case(
            out_dir,
            f"conv/if_truthiness/{s.tag}",
            ["stage: run"],
            f"let truthy = false;\nif ({s.expr}) {{ truthy = true; }}\nif truthy != {exp_b} {{ let _ = 1 / 0; }}\n",
        )


def main():
    parser = argparse.ArgumentParser(description="Model-driven matrix generator for .cint tests")
    parser.add_argument("--out-dir", type=Path, default=Path("tests/suite/generated"))
    parser.add_argument("--clean", action="store_true", help="Remove existing files in --out-dir first")
    args = parser.parse_args()

    if args.clean and args.out_dir.exists():
        shutil.rmtree(args.out_dir)

    gen_binary_matrix(args.out_dir)
    gen_unary_matrix(args.out_dir)
    gen_compound_assign_matrix(args.out_dir)
    gen_truthiness_matrix(args.out_dir)


if __name__ == "__main__":
    main()
